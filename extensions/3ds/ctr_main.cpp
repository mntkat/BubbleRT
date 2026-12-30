// ctr_main.cpp - the program on a Nintendo 3DS: what main.cpp's command line is elsewhere.
//
// It runs the first of these that there is:
//   - the .fzx or .lua file named as its argument, as with `3dslink BubbleRT.3dsx --args <file>`
//   - romfs:/app.fzx, in a .3dsx that build_3ds.py made of one app
//   - what the user picks in a menu of sdmc:/3ds/BubbleRT/apps and romfs:/samples
//
// What an app prints goes to sdmc:/3ds/BubbleRT/log.txt, and is shown if the app fails.

#include "../../BubbleRT/core/class_db.h"
#include "../../BubbleRT/core/register_core_types.h"
#include "../../BubbleRT/core/string_utils.h"
#include "../../BubbleRT/extension/native_extension.h"
#include "../../BubbleRT/io/io_manager.h"
#include "../../BubbleRT/project/app.h"
#include "../../BubbleRT/project/fs.h"
#include "../../BubbleRT/scene/register_scene_types.h"
#include "../../BubbleRT/script/lua_script_types.h"

extern "C" {
#include <3ds.h>
}
#include <algorithm>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern "C" {
// Lua's parser and the interpreter nest deeply: the usual 32 KB is far too little.
u32 __stacksize__ = 1024 * 1024;
// For the GPU, sound and SDL's surfaces. Lua and the engine have the rest.
u32 __ctru_linear_heap_size = 20 * 1024 * 1024;
}

#define DATA_DIR "sdmc:/3ds/BubbleRT"
#define LOG_FILE DATA_DIR "/log.txt"
#define TEMP_DIR DATA_DIR "/temp"

#ifdef BUBBLERT_TESTS
int bubblert_tests_main(int argc, char **argv); // tests/test_main.cpp
#endif

static void start_console() {
	gfxSetDoubleBuffering(GFX_TOP, false);
	gfxSetDoubleBuffering(GFX_BOTTOM, false);
	static PrintConsole bottom, top;
	consoleInit(GFX_BOTTOM, &bottom);
	consoleInit(GFX_TOP, &top);
	consoleSelect(&top);
}

// The console is printed to directly: stdout and stderr are the log.
static FILE *console;

static void show(const String &p_text) {
	fputs(p_text.c_str(), console);
	fflush(console);
	gfxFlushBuffers();
}

static bool app_ran = false; // Since the last wait_key.

// Waits for one of the keys. Returns 0 when the system closes the program.
static u32 wait_key(u32 p_keys) {
	static u32 used = 0;
	while (aptMainLoop()) {
		hidScanInput();
		// The START that closed an app is still down here. It is not for the menu.
		if (app_ran) {
			used = hidKeysHeld();
			app_ran = false;
		}
		used &= hidKeysHeld();
		u32 down = hidKeysDownRepeat() & ~used;
		if (down & p_keys) {
			return down;
		}
		gspWaitForVBlank();
	}
	return 0;
}

static void add_apps(const String &p_dir, std::vector<String> &r_apps) {
	std::vector<String> files;
	if (!fs_dir_exists(p_dir)) {
		return;
	}
	fs_list_files(p_dir, files);
	for (size_t i = 0; i < files.size(); i++) {
		if (str_ends_with(str_to_lower(files[i]), ".fzx")) {
			r_apps.push_back(path_join(p_dir, files[i]));
		}
	}
}

// Returns the app the user picks, or nothing to end the program.
static String pick_app(const std::vector<String> &p_apps, size_t &r_at) {
	const size_t rows = 22;
	for (;;) {
		String text = "\x1b[2J\x1b[1;1H\x1b[36mBubbleRT\x1b[0m   A: run   START: exit\n\n";
		if (p_apps.empty()) {
			text += "There are no apps. Put .fzx files in\n" DATA_DIR "/apps\n";
		}
		size_t first = r_at >= rows ? r_at - rows + 1 : 0;
		for (size_t i = first; i < p_apps.size() && i < first + rows; i++) {
			String name = path_get_file(p_apps[i]);
			name = name.substr(0, fz_min(name.size() - 4, (size_t)40));
			text += (i == r_at ? "\x1b[7m " : " ") + name + (i == r_at ? " \x1b[0m\n" : "\n");
		}
		show(text);
		u32 key = wait_key(KEY_UP | KEY_DOWN | KEY_A | KEY_START);
		if (!key || (key & KEY_START)) {
			return String();
		}
		if (p_apps.empty()) {
			continue;
		}
		if (key & KEY_A) {
			return p_apps[r_at];
		}
		r_at = (r_at + (key & KEY_DOWN ? 1 : p_apps.size() - 1)) % p_apps.size();
	}
}

static int run_app(const String &p_path) {
	show("\x1b[2J\x1b[1;1HStarting " + path_get_file(p_path) + "...\n\n"
			"Touch: mouse, with L the right button\n"
			"+Pad, Circle Pad: arrow keys\n"
			"A: Enter   B: Escape   X: Space   Y: Tab\n"
			"R and up or down, C Stick: mouse wheel\n"
			"SELECT: keyboard   START: close the app\n");
	if (!str_begins_with(p_path, "romfs:")) { // Those are compiled already.
		show("\nThe first start takes a minute or two.\n");
	}
	int code;
	if (str_ends_with(str_to_lower(p_path), ".lua") || str_ends_with(str_to_lower(p_path), ".fz")) {
		code = app_run_file(p_path, std::vector<String>());
	} else {
		std::vector<String> libraries, files;
		if (fs_dir_exists(DATA_DIR "/libraries")) {
			fs_list_files(DATA_DIR "/libraries", files);
		}
		for (size_t i = 0; i < files.size(); i++) {
			if (str_ends_with(str_to_lower(files[i]), ".fzl")) {
				libraries.push_back(path_join(DATA_DIR "/libraries", files[i]));
			}
		}
		code = app_run_package(p_path, libraries, std::vector<String>());
	}
	// The app may have left its window open.
	CallError error;
	if (ClassDB::class_exists("Renderer")) {
		ClassDB::class_call_static("Renderer", "close_window", NULL, 0, error);
	}
	if (ClassDB::class_exists("SDL12")) {
		ClassDB::class_call_static("SDL12", "close_window", NULL, 0, error);
	}
	fflush(stdout);
	app_ran = true;
	return code;
}

static void show_failure() {
	String log;
	fs_read_file(LOG_FILE, log);
	const size_t most = 1000;
	if (log.size() > most) {
		log = "..." + log.substr(log.size() - most);
	}
	show("\x1b[2J\x1b[1;1H\x1b[31mThe app failed.\x1b[0m  B: go on\n\n" + log);
	wait_key(KEY_A | KEY_B | KEY_START);
}

// C++ code cannot go on without memory. (Lua can: there it is an error like others.)
static void *reserve;

static void out_of_memory() {
	if (reserve) { // For what follows.
		free(reserve);
		reserve = NULL;
	}
	std::set_new_handler(NULL);
	printf("ERROR: Out of memory.\nexit code 1\n");
	fflush(stdout);
	start_console();
	fputs("\x1b[31mOut of memory.\x1b[0m\n\nThis app needs more than the 3DS has.  B: exit\n", console);
#ifndef BUBBLERT_TESTS
	wait_key(KEY_A | KEY_B | KEY_START);
#endif
	_exit(1);
}

int main(int argc, char **argv) {
	reserve = malloc(256 * 1024);
	std::set_new_handler(out_of_memory);
	osSetSpeedupEnable(true); // On a New 3DS.
	gfxInitDefault();
	romfsInit();
	fs_make_dir(TEMP_DIR);
	setenv("TMPDIR", TEMP_DIR, 1);
	setenv("BUBBLERT_USER_DIR", DATA_DIR, 1);
	setenv("BUBBLERT_COMPILED", DATA_DIR "/compiled", 1);

	start_console();
	console = stdout;
	FILE *log = fopen(LOG_FILE, "w");
	if (log) { // Without an SD card, there is no log.
		setvbuf(log, NULL, _IOLBF, 1024);
		stdout = stderr = log;
	}

#ifdef BUBBLERT_TESTS
	{
		setenv("BUBBLERT_TEST_OUTPUT", DATA_DIR "/test-output", 1);
		char name[] = "tests", dir[] = "romfs:/tests";
		char *args[] = { name, dir, NULL };
		show("Running the tests...\n");
		int code = bubblert_tests_main(2, args);
		printf("exit code %d\n", code);
		fflush(stdout);
		show(code ? "Failed: see " LOG_FILE "\n" : "Passed\n");
		gfxExit();
		return code;
	}
#endif

	register_core_types();
	register_extension_types();
	NativeExtensionManager::load_installed();
	NativeExtensionManager::initialize_extensions(FZ_INITIALIZATION_CORE);
	register_lua_script_types();
	register_io_types();
	register_scene_types();
	NativeExtensionManager::initialize_extensions(FZ_INITIALIZATION_SCRIPT);

	String only;
	if (argc > 1) {
		only = argv[1];
	} else if (fs_file_exists("romfs:/app.fzx")) {
		only = "romfs:/app.fzx";
	} else if (fs_file_exists("romfs:/app.lua")) {
		only = "romfs:/app.lua";
	}

	int code = 0;
	if (!only.empty()) {
		code = run_app(only);
		printf("exit code %d\n", code);
		fflush(stdout);
		if (code) {
			start_console();
			show_failure();
		}
	} else {
		std::vector<String> apps;
		size_t at = 0;
		add_apps(DATA_DIR "/apps", apps);
		add_apps("romfs:/samples", apps);
		for (;;) {
			String app = pick_app(apps, at);
			if (app.empty()) {
				break;
			}
			if (stdout != console) { // Each app has its own log.
				freopen(LOG_FILE, "w", stdout);
				setvbuf(stdout, NULL, _IOLBF, 1024);
			}
			code = run_app(app);
			start_console();
			if (code && aptMainLoop()) {
				show_failure();
			}
		}
	}

	unregister_scene_types();
	NativeExtensionManager::unload_all();
	unregister_core_types();
	romfsExit();
	gfxExit();
	return code;
}
