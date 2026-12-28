// main.cpp - the BubbleRT command line.
//
//   BubbleRT build <project.fzproj> [-o <output>]   pack a project into .fzx / .fzl
//   BubbleRT run <app.fzx> [--lib <lib.fzl>]... [-- args...]
//   BubbleRT info <package>                          print a package's header and files
//   BubbleRT <app.fzx | file.fz | file.lua> [args...]
//
// Before the command, `--ext <file.fzext>` (any number of times) loads a native extension, in
// addition to the installed ones (the "extensions" folder next to the executable).
// `--embed`, only as the first argument, is how the browser plugin runs an app.

#include "core/register_core_types.h"
#include "core/string_utils.h"
#include "extension/native_extension.h"
#include "io/io_manager.h"
#include "project/app.h"
#include "project/embed.h"
#include "project/project.h"
#include "scene/register_scene_types.h"
#include "script/lua_script_types.h"

#include <stdio.h>
#include <string.h>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

static const char *USAGE =
		"BubbleRT - runtime for fizzle apps\n"
		"\n"
		"usage:\n"
		"  BubbleRT build <project.fzproj> [-o <output>]   pack a project into .fzx (app) or .fzl (library)\n"
		"  BubbleRT run <app.fzx> [--lib <lib.fzl>]... [-- args...]\n"
		"  BubbleRT info <package.fzx|.fzl>\n"
		"  BubbleRT <app.fzx | file.fz | file.lua> [args...]\n"
		"\n"
		"options (before the command):\n"
		"  --ext <file.fzext>   load a native extension (also: the extensions folder next to BubbleRT)\n";

static int cmd_build(int argc, char **argv) {
	String project, output;
	for (int i = 0; i < argc; i++) {
		if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
			output = argv[++i];
		} else if (project.empty()) {
			project = argv[i];
		} else {
			fprintf(stderr, "build: unexpected argument '%s'\n", argv[i]);
			return 2;
		}
	}
	if (project.empty()) {
		fputs(USAGE, stderr);
		return 2;
	}
	ProjectBuilder builder;
	return builder.build(project, output) == OK ? 0 : 1;
}

static int cmd_run(int argc, char **argv) {
	String app;
	std::vector<String> libs, args;
	int i = 0;
	for (; i < argc; i++) {
		if (strcmp(argv[i], "--lib") == 0 && i + 1 < argc) {
			libs.push_back(argv[++i]);
		} else if (strcmp(argv[i], "--") == 0) {
			i++;
			break;
		} else if (app.empty()) {
			app = argv[i];
		} else {
			break;
		}
	}
	for (; i < argc; i++) {
		args.push_back(argv[i]);
	}
	if (app.empty()) {
		fputs(USAGE, stderr);
		return 2;
	}
	return app_run_package(app, libs, args);
}

static int dispatch(int argc, char **argv) {
	if (argc < 2 || strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
		fputs(USAGE, argc < 2 ? stderr : stdout);
		return argc < 2 ? 2 : 0;
	}
	String cmd = argv[1];
	if (cmd == "build") {
		return cmd_build(argc - 2, argv + 2);
	}
	if (cmd == "run") {
		return cmd_run(argc - 2, argv + 2);
	}
	if (cmd == "info") {
		if (argc < 3) {
			fputs(USAGE, stderr);
			return 2;
		}
		return app_print_info(argv[2]);
	}
	std::vector<String> args;
	for (int i = 2; i < argc; i++) {
		args.push_back(argv[i]);
	}
	if (str_ends_with(cmd, ".fzx")) {
		return app_run_package(cmd, std::vector<String>(), args);
	}
	if (str_ends_with(cmd, ".fz") || str_ends_with(cmd, ".lua")) {
		return app_run_file(cmd, args);
	}
	fprintf(stderr, "Unknown command or file type: %s\n\n%s", argv[1], USAGE);
	return 2;
}

int main(int argc, char **argv) {
	// Leading --ext options, taken out of the argument list.
	std::vector<String> ext_files;
	std::vector<char *> rest;
	rest.push_back(argv[0]);
	int i = 1;
	// --embed comes first of all: how the browser plugin runs an app (see project/embed.h).
	if (argc > 1 && strcmp(argv[1], "--embed") == 0) {
		if (!embed_enter()) {
			return 1;
		}
		i++;
	}
	for (; !embed_is_active() && i + 1 < argc && strcmp(argv[i], "--ext") == 0; i += 2) {
		ext_files.push_back(argv[i + 1]);
	}
	for (; i < argc; i++) {
		rest.push_back(argv[i]);
	}
	rest.push_back(NULL);

	register_core_types();
	register_extension_types();
	NativeExtensionManager::load_installed();
	bool ext_ok = true;
	for (size_t e = 0; e < ext_files.size(); e++) {
		if (NativeExtensionManager::load_extension(ext_files[e]).is_null()) {
			fprintf(stderr, "Cannot load the native extension %s\n", ext_files[e].c_str());
			ext_ok = false;
		}
	}
	NativeExtensionManager::initialize_extensions(FZ_INITIALIZATION_CORE);
	register_lua_script_types();
	register_io_types();
	register_scene_types();
	NativeExtensionManager::initialize_extensions(FZ_INITIALIZATION_SCRIPT);

	int code = ext_ok ? dispatch((int)rest.size() - 1, &rest[0]) : 1;

	unregister_scene_types();
	NativeExtensionManager::unload_all();
	unregister_core_types();
#ifdef __EMSCRIPTEN__
	emscripten_force_exit(code); // What main() returns is lost if Asyncify has paused it.
#endif
	return code;
}
