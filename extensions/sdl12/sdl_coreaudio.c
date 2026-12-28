/* sdl_coreaudio.c - SDL 1.2's audio driver for macOS, with an Audio Queue. SDL's thread mixes into
 * the queue's buffers in turn.
 */
#include "SDL_config.h"
#include "SDL_audio.h"
#include "SDL_timer.h"
#include "src/audio/SDL_audio_c.h"
#include "src/audio/SDL_audiomem.h"
#include "src/audio/SDL_sysaudio.h"
#include <AudioToolbox/AudioToolbox.h>
#include <dispatch/dispatch.h>
#include <pthread/qos.h>

#define BUFFERS 3

struct SDL_PrivateAudioData {
	AudioQueueRef queue;
	AudioQueueBufferRef buffers[BUFFERS];
	int next;
	int started;
	dispatch_semaphore_t played; /* how many buffers can be mixed into, after the next one */
};

static void buffer_played(void *userdata, AudioQueueRef queue, AudioQueueBufferRef buffer) {
	dispatch_semaphore_signal(((struct SDL_PrivateAudioData *)userdata)->played);
}

static int set_error(const char *what, OSStatus status) {
	SDL_SetError("Core Audio cannot %s (error %d)", what, (int)status);
	return -1;
}

static void close_audio(SDL_AudioDevice *device) {
	struct SDL_PrivateAudioData *d = device->hidden;
	if (d->queue) AudioQueueDispose(d->queue, true); /* and its buffers */
	if (d->played) dispatch_release(d->played);
	SDL_memset(d, 0, sizeof(*d));
}

static int open_audio(SDL_AudioDevice *device, SDL_AudioSpec *spec) {
	struct SDL_PrivateAudioData *d = device->hidden;
	AudioStreamBasicDescription format;
	OSStatus status;
	int i;
	/* SDL converts from what was asked for. */
	spec->format = AUDIO_S16SYS;
	if (spec->channels > 2) spec->channels = 2;
	SDL_CalculateAudioSpec(spec);

	SDL_memset(&format, 0, sizeof(format));
	format.mSampleRate = spec->freq;
	format.mFormatID = kAudioFormatLinearPCM;
	format.mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked;
	format.mBitsPerChannel = 16;
	format.mChannelsPerFrame = spec->channels;
	format.mFramesPerPacket = 1;
	format.mBytesPerFrame = format.mBytesPerPacket = 2u * spec->channels;
	d->played = dispatch_semaphore_create(0);
	status = AudioQueueNewOutput(&format, buffer_played, d, NULL, NULL, 0, &d->queue);
	if (status) {
		close_audio(device);
		return set_error("play this format", status);
	}
	for (i = 0; i < BUFFERS; ++i) {
		status = AudioQueueAllocateBuffer(d->queue, spec->size, &d->buffers[i]);
		if (status) {
			close_audio(device);
			return set_error("allocate a buffer", status);
		}
		d->buffers[i]->mAudioDataByteSize = spec->size;
		if (i) dispatch_semaphore_signal(d->played);
	}
	return 0;
}

static void thread_init(SDL_AudioDevice *device) {
	pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
}

static Uint8 *get_buffer(SDL_AudioDevice *device) {
	return (Uint8 *)device->hidden->buffers[device->hidden->next]->mAudioData;
}

static void play_audio(SDL_AudioDevice *device) {
	struct SDL_PrivateAudioData *d = device->hidden;
	if (AudioQueueEnqueueBuffer(d->queue, d->buffers[d->next], 0, NULL)) {
		SDL_Delay(device->spec.samples * 1000u / (Uint32)device->spec.freq);
		dispatch_semaphore_signal(d->played);
	}
	d->next = (d->next + 1) % BUFFERS;
	/* Without an output device it fails, and is tried again. */
	if (!d->started) d->started = AudioQueueStart(d->queue, NULL) == 0;
}

static void wait_audio(SDL_AudioDevice *device) {
	/* No buffer comes back while there is no device to play on, but SDL may still close. */
	while (device->enabled &&
			dispatch_semaphore_wait(device->hidden->played, dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC))) {
	}
}

/* Lets what was mixed play to its end. */
static void wait_done(SDL_AudioDevice *device) {
	dispatch_time_t end = dispatch_time(DISPATCH_TIME_NOW, 500 * NSEC_PER_MSEC);
	int i;
	if (!device->hidden->started) return;
	for (i = 1; i < BUFFERS; ++i) dispatch_semaphore_wait(device->hidden->played, end);
}

static int available(void) {
	return 1;
}

static void delete_device(SDL_AudioDevice *device) {
	SDL_free(device->hidden);
	SDL_free(device);
}

static SDL_AudioDevice *create_device(int index) {
	SDL_AudioDevice *device = (SDL_AudioDevice *)SDL_calloc(1, sizeof(*device));
	if (device) device->hidden = (struct SDL_PrivateAudioData *)SDL_calloc(1, sizeof(*device->hidden));
	if (!device || !device->hidden) {
		SDL_OutOfMemory();
		SDL_free(device);
		return NULL;
	}
	device->OpenAudio = open_audio;
	device->ThreadInit = thread_init;
	device->WaitAudio = wait_audio;
	device->PlayAudio = play_audio;
	device->GetAudioBuf = get_buffer;
	device->WaitDone = wait_done;
	device->CloseAudio = close_audio;
	device->free = delete_device;
	return device;
}

AudioBootStrap COREAUDIO_bootstrap = {"coreaudio", "macOS Core Audio", available, create_device};
