// node_mounts.js - put before the programs that build_web.py runs in Node (the command line, which packs
// projects, and the tests). BUBBLERT_MOUNTS says which of the computer's folders they see, as JSON:
// { "/repo": "C:\\src\\BubbleRT" }. The other BUBBLERT_ and SDL_ variables are passed on.
Module.preRun = [].concat(Module.preRun || [], () => {
	for (const [name, value] of Object.entries(process.env)) {
		if (/^(BUBBLERT|SDL)_/.test(name)) ENV[name] = value;
	}
	for (const [path, folder] of Object.entries(JSON.parse(process.env.BUBBLERT_MOUNTS || '{}'))) {
		FS.mkdirTree(path);
		FS.mount(NODEFS, { root: folder }, path);
	}
});
