// web_host.js - the page's side of web_host.h, as an Emscripten library.
//
// The player (plugins/web/player.js) sets on the module:
//   container     the element the canvas goes in (the page's body by default)
//   onTitle(text) called with the window's title (sets the page's by default)
// and may call:
//   requestQuit() asks the app to close, as a window's close button does
addToLibrary({
	$WebHost__deps: ['malloc', '$stringToUTF8', '$lengthBytesUTF8'],
	$WebHost: {
		canvas: null,
		fill: false,
		width: 0, // Of the app's window, in units.
		height: 0,
		events: [],
		wake: null, // Ends web_js_wait_event.
		clipboard: '',
		pasting: null, // The Ctrl+V that waits for the browser's paste event: { event, timer }.
		buttons: 0, // As in MouseEvent.buttons.
		wheel: 0, // The part of a notch that a fine wheel has turned.
		inside: false,
		unlisten: [], // What takes each listener away. (Pale Moon has no signal option for that.)
		channel: null,

		container() {
			return Module['container'] || document.body;
		},

		push(event) {
			const last = WebHost.events[WebHost.events.length - 1];
			// An app that does not look has only the latest movement waiting for it.
			if (event.type === 3 && last && last.type === event.type) WebHost.events.pop();
			else if (WebHost.events.length >= 1000) return;
			WebHost.events.push(event);
			if (WebHost.wake) WebHost.wake();
		},

		mods(e) {
			// Command is Ctrl to scripts, as on macOS. AltGr is there to type with, not a shortcut.
			if (e.getModifierState && e.getModifierState('AltGraph')) return e.shiftKey ? 1 : 0;
			return (e.shiftKey ? 1 : 0) | (e.ctrlKey || e.metaKey ? 2 : 0) | (e.altKey ? 4 : 0);
		},

		// Browsers' keyCode is Windows' virtual key code, but for a few in Firefox and Command.
		vk(e) {
			switch (e.keyCode) {
				case 59: return 0xBA;
				case 61: return 0xBB;
				case 173: return 0xBD;
				case 224: case 93: return e.key === 'Meta' ? 0x5B : e.keyCode;
			}
			return e.keyCode;
		},

		// What stays the browser's: reloading, its tabs, its tools, and pasting, which only it may do.
		isBrowserKey(e) {
			if (e.key === 'F5' || e.key === 'F11' || e.key === 'F12') return true;
			if (!(e.ctrlKey || e.metaKey) || e.altKey) return false;
			const key = e.key.toLowerCase();
			return 'vrtwnl'.includes(key) && key.length === 1 || e.shiftKey && 'ijc'.includes(key);
		},

		key(e, down) {
			if (e.isComposing || e.keyCode === 229) return;
			const mac = /Mac|iPhone|iPad/.test(navigator.platform);
			const typing = e.getModifierState('AltGraph') || !(e.ctrlKey || e.metaKey || (e.altKey && !mac));
			const characters = [...e.key];
			let text = 0;
			if (down && typing && characters.length === 1) text = characters[0].codePointAt(0);
			const event = { type: down ? 1 : 2, vk: WebHost.vk(e), location: e.location, text, repeat: e.repeat ? 1 : 0, mods: WebHost.mods(e) };
			WebHost.pasted();
			if (down && (e.ctrlKey || e.metaKey) && !e.altKey && e.key.toLowerCase() === 'v') {
				// The app hears of it once the clipboard's text is here, or if the browser has none to give.
				WebHost.pasting = { event, timer: setTimeout(WebHost.pasted, 100) };
			} else {
				WebHost.push(event);
			}
			if (!WebHost.isBrowserKey(e)) e.preventDefault();
		},

		pasted() {
			const pasting = WebHost.pasting;
			if (!pasting) return;
			WebHost.pasting = null;
			clearTimeout(pasting.timer);
			WebHost.push(pasting.event);
		},

		mouse(e) {
			const canvas = WebHost.canvas;
			const box = canvas.getBoundingClientRect();
			const x = Math.floor((e.clientX - box.left) * WebHost.width / (box.width || 1));
			const y = Math.floor((e.clientY - box.top) * WebHost.height / (box.height || 1));
			const mods = WebHost.mods(e);
			WebHost.inside = true;
			WebHost.push({ type: 3, x, y, mods });
			// Pointer events only tell of the first button that goes down and the last that goes up;
			// the others are in e.buttons.
			const changed = e.buttons ^ WebHost.buttons;
			WebHost.buttons = e.buttons;
			for (const [bit, button] of [[1, 1], [4, 2], [2, 3]]) {
				if (changed & bit) WebHost.push({ type: e.buttons & bit ? 4 : 5, button, x, y, mods });
			}
			return { x, y, mods };
		},

		leave() {
			if (WebHost.inside && !WebHost.buttons) {
				WebHost.inside = false;
				WebHost.push({ type: 7 });
			}
		},

		listen(canvas) {
			const on = (target, type, f, options) => {
				target.addEventListener(type, f, options);
				WebHost.unlisten.push(() => target.removeEventListener(type, f, options));
			};
			on(canvas, 'keydown', (e) => WebHost.key(e, true));
			on(canvas, 'keyup', (e) => WebHost.key(e, false));
			on(canvas, 'focus', () => WebHost.push({ type: 8 }));
			on(canvas, 'blur', () => WebHost.push({ type: 9 }));
			on(canvas, 'pointerdown', (e) => {
				if (!e.isPrimary) return;
				canvas.focus({ preventScroll: true });
				// The app hears of the button going up wherever that is.
				try { canvas.setPointerCapture(e.pointerId); } catch (error) {}
				WebHost.mouse(e);
				e.preventDefault();
			});
			for (const type of ['pointermove', 'pointerup']) {
				on(canvas, type, (e) => { if (e.isPrimary) WebHost.mouse(e); });
			}
			on(canvas, 'pointercancel', (e) => {
				if (!e.isPrimary) return;
				WebHost.mouse({ clientX: e.clientX, clientY: e.clientY, buttons: 0 });
				WebHost.leave();
			});
			on(canvas, 'pointerleave', () => WebHost.leave());
			on(canvas, 'contextmenu', (e) => e.preventDefault());
			on(canvas, 'wheel', (e) => {
				e.preventDefault();
				const at = WebHost.mouse(e);
				const turned = -e.deltaY / [100, 3, 1][e.deltaMode];
				if (turned * WebHost.wheel < 0) WebHost.wheel = 0;
				WebHost.wheel += turned;
				const notches = Math.trunc(WebHost.wheel);
				WebHost.wheel -= notches;
				if (notches) WebHost.push({ type: 6, wheel: notches, ...at });
			}, { passive: false });
			on(document, 'paste', (e) => {
				if (document.activeElement !== canvas) return;
				WebHost.clipboard = e.clipboardData.getData('text/plain').replace(/\r\n/g, '\n');
				e.preventDefault();
				WebHost.pasted();
			});
		},

		copyOut(text) {
			const size = lengthBytesUTF8(text) + 1;
			const p = _malloc(size);
			if (p) stringToUTF8(text, p, size);
			return p;
		},
	},

	web_available: () => (typeof document !== 'undefined' ? 1 : 0),

	web_canvas_open__deps: ['$WebHost'],
	web_canvas_open: (width, height, fill) => {
		if (typeof document === 'undefined') return 0;
		if (WebHost.canvas) _web_canvas_close();
		const canvas = document.createElement('canvas');
		canvas.tabIndex = 0; // So that it can have the keyboard.
		canvas.style.cssText = 'display: block; outline: none; touch-action: none; user-select: none;';
		if (!fill) canvas.style.maxWidth = '100%';
		WebHost.canvas = canvas;
		WebHost.fill = !!fill;
		WebHost.width = width;
		WebHost.height = height;
		WebHost.events.length = WebHost.buttons = WebHost.wheel = 0;
		WebHost.inside = false;
		WebHost.container().appendChild(canvas);
		WebHost.listen(canvas);
		canvas.focus({ preventScroll: true });
		Module['requestQuit'] = () => WebHost.push({ type: 10 });
		return 1;
	},

	web_canvas_close__deps: ['$WebHost'],
	web_canvas_close: () => {
		if (!WebHost.canvas) return;
		for (const f of WebHost.unlisten.splice(0)) f();
		if (WebHost.pasting) clearTimeout(WebHost.pasting.timer);
		WebHost.pasting = null;
		WebHost.canvas.remove();
		WebHost.canvas = null;
		WebHost.events.length = 0;
		delete Module['requestQuit'];
	},

	web_canvas_wanted__deps: ['$WebHost'],
	web_canvas_wanted: (width, height, scale) => {
		const box = WebHost.container();
		{{{ makeSetValue('width', 0, 'WebHost.fill ? Math.max(1, box.clientWidth) : WebHost.width', 'i32') }}};
		{{{ makeSetValue('height', 0, 'WebHost.fill ? Math.max(1, box.clientHeight) : WebHost.height', 'i32') }}};
		{{{ makeSetValue('scale', 0, 'Math.min(4, Math.max(1, Math.ceil(window.devicePixelRatio - 0.01)))', 'i32') }}};
	},

	web_canvas_resize__deps: ['$WebHost'],
	web_canvas_resize: (width, height, pixelWidth, pixelHeight) => {
		const canvas = WebHost.canvas;
		if (!canvas) return;
		WebHost.width = width;
		WebHost.height = height;
		canvas.width = pixelWidth;
		canvas.height = pixelHeight;
		canvas.style.width = width + 'px';
		canvas.style.height = WebHost.fill ? height + 'px' : 'auto';
	},

	web_canvas_put__deps: ['$WebHost'],
	web_canvas_put: (rgba, width, height) => {
		const context = WebHost.canvas && WebHost.canvas.getContext('2d', { alpha: false });
		if (!context) return;
		const image = context.createImageData(width, height);
		image.data.set(HEAPU8.subarray(rgba, rgba + width * height * 4));
		context.putImageData(image, 0, 0);
	},

	web_canvas_webgl__deps: ['$WebHost', '$GL'],
	web_canvas_webgl: () => {
		if (!WebHost.canvas) return 0;
		const context = GL.createContext(WebHost.canvas, {
			alpha: false, depth: true, stencil: false, antialias: false, premultipliedAlpha: true,
			// As on other systems, a frame stays until it is drawn over.
			preserveDrawingBuffer: true,
			powerPreference: 'default', failIfMajorPerformanceCaveat: false,
			majorVersion: 1, minorVersion: 0, enableExtensionsByDefault: true,
		});
		return context && GL.makeContextCurrent(context) ? 1 : 0;
	},

	web_set_title__deps: ['$WebHost', '$UTF8ToString'],
	web_set_title: (title) => {
		const text = UTF8ToString(title);
		if (Module['onTitle']) Module['onTitle'](text);
		else if (typeof document !== 'undefined') document.title = text;
	},

	web_set_cursor__deps: ['$WebHost'],
	web_set_cursor: (shape) => {
		const names = ['default', 'text', 'pointer', 'crosshair', 'wait', 'progress', 'grabbing', 'copy', 'not-allowed',
			'ns-resize', 'ew-resize', 'nesw-resize', 'nwse-resize', 'move', 'row-resize', 'col-resize', 'help'];
		if (WebHost.canvas) WebHost.canvas.style.cursor = shape < 0 ? 'none' : names[shape];
	},

	web_next_event__deps: ['$WebHost'],
	web_next_event: (out) => {
		const e = WebHost.events.shift();
		if (!e) return 0;
		['type', 'vk', 'location', 'text', 'repeat', 'mods', 'x', 'y', 'button', 'wheel'].forEach((name, i) => {
			HEAP32[(out >> 2) + i] = e[name] || 0;
		});
		return 1;
	},

	web_set_clipboard__deps: ['$WebHost', '$UTF8ToString'],
	web_set_clipboard: (text) => {
		WebHost.clipboard = UTF8ToString(text);
		// The browser may refuse, if the user did nothing just now. The app still has its copy.
		if (navigator.clipboard) navigator.clipboard.writeText(WebHost.clipboard).catch(() => {});
	},

	web_get_clipboard__deps: ['$WebHost'],
	web_get_clipboard: () => WebHost.copyOut(WebHost.clipboard),

	web_is_dark: () => (typeof matchMedia !== 'undefined' && matchMedia('(prefers-color-scheme: dark)').matches ? 1 : 0),

	web_screen_size: (width, height) => {
		{{{ makeSetValue('width', 0, 'window.innerWidth', 'i32') }}};
		{{{ makeSetValue('height', 0, 'window.innerHeight', 'i32') }}};
	},

	web_js_sleep__async: 'auto',
	web_js_sleep: (milliseconds) => new Promise((resolve) => setTimeout(resolve, milliseconds)),

	web_js_wait_event__deps: ['$WebHost'],
	web_js_wait_event__async: 'auto',
	web_js_wait_event: (milliseconds) => new Promise((resolve) => {
		const done = () => {
			clearTimeout(timer);
			WebHost.wake = null;
			resolve();
		};
		const timer = setTimeout(done, WebHost.events.length ? 0 : milliseconds);
		if (!WebHost.events.length) WebHost.wake = done;
	}),

	web_js_wait_frame__async: 'auto',
	web_js_wait_frame: () => new Promise((resolve) => {
		// A page that is not visible has no frames. The app goes on there, slowly.
		const timer = setTimeout(() => {
			cancelAnimationFrame(frame);
			resolve();
		}, 250);
		const frame = requestAnimationFrame(() => {
			clearTimeout(timer);
			resolve();
		});
	}),

	// A turn for the browser without setTimeout's 4 milliseconds.
	web_js_turn__deps: ['$WebHost'],
	web_js_turn__async: 'auto',
	web_js_turn: () => new Promise((resolve) => {
		if (!WebHost.channel) WebHost.channel = new MessageChannel();
		WebHost.channel.port1.onmessage = () => {
			// An open port would keep Node running.
			WebHost.channel.port1.close();
			WebHost.channel = null;
			resolve();
		};
		WebHost.channel.port2.postMessage(0);
	}),
});
