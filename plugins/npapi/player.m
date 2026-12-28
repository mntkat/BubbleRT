#import "player.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#define OUTPUT_KEPT 4096
#define GESTURE_SECONDS 1.0

@implementation Player {
	__weak id<PlayerOwner> owner;
	EmbedShared *shared;
	int sock, lifeline, memory;
	pid_t pid;
	NSSize area;
	int current; /* the slot that is shown, or -1 */
	size_t frameWidth, frameHeight;
	NSSize unit; /* the app's window, in its own units */
	NSMutableData *printed;
	double gesture; /* when the user last pressed something */
	NSCursor *cursor;
	BOOL inside;
}

- (instancetype)initWithOwner:(id<PlayerOwner>)theOwner size:(NSSize)size scale:(int)scale {
	if (!(self = [super init])) return nil;
	owner = theOwner;
	area = size;
	sock = lifeline = memory = current = -1;
	printed = [NSMutableData data];
	cursor = NSCursor.arrowCursor;
	shared = MAP_FAILED;
	if (![self makeMemory]) return nil;
	[self resize:size scale:scale];
	return self;
}

/* A name of its own for a moment, as macOS has no memory descriptors without one. */
- (BOOL)makeMemory {
	char name[32];
	int i;
	for (i = 0; i < 16 && memory < 0; ++i) {
		snprintf(name, sizeof(name), "/bubblert.%08x%08x", arc4random(), arc4random());
		memory = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
	}
	if (memory < 0) return NO;
	shm_unlink(name);
	if (ftruncate(memory, (off_t)EMBED_MEMORY_BYTES) != 0) return NO;
	shared = mmap(NULL, EMBED_MEMORY_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, memory, 0);
	if (shared == MAP_FAILED) return NO;
	shared->version = EMBED_VERSION;
	return YES;
}

- (void)dealloc {
	if (shared != MAP_FAILED) munmap(shared, EMBED_MEMORY_BYTES);
	if (memory >= 0) close(memory);
	if (sock >= 0) close(sock);
	if (lifeline >= 0) close(lifeline);
}

/* The app ends when the pipe closes, so no process that the browser starts may inherit it. */
static void keep_private(int fd) {
	fcntl(fd, F_SETFD, FD_CLOEXEC);
}

- (BOOL)startRuntime:(NSString *)runtime
				 app:(NSString *)app
				data:(NSString *)data
				temp:(NSString *)temp
		   arguments:(NSArray<NSString *> *)arguments {
	NSString *program = [runtime stringByAppendingPathComponent:@"BubbleRT"];
	NSMutableArray<NSString *> *args = [@[ program, @"--embed", @"run", app, @"--" ] mutableCopy];
	NSArray<NSString *> *environment = @[
		[@"BUBBLERT_USER_DIR=" stringByAppendingString:data], [@"TMPDIR=" stringByAppendingString:temp],
		[@"HOME=" stringByAppendingString:NSHomeDirectory()], @"LANG=en_US.UTF-8", @"PATH=/usr/bin:/bin"
	];
	int sockets[2] = {-1, -1}, life[2] = {-1, -1}, out[2] = {-1, -1}, size = 256 * 1024, i, error;
	/* Above the numbers they are given in the process, so none is overwritten while they are moved. */
	int high[4];
	posix_spawn_file_actions_t actions;
	posix_spawnattr_t attributes;
	sigset_t signals;
	const char **argv, **envp;

	if (![[NSFileManager defaultManager] createDirectoryAtPath:data withIntermediateDirectories:YES attributes:nil error:nil]) return NO;
	[args addObjectsFromArray:arguments];
	if (socketpair(AF_UNIX, SOCK_DGRAM, 0, sockets) || pipe(life) || pipe(out)) {
		for (i = 0; i < 2; ++i) {
			if (sockets[i] >= 0) close(sockets[i]);
			if (life[i] >= 0) close(life[i]);
		}
		return NO;
	}
	for (i = 0; i < 2; ++i) {
		setsockopt(sockets[i], SOL_SOCKET, SO_SNDBUF, &size, sizeof(size));
		setsockopt(sockets[i], SOL_SOCKET, SO_RCVBUF, &size, sizeof(size));
		setsockopt(sockets[i], SOL_SOCKET, SO_NOSIGPIPE, &(int){1}, sizeof(int));
		keep_private(sockets[i]);
		keep_private(life[i]);
		keep_private(out[i]);
	}
	fcntl(sockets[0], F_SETFL, O_NONBLOCK);
	high[0] = fcntl(sockets[1], F_DUPFD_CLOEXEC, 10);
	high[1] = fcntl(memory, F_DUPFD_CLOEXEC, 10);
	high[2] = fcntl(life[0], F_DUPFD_CLOEXEC, 10);
	high[3] = fcntl(out[1], F_DUPFD_CLOEXEC, 10);

	argv = calloc(args.count + 1, sizeof(char *));
	envp = calloc(environment.count + 1, sizeof(char *));
	for (i = 0; i < (int)args.count; ++i) argv[i] = args[i].UTF8String;
	for (i = 0; i < (int)environment.count; ++i) envp[i] = environment[i].UTF8String;
	posix_spawn_file_actions_init(&actions);
	posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
	posix_spawn_file_actions_adddup2(&actions, high[3], 1);
	posix_spawn_file_actions_adddup2(&actions, high[3], 2);
	posix_spawn_file_actions_adddup2(&actions, high[0], EMBED_SOCKET);
	posix_spawn_file_actions_adddup2(&actions, high[1], EMBED_MEMORY);
	posix_spawn_file_actions_adddup2(&actions, high[2], EMBED_LIFELINE);
	posix_spawn_file_actions_addchdir_np(&actions, temp.fileSystemRepresentation);
	posix_spawnattr_init(&attributes);
	/* Nothing else of the browser's is open in it, and signals are as in a new process. */
	posix_spawnattr_setflags(&attributes, POSIX_SPAWN_CLOEXEC_DEFAULT | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK);
	sigfillset(&signals);
	posix_spawnattr_setsigdefault(&attributes, &signals);
	sigemptyset(&signals);
	posix_spawnattr_setsigmask(&attributes, &signals);
	error = posix_spawn(&pid, program.fileSystemRepresentation, &actions, &attributes, (char *const *)argv, (char *const *)envp);
	posix_spawnattr_destroy(&attributes);
	posix_spawn_file_actions_destroy(&actions);
	free(argv);
	free(envp);
	for (i = 0; i < 4; ++i) {
		if (high[i] >= 0) close(high[i]);
	}
	close(sockets[1]);
	close(life[0]);
	close(out[1]);
	if (error) {
		close(sockets[0]);
		close(life[1]);
		close(out[0]);
		return NO;
	}
	sock = sockets[0];
	lifeline = life[1];
	_running = YES;
	[self watch:pid output:out[0] messages:dup(sock) temp:temp];
	return YES;
}

/* A thread for as long as the process lives. It reads the output, says when there are messages, and
 * cleans up after the process. The player may be gone before it. */
- (void)watch:(pid_t)child output:(int)out messages:(int)messages temp:(NSString *)temp {
	__weak Player *weak = self;
	keep_private(messages);
	NSThread *thread = [[NSThread alloc] initWithBlock:^{
		struct pollfd fds[2] = {{out, POLLIN, 0}, {messages, POLLIN, 0}};
		char buffer[1024];
		int status = 0;
		for (;;) {
			@autoreleasepool {
				ssize_t n;
				if (poll(fds, 2, -1) < 0) {
					if (errno == EINTR) continue;
					break;
				}
				if (fds[0].revents) {
					n = read(out, buffer, sizeof(buffer));
					if (n <= 0) break; /* only the process has the other end */
					[weak append:buffer length:(size_t)n];
				}
				if (fds[1].revents) {
					Player *player = weak;
					if (player) [player tell];
					else fds[1].fd = -1;
					/* The main thread reads them; not asking all the time until it has. */
					usleep(2000);
				}
			}
		}
		close(out);
		close(messages);
		while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
		@autoreleasepool {
			[[NSFileManager defaultManager] removeItemAtPath:temp error:nil];
			[weak ended:status];
		}
	}];
	thread.name = @"BubbleRT app";
	[thread start];
}

- (void)tell {
	id<PlayerOwner> o;
	@synchronized(self) {
		o = owner;
		/* Held, so that the owner is not destroyed in the middle of it. */
		[o playerNeedsUpdate:self];
	}
}

- (void)append:(const char *)bytes length:(size_t)length {
	@synchronized(printed) {
		[printed appendBytes:bytes length:length];
		if (printed.length > OUTPUT_KEPT) {
			[printed replaceBytesInRange:NSMakeRange(0, printed.length - OUTPUT_KEPT) withBytes:NULL length:0];
		}
	}
}

- (NSString *)output {
	@synchronized(printed) {
		/* Latin-1 when a character was cut in the middle. */
		return [[NSString alloc] initWithData:printed encoding:NSUTF8StringEncoding]
				?: [[NSString alloc] initWithData:printed encoding:NSISOLatin1StringEncoding];
	}
}

- (void)ended:(int)status {
	@synchronized(self) {
		_exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
		_running = NO;
	}
	[self tell];
}

- (void)stop {
	EmbedMessage m = {.type = EMBED_QUIT};
	@synchronized(self) {
		owner = nil;
	}
	[self send:&m];
	if (lifeline >= 0) close(lifeline);
	lifeline = -1;
	if (inside) [NSCursor.arrowCursor set];
	inside = NO;
}

- (void)send:(const EmbedMessage *)m {
	/* Never waits: an app that reads no events misses some. */
	if (sock >= 0) send(sock, m, sizeof(*m), 0);
}

/* ------------------------------------------------------------------ frames */

- (BOOL)update {
	EmbedMessage m;
	BOOL changed = NO;
	while (sock >= 0 && recv(sock, &m, sizeof(m), MSG_DONTWAIT) == (ssize_t)sizeof(m)) {
		if (m.type == EMBED_FRAME) {
			if (m.a < 0 || m.a >= EMBED_SLOTS || m.a == current) continue;
			if (m.b < 1 || m.c < 1 || (uint64_t)m.b * (uint64_t)m.c * 4 > EMBED_SLOT_BYTES || !(m.x >= 1 && m.x <= 16384) ||
					!(m.y >= 1 && m.y <= 16384)) {
				__sync_lock_test_and_set(&shared->slots[m.a], EMBED_SLOT_FREE);
				continue;
			}
			if (current >= 0) __sync_lock_test_and_set(&shared->slots[current], EMBED_SLOT_FREE);
			current = m.a;
			frameWidth = (size_t)m.b;
			frameHeight = (size_t)m.c;
			unit = NSMakeSize(m.x, m.y);
			_shown = changed = YES;
		} else if (m.type == EMBED_CURSOR) {
			cursor = cursor_shape(m.a);
			if (inside) [cursor set];
		} else if (m.type == EMBED_COPY) {
			[self copy:nil];
		}
	}
	return changed;
}

/* Where the app is in the area: as large as fits, in the middle. */
- (NSRect)place {
	CGFloat k;
	NSSize s;
	if (unit.width < 1 || unit.height < 1) return NSMakeRect(0, 0, area.width, area.height);
	k = fmin(area.width / unit.width, area.height / unit.height);
	s = NSMakeSize(unit.width * k, unit.height * k);
	return NSMakeRect((area.width - s.width) / 2, (area.height - s.height) / 2, s.width, s.height);
}

- (void)drawIn:(CGContextRef)context size:(NSSize)size {
	CGColorSpaceRef srgb;
	CGDataProviderRef provider;
	CGImageRef image;
	CFDataRef pixels;
	NSRect r = self.place;
	if (current < 0) return;
	/* Copied: the context may read the image later, when the app has the slot again. */
	pixels = CFDataCreate(NULL, (const UInt8 *)shared + EMBED_HEADER_BYTES + (size_t)current * EMBED_SLOT_BYTES,
			(CFIndex)(frameWidth * frameHeight * 4));
	if (!pixels) return;
	provider = CGDataProviderCreateWithCFData(pixels);
	srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
	image = CGImageCreate(frameWidth, frameHeight, 8, 32, frameWidth * 4, srgb,
			(CGBitmapInfo)kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little, provider, NULL, false, kCGRenderingIntentDefault);
	CGContextSaveGState(context);
	CGContextTranslateCTM(context, r.origin.x, r.origin.y + r.size.height);
	CGContextScaleCTM(context, 1, -1);
	CGContextDrawImage(context, CGRectMake(0, 0, r.size.width, r.size.height), image);
	CGContextRestoreGState(context);
	CGImageRelease(image);
	CGColorSpaceRelease(srgb);
	CGDataProviderRelease(provider);
	CFRelease(pixels);
}

- (void)resize:(NSSize)size scale:(int)scale {
	EmbedMessage m = {.type = EMBED_RESIZE};
	area = NSMakeSize(fmax(1, fmin(size.width, 16384)), fmax(1, fmin(size.height, 16384)));
	shared->width = (int32_t)area.width;
	shared->height = (int32_t)area.height;
	shared->scale = scale < 1 ? 1 : scale > 4 ? 4 : scale;
	[self send:&m];
}

/* ------------------------------------------------------------------ input */

static NSCursor *cursor_shape(int shape) {
	static NSCursor *blank;
	switch (shape) {
		case -1:
			if (!blank) blank = [[NSCursor alloc] initWithImage:[[NSImage alloc] initWithSize:NSMakeSize(16, 16)] hotSpot:NSZeroPoint];
			return blank;
		case 1: return NSCursor.IBeamCursor;
		case 2: return NSCursor.pointingHandCursor;
		case 3: return NSCursor.crosshairCursor;
		case 6: return NSCursor.closedHandCursor;
		case 8: return NSCursor.operationNotAllowedCursor;
		case 13: return NSCursor.openHandCursor;
	}
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
	if (shape == 9 || shape == 14) return NSCursor.resizeUpDownCursor;
	if (shape == 10 || shape == 15) return NSCursor.resizeLeftRightCursor;
#pragma clang diagnostic pop
	return NSCursor.arrowCursor;
}

- (void)sendMouse:(EmbedMessage)m {
	NSRect r = self.place;
	if (m.a == NSEventTypeLeftMouseDown || m.a == NSEventTypeRightMouseDown || m.a == NSEventTypeOtherMouseDown) {
		gesture = NSProcessInfo.processInfo.systemUptime;
	}
	if (m.a == NSEventTypeMouseEntered) {
		inside = YES;
		[cursor set];
	} else if (m.a == NSEventTypeMouseExited) {
		inside = NO;
	}
	if (unit.width >= 1) {
		m.x = (m.x - r.origin.x) * unit.width / r.size.width;
		m.y = (m.y - r.origin.y) * unit.height / r.size.height;
	}
	m.type = EMBED_MOUSE;
	[self send:&m];
}

- (void)sendKey:(EmbedMessage)m {
	if (m.a == NSEventTypeKeyDown) {
		gesture = NSProcessInfo.processInfo.systemUptime;
		/* The app gets what is on the clipboard only when the user pastes. */
		if ((m.mods & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) && (m.plain[0] == 'v' || m.plain[0] == 'V')) {
			NSString *text = [NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
			if (![text getCString:shared->paste maxLength:EMBED_TEXT_BYTES encoding:NSUTF8StringEncoding]) shared->paste[0] = 0;
		}
	}
	m.type = EMBED_KEY;
	[self send:&m];
}

- (void)copy:(id)sender {
	NSString *text;
	size_t length;
	char *copy;
	/* Like a page's, an app's text only gets on the clipboard when the user has just done something. */
	if (NSProcessInfo.processInfo.systemUptime - gesture > GESTURE_SECONDS) return;
	copy = malloc(EMBED_TEXT_BYTES);
	if (!copy) return;
	memcpy(copy, shared->copy, EMBED_TEXT_BYTES);
	length = strnlen(copy, EMBED_TEXT_BYTES);
	text = [[NSString alloc] initWithBytes:copy length:length encoding:NSUTF8StringEncoding];
	free(copy);
	if (!text) return;
	[NSPasteboard.generalPasteboard clearContents];
	[NSPasteboard.generalPasteboard setString:text forType:NSPasteboardTypeString];
}

- (void)sendText:(NSString *)text {
	NSUInteger at = 0;
	while (at < text.length) {
		EmbedMessage m = {.type = EMBED_TEXT};
		NSUInteger n = MIN(text.length - at, (NSUInteger)8);
		/* Not between the halves of a character. */
		if (n < text.length - at && CFStringIsSurrogateHighCharacter([text characterAtIndex:at + n - 1])) --n;
		[text getCharacters:m.text range:NSMakeRange(at, n)];
		[self send:&m];
		at += n;
	}
}

- (void)sendFocus:(BOOL)focused {
	EmbedMessage m = {.type = EMBED_FOCUS, .a = focused};
	[self send:&m];
}
@end
