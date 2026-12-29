// player.js - runs BubbleRT apps (.fzx) in a web page.
//
//   import { play } from './player.js';
//   const app = await play({ container: document.querySelector('#app'), app: 'samples/bounce.fzx' });
//   const code = await app.ended;
//
// A page can show several apps, each in a container of its own. An app has a WebAssembly memory of its
// own and gets at nothing of the page but its canvas, sound, title and clipboard. It has no network.

const HERE = new URL('./', import.meta.url);
const HOME = '/bubblert';
const RUNTIME_FILES = [
	'fizzle.lua', 'libraries/bubblert.fzl', 'extensions/renderer/renderer.fzext', 'extensions/sdl12/sdl12.fzext',
	'extensions/box3d/box3d.fzext',
];

// The builds of the runtime, the fastest first.
const BUILDS = {
	jspi: 'bubblert_jspi.mjs', // The browser pauses WebAssembly by itself (JavaScript Promise Integration).
	asyncify: 'bubblert.mjs', // It only has WebAssembly's exceptions.
	basic: 'bubblert_basic.mjs', // It has neither, as Pale Moon.
};

// A function with a try and a catch_all.
const EXCEPTIONS = [0, 97, 115, 109, 1, 0, 0, 0, 1, 4, 1, 96, 0, 0, 3, 2, 1, 0, 10, 8, 1, 6, 0, 6, 64, 25, 11, 11];

function pickBuild() {
	if (typeof WebAssembly !== 'object') throw new Error('This browser has no WebAssembly, or it is turned off');
	if (!WebAssembly.validate(new Uint8Array(EXCEPTIONS))) return 'basic';
	return 'Suspending' in WebAssembly && 'promising' in WebAssembly ? 'jspi' : 'asyncify';
}

async function download(url) {
	const response = await fetch(url);
	if (!response.ok) throw new Error(`Cannot load ${url} (${response.status})`);
	return new Uint8Array(await response.arrayBuffer());
}

const programs = {}; // By build: a promise of its compiled WebAssembly, which all the apps of a page share.

function loadProgram(build, base) {
	const url = new URL(BUILDS[build].replace('.mjs', '.wasm'), base);
	const compile = async () => WebAssembly.compile(await download(url));
	// Some browsers cannot compile it while it loads (Pale Moon), and none can if the server gives it another type.
	programs[build] ??= (WebAssembly.compileStreaming ? WebAssembly.compileStreaming(fetch(url)).catch(compile) : compile()).catch((error) => {
		delete programs[build]; // The next app tries again.
		throw error;
	});
	return programs[build];
}

// A 32-bit browser may have no room until it has thrown away the apps that have ended.
async function instantiate(program, imports) {
	for (let tries = 1; ; tries++) {
		try {
			return await WebAssembly.instantiate(program, imports);
		} catch (error) {
			if (tries === 10 || !/memory/i.test(error)) throw error;
			await new Promise((resolve) => setTimeout(resolve, 500));
		}
	}
}

let runtimeFiles = null;

function loadRuntimeFiles(base) {
	runtimeFiles ??= Promise.all(RUNTIME_FILES.map(async (name) => [name, await download(new URL(name, base))])).catch((error) => {
		runtimeFiles = null; // The next app tries again.
		throw error;
	});
	return runtimeFiles;
}

/**
 * Starts an app.
 *   container  the element its canvas goes in. A resizable app fills it, so it needs a size.
 *   app        the .fzx: a URL, or its bytes (an ArrayBuffer or Uint8Array)
 *   name       the file's name, for an app that is given as bytes ('app.fzx'); a .lua or .fz file also runs
 *   args       the app's arguments
 *   env        environment variables for the runtime, such as BUBBLERT_RENDERER
 *   build      the build of the runtime, instead of the best one for the browser: jspi, asyncify or basic
 *   onPrint(text, isError), onTitle(text)   what the app prints, and its window's title
 * Returns, once it has been loaded, { ended, quit() }. ended is a promise of the exit code; it is rejected if
 * the app crashes. quit() asks the app to close, as a window's close button does.
 */
export async function play({ container, app, name, args = [], env = {}, build = pickBuild(), onPrint, onTitle }) {
	if (!BUILDS[build]) throw new Error(`There is no build '${build}'`);
	const base = new URL('runtime/', HERE);
	const isUrl = typeof app === 'string' || app instanceof URL;
	const [bytes, files, { default: createBubbleRT }, program] = await Promise.all([
		isUrl ? download(new URL(app, document.baseURI)) : new Uint8Array(app),
		loadRuntimeFiles(base),
		import(new URL(BUILDS[build], base)),
		loadProgram(build, base),
	]);
	const file = '/app/' + (name ?? (isUrl ? new URL(app, document.baseURI).pathname.split('/').pop() : 'app.fzx'));

	let end, crash;
	const ended = new Promise((resolve, reject) => ([end, crash] = [resolve, reject]));
	ended.catch(() => {}); // It may be of no interest.
	const module = {
		container,
		onTitle,
		instantiateWasm: (imports, done) => {
			instantiate(program, imports).then((instance) => done(instance, program)).catch(crash);
			return {};
		},
		arguments: [file, ...args],
		print: (text) => (onPrint ? onPrint(text, false) : console.log(text)),
		printErr: (text) => (onPrint ? onPrint(text, true) : console.error(text)),
		stdin: () => null, // Always at its end.
		locateFile: (path) => new URL(path, base).href,
		noInitialRun: true,
		onExit: (code) => end(code),
		onAbort: (reason) => crash(new Error(`The app crashed: ${reason}`)),
		preRun: [({ FS, ENV }) => {
			Object.assign(ENV, { BUBBLERT_HOME: HOME, BUBBLERT_USER_DIR: '/user' }, env);
			for (const [path, data] of files) {
				FS.mkdirTree(`${HOME}/${path}`.replace(/\/[^/]*$/, ''));
				FS.writeFile(`${HOME}/${path}`, data);
			}
			FS.mkdirTree('/app');
			FS.writeFile(file, bytes);
			FS.mkdirTree('/user');
			FS.chdir('/app');
		}],
	};
	const { FS, IDBFS, callMain, Asyncify } = await Promise.race([createBubbleRT(module), ended]);
	// At its end the program would close the storage, even while files are being saved.
	const quitStorage = IDBFS.quit;
	IDBFS.quit = () => {};
	const closeStorage = () => (storage?.idbPersistState ? setTimeout(closeStorage, 50) : quitStorage());
	let storage = null;

	// user:// is kept in the browser's storage for this site.
	let kept = false;
	const sync = (load) => new Promise((resolve, reject) => FS.syncfs(load, (error) => (error ? reject(error) : resolve())));
	try {
		storage = FS.mount(IDBFS, { autoPersist: true }, '/user').mount;
		await sync(true);
		kept = true;
	} catch (error) {
		// Such as in a private window.
		console.warn('BubbleRT: what the app saves will be lost when the page closes.', error);
	}
	Promise.resolve().then(async () => {
		await callMain(module.arguments);
		if (Asyncify?.currData) await Asyncify.whenDone(); // main() goes on after its first pause.
	}).catch((error) => {
		if (error?.name !== 'ExitStatus') crash(error);
	});
	return {
		ended: ended.then(async (code) => {
			if (kept) await sync(false).catch(() => {});
			closeStorage();
			return code;
		}),
		quit: () => module.requestQuit?.(),
	};
}
