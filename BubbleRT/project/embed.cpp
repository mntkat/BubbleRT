#include "embed.h"

#include "../core/error_macros.h"
#include "fs.h"

static bool active = false;

bool embed_is_active() {
	return active;
}

#ifndef __APPLE__

bool embed_enter() {
	print_error("--embed is only supported on macOS.");
	return false;
}

#else

#include "../extension/bubblert_embed.h"

#include <limits.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

// Behind sandbox-exec. The paths are parameters, so nothing in one can add to the rules.
extern "C" int sandbox_init_with_parameters(const char *profile, uint64_t flags, const char *const parameters[], char **error);
extern "C" void sandbox_free_error(char *error);

// Everything is denied but this. No network, no other programs, no Apple events, no clipboard (the
// host has it), and no files of the user's.
static const char *PROFILE =
		"(version 1)\n"
		"(deny default)\n"
		"(import \"system.sb\")\n"
		"(allow file-read-metadata)\n"
		"(allow file-read* (subpath (param \"RUNTIME\")) (subpath (param \"DATA\")) (subpath (param \"TEMP\"))\n"
		"	(subpath \"/System\") (subpath \"/usr/lib\") (subpath \"/usr/share\")\n"
		"	(subpath \"/Library/Fonts\") (subpath \"/Library/Audio\") (subpath \"/Library/GPUBundles\")\n"
		"	(subpath \"/private/var/db/timezone\") (literal \"/\"))\n"
		"(allow file-write* (subpath (param \"DATA\")) (subpath (param \"TEMP\")))\n"
		"(deny file-write-create (vnode-type SYMLINK))\n"
		// An app can write files, so what it writes must not be loaded as code.
		"(deny file-map-executable)\n"
		"(allow file-map-executable (subpath (param \"RUNTIME\")) (subpath \"/System\") (subpath \"/usr/lib\")\n"
		"	(subpath \"/Library/GPUBundles\"))\n"
		"(allow process-info* (target self))\n"
		"(allow signal (target self))\n"
		"(allow sysctl-read)\n"
		"(allow user-preference-read (preference-domain \"kCFPreferencesAnyApplication\" \"com.apple.HIToolbox\"\n"
		"	\"com.apple.universalaccess\" \"com.apple.Metal\" \"com.apple.opengl\" \"com.apple.coreaudio\"))\n"
		"(allow iokit-open)\n"
		"(allow iokit-get-properties)\n"
		"(allow ipc-posix-shm-read* (ipc-posix-name-prefix \"apple.shm.\") (ipc-posix-name-prefix \"AudioIO\"))\n"
		"(allow ipc-posix-shm-write-data (ipc-posix-name-prefix \"AudioIO\"))\n"
		"(allow mach-lookup\n"
		"	(global-name \"com.apple.windowserver.active\")\n"
		"	(global-name \"com.apple.windowmanager.server\")\n"
		"	(global-name \"com.apple.CARenderServer\")\n"
		"	(global-name \"com.apple.fonts\")\n"
		"	(global-name \"com.apple.FontObjectsServer\")\n"
		"	(global-name \"com.apple.cfprefsd.agent\")\n"
		"	(global-name \"com.apple.cfprefsd.daemon\")\n"
		"	(global-name \"com.apple.MTLCompilerService\")\n"
		"	(xpc-service-name \"com.apple.MTLCompilerService\")\n"
		"	(global-name \"com.apple.cvmsServ\")\n"
		"	(global-name \"com.apple.audio.audiohald\")\n"
		"	(global-name \"com.apple.audio.coreaudiod\")\n"
		"	(global-name \"com.apple.audio.AudioComponentRegistrar\")\n"
		"	(global-name \"com.apple.audio.SystemSoundServer-OSX\"))\n";

static char temp_dir[PATH_MAX];

// The host does this too, unless it ended first. Only a folder named as the plugin names them.
static void remove_temp() {
	const char *name = strrchr(temp_dir, '/');
	if (name && strncmp(name, "/bubblert-web.", 14) == 0) {
		fs_remove_dir(temp_dir);
	}
}

// The app may never look at its events, so this does not rely on it.
static void *watch_host(void *) {
	char c;
	while (read(EMBED_LIFELINE, &c, 1) > 0) {
	}
	sleep(2); // It was asked to quit, and may have something to save.
	remove_temp();
	_exit(0);
	return NULL;
}

bool embed_enter() {
	struct stat st;
	void *memory = MAP_FAILED;
	if (fstat(EMBED_SOCKET, &st) != 0 || !S_ISSOCK(st.st_mode) || fstat(EMBED_LIFELINE, &st) != 0 || !S_ISFIFO(st.st_mode) ||
			(memory = mmap(NULL, EMBED_HEADER_BYTES, PROT_READ, MAP_SHARED, EMBED_MEMORY, 0)) == MAP_FAILED ||
			((EmbedShared *)memory)->version != EMBED_VERSION) {
		print_error("--embed is for a program that shows the app, such as the browser plugin.");
		return false;
	}
	munmap(memory, EMBED_HEADER_BYTES);

	char data[PATH_MAX];
	if (!realpath(fs_get_env("BUBBLERT_USER_DIR").c_str(), data) || !realpath(fs_get_temp_dir().c_str(), temp_dir)) {
		print_error("--embed needs BUBBLERT_USER_DIR and TMPDIR to be folders.");
		return false;
	}
	String runtime = fs_get_exe_dir();
	const char *parameters[] = { "RUNTIME", runtime.c_str(), "DATA", data, "TEMP", temp_dir, NULL };
	char *error = NULL;
	if (sandbox_init_with_parameters(PROFILE, 0, parameters, &error) != 0) {
		print_error(String("Cannot enter the sandbox: ") + (error ? error : "unknown error"));
		sandbox_free_error(error);
		return false;
	}
	pthread_t thread;
	if (pthread_create(&thread, NULL, watch_host, NULL) != 0) {
		print_error("Cannot start a thread.");
		return false;
	}
	pthread_detach(thread);
	atexit(remove_temp);
	setenv(EMBED_ENV, "1", 1); // For the extensions.
	active = true;
	return true;
}

#endif
