// sdl_web.js - the page's side of sdl_web.c's audio, as an Emscripten library. A few buffers are always
// waiting to be played, as in sdl_coreaudio.c. When one has been, the next is mixed.
addToLibrary({
	$WebAudio: {
		BUFFERS: 3,
		open: null, // { device, context, timer }
		GESTURES: ['pointerdown', 'keydown', 'touchend'],

		// Browsers keep a page silent until the user does something in it.
		resume() {
			const context = WebAudio.open && WebAudio.open.context;
			if (context && context.state === 'suspended') context.resume();
		},
	},

	web_audio_open__deps: ['$WebAudio', 'web_audio_mix'],
	web_audio_open: (device, rate, channels, samples) => {
		const seconds = samples / rate;
		if (typeof AudioContext === 'undefined') {
			if (typeof document !== 'undefined') return 0;
			// Node: only the time passes.
			const open = (WebAudio.open = { device });
			open.timer = setInterval(() => _web_audio_mix(device), seconds * 1000);
			return 1;
		}
		let context;
		try {
			context = new AudioContext({ sampleRate: rate, latencyHint: 'interactive' });
		} catch (error) {
			return 0;
		}
		const open = (WebAudio.open = { device, context });
		for (const type of WebAudio.GESTURES) document.addEventListener(type, WebAudio.resume, true);
		WebAudio.resume();
		let next = 0;
		const play = () => {
			if (WebAudio.open !== open) return; // It was closed.
			const mixed = _web_audio_mix(device) >> 1;
			const buffer = context.createBuffer(channels, samples, rate);
			for (let c = 0; c < channels; c++) {
				const out = buffer.getChannelData(c);
				for (let i = 0, at = mixed + c; i < samples; i++, at += channels) out[i] = HEAP16[at] / 32768;
			}
			const source = context.createBufferSource();
			source.buffer = buffer;
			source.connect(context.destination);
			source.onended = play;
			next = Math.max(next, context.currentTime + 0.01);
			source.start(next);
			next += seconds;
		};
		// SDL is ready to mix when this has returned.
		open.timer = setTimeout(() => {
			for (let i = 0; i < WebAudio.BUFFERS; i++) play();
		}, 0);
		return 1;
	},

	web_audio_close__deps: ['$WebAudio'],
	web_audio_close: () => {
		const open = WebAudio.open;
		WebAudio.open = null;
		if (!open) return;
		clearTimeout(open.timer);
		clearInterval(open.timer);
		if (open.context) {
			for (const type of WebAudio.GESTURES) document.removeEventListener(type, WebAudio.resume, true);
			open.context.close();
		}
	},
});
