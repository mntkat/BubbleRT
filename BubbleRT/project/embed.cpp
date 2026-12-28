#include "embed.h"

#include "../core/error_macros.h"
#include "fs.h"

static bool active = false;

bool embed_is_active() {
	return active;
}

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#include "../extension/bubblert_embed.h"

#include <stdio.h>
#include <stdlib.h>

static String temp_dir;

// The host does this too, unless it ended first. Only a folder named as the plugin names them.
static void remove_temp() {
	size_t slash = temp_dir.rfind('/');
	if (slash != String::npos && temp_dir.compare(slash, 14, "/bubblert-web.") == 0) {
		fs_remove_dir(temp_dir);
	}
}

// The app may never look at its events, so this does not rely on it.
static DWORD WINAPI watch_host(LPVOID p_lifeline) {
	char c;
	DWORD n;
	while (ReadFile((HANDLE)p_lifeline, &c, 1, &n, NULL) && n > 0) {
	}
	Sleep(2000); // It was asked to quit, and may have something to save.
	remove_temp();
	TerminateProcess(GetCurrentProcess(), 0);
	return 0;
}

// Whether the process is in an AppContainer (Windows 8 and later). Looked up, as the runtime does
// without advapi32.dll otherwise.
static bool is_in_container() {
	typedef BOOL(WINAPI * OpenToken)(HANDLE, DWORD, PHANDLE);
	typedef BOOL(WINAPI * GetInformation)(HANDLE, int, LPVOID, DWORD, PDWORD);
	const int token_is_app_container = 29;
	HMODULE dll = LoadLibraryA("advapi32.dll");
	OpenToken open_token = dll ? (OpenToken)GetProcAddress(dll, "OpenProcessToken") : NULL;
	GetInformation get_information = dll ? (GetInformation)GetProcAddress(dll, "GetTokenInformation") : NULL;
	HANDLE token = NULL;
	DWORD contained = 0, size = 0;
	if (!open_token || !get_information || !open_token(GetCurrentProcess(), TOKEN_QUERY, &token)) {
		return false;
	}
	BOOL ok = get_information(token, token_is_app_container, &contained, sizeof(contained), &size);
	CloseHandle(token);
	return ok && contained;
}

// A process cannot put itself in an AppContainer, so on Windows the host starts it in one. It has no
// capabilities there: no network, and of the files only the system's and what the host gave it.
bool embed_enter() {
	unsigned handles[4];
	EmbedShared *shared = NULL;
	if (sscanf(fs_get_env(EMBED_ENV).c_str(), "%x %x %x %x", &handles[0], &handles[1], &handles[2], &handles[3]) == 4) {
		shared = (EmbedShared *)MapViewOfFile((HANDLE)(size_t)handles[0], FILE_MAP_READ, 0, 0, EMBED_HEADER_BYTES);
	}
	HANDLE lifeline = (HANDLE)(size_t)handles[3];
	if (!shared || shared->version != EMBED_VERSION || GetFileType(lifeline) != FILE_TYPE_PIPE) {
		print_error("--embed is for a program that shows the app, such as the browser plugin.");
		return false;
	}
	UnmapViewOfFile(shared);
	if (!is_in_container()) {
		print_error("--embed needs to be started in an AppContainer.");
		return false;
	}
	temp_dir = fs_get_env("BUBBLERT_TEMP_DIR");
	if (!fs_dir_exists(fs_get_env("BUBBLERT_USER_DIR")) || !fs_dir_exists(temp_dir)) {
		print_error("--embed needs BUBBLERT_USER_DIR and BUBBLERT_TEMP_DIR to be folders.");
		return false;
	}
	temp_dir = fs_absolute(temp_dir);
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
	HANDLE thread = CreateThread(NULL, 0, watch_host, lifeline, 0, NULL);
	if (!thread) {
		print_error("Cannot start a thread.");
		return false;
	}
	CloseHandle(thread);
	atexit(remove_temp);
	active = true;
	return true;
}

#elif !defined(__APPLE__)

bool embed_enter() {
	print_error("--embed is only supported on Windows and macOS.");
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
