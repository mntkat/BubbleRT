#include "fs.h"

#include "../core/string_utils.h"

#include <algorithm>
#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __APPLE__
#include <limits.h>
#include <mach-o/dyld.h>
#endif
#endif

bool fs_read_file(const String &p_path, String &r_data) {
	FILE *f = fopen(p_path.c_str(), "rb");
	if (!f) {
		return false;
	}
	r_data.clear();
	char buf[16384];
	size_t n;
	while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
		r_data.append(buf, n);
	}
	fclose(f);
	return true;
}

bool fs_write_file(const String &p_path, const String &p_data) {
	FILE *f = fopen(p_path.c_str(), "wb");
	if (!f) {
		return false;
	}
	size_t n = fwrite(p_data.data(), 1, p_data.size(), f);
	fclose(f);
	return n == p_data.size();
}

#ifdef _WIN32

bool fs_file_exists(const String &p_path) {
	DWORD a = GetFileAttributesA(p_path.c_str());
	return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool fs_dir_exists(const String &p_path) {
	DWORD a = GetFileAttributesA(p_path.c_str());
	return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static bool make_one_dir(const String &p_path) {
	return CreateDirectoryA(p_path.c_str(), NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
}

bool fs_remove_file(const String &p_path) {
	return DeleteFileA(p_path.c_str()) != 0;
}

static void list_into(const String &p_root, const String &p_rel, std::vector<String> &r_files) {
	String pattern = p_root + (p_rel.empty() ? "" : "/" + p_rel) + "/*";
	WIN32_FIND_DATAA fd;
	HANDLE h = FindFirstFileA(pattern.c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE) {
		return;
	}
	do {
		String name = fd.cFileName;
		if (name == "." || name == "..") {
			continue;
		}
		String rel = p_rel.empty() ? name : p_rel + "/" + name;
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
			list_into(p_root, rel, r_files);
		} else {
			r_files.push_back(rel);
		}
	} while (FindNextFileA(h, &fd));
	FindClose(h);
}

static void list_dirs(const String &p_root, const String &p_rel, std::vector<String> &r_dirs) {
	String pattern = p_root + (p_rel.empty() ? "" : "/" + p_rel) + "/*";
	WIN32_FIND_DATAA fd;
	HANDLE h = FindFirstFileA(pattern.c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE) {
		return;
	}
	do {
		String name = fd.cFileName;
		if (name == "." || name == ".." || !(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
			continue;
		}
		String rel = p_rel.empty() ? name : p_rel + "/" + name;
		r_dirs.push_back(rel);
		list_dirs(p_root, rel, r_dirs);
	} while (FindNextFileA(h, &fd));
	FindClose(h);
}

String fs_get_cwd() {
	char buf[MAX_PATH * 2];
	DWORD n = GetCurrentDirectoryA(sizeof(buf), buf);
	return str_replace(String(buf, n), "\\", "/");
}

String fs_absolute(const String &p_path) {
	char buf[MAX_PATH * 2];
	DWORD n = GetFullPathNameA(p_path.c_str(), sizeof(buf), buf, NULL);
	if (n == 0 || n >= sizeof(buf)) {
		return str_replace(p_path, "\\", "/");
	}
	return str_replace(String(buf, n), "\\", "/");
}

bool fs_remove_dir(const String &p_path) {
	std::vector<String> files;
	fs_list_files(p_path, files);
	for (size_t i = 0; i < files.size(); i++) {
		DeleteFileA((p_path + "/" + files[i]).c_str());
	}
	// Then the folders, deepest first.
	std::vector<String> dirs;
	list_dirs(p_path, "", dirs);
	for (size_t i = dirs.size(); i-- > 0;) {
		RemoveDirectoryA((p_path + "/" + dirs[i]).c_str());
	}
	return RemoveDirectoryA(p_path.c_str()) != 0;
}

String fs_get_temp_dir() {
	char buf[MAX_PATH * 2];
	DWORD n = GetTempPathA(sizeof(buf), buf);
	String dir = str_replace(String(buf, n), "\\", "/");
	if (dir.empty() || dir[dir.size() - 1] != '/') {
		dir += "/";
	}
	return dir;
}

String fs_get_exe_dir() {
	char buf[MAX_PATH * 2];
	DWORD n = GetModuleFileNameA(NULL, buf, sizeof(buf));
	return path_get_base_dir(str_replace(String(buf, n), "\\", "/"));
}

#else

bool fs_file_exists(const String &p_path) {
	struct stat st;
	return stat(p_path.c_str(), &st) == 0 && !S_ISDIR(st.st_mode);
}

bool fs_dir_exists(const String &p_path) {
	struct stat st;
	return stat(p_path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

static bool make_one_dir(const String &p_path) {
	return mkdir(p_path.c_str(), 0755) == 0 || fs_dir_exists(p_path);
}

bool fs_remove_file(const String &p_path) {
	return remove(p_path.c_str()) == 0;
}

static void list_into(const String &p_root, const String &p_rel, std::vector<String> &r_files) {
	String dir = p_root + (p_rel.empty() ? "" : "/" + p_rel);
	DIR *d = opendir(dir.c_str());
	if (!d) {
		return;
	}
	struct dirent *ent;
	while ((ent = readdir(d)) != NULL) {
		String name = ent->d_name;
		if (name == "." || name == "..") {
			continue;
		}
		String rel = p_rel.empty() ? name : p_rel + "/" + name;
		if (fs_dir_exists(p_root + "/" + rel)) {
			list_into(p_root, rel, r_files);
		} else {
			r_files.push_back(rel);
		}
	}
	closedir(d);
}

String fs_get_cwd() {
	char buf[4096];
	return getcwd(buf, sizeof(buf)) ? String(buf) : String(".");
}

String fs_absolute(const String &p_path) {
	if (!p_path.empty() && p_path[0] == '/') {
		return path_simplify(p_path);
	}
#ifdef __3DS__
	if (p_path.find(":/") != String::npos) {
		return path_simplify(p_path); // On a device: sdmc:/ or romfs:/.
	}
#endif
	return path_simplify(fs_get_cwd() + "/" + p_path);
}

bool fs_remove_dir(const String &p_path) {
	std::vector<String> files;
	fs_list_files(p_path, files);
	for (size_t i = 0; i < files.size(); i++) {
		remove((p_path + "/" + files[i]).c_str());
	}
	// Folders left empty: remove them deepest first by trying until none go.
	for (int pass = 0; pass < 64; pass++) {
		if (rmdir(p_path.c_str()) == 0) {
			return true;
		}
		DIR *d = opendir(p_path.c_str());
		if (!d) {
			return false;
		}
		struct dirent *ent;
		bool any = false;
		while ((ent = readdir(d)) != NULL) {
			String name = ent->d_name;
			if (name != "." && name != ".." && fs_dir_exists(p_path + "/" + name)) {
				fs_remove_dir(p_path + "/" + name);
				any = true;
			}
		}
		closedir(d);
		if (!any) {
			return false;
		}
	}
	return false;
}

String fs_get_temp_dir() {
	const char *t = getenv("TMPDIR");
	String dir = t ? String(t) : String("/tmp");
	if (dir[dir.size() - 1] != '/') {
		dir += "/";
	}
	return dir;
}

String fs_get_exe_dir() {
#ifdef __APPLE__
	char path[4096], real[PATH_MAX];
	uint32_t size = sizeof(path);
	if (_NSGetExecutablePath(path, &size) != 0) {
		return ".";
	}
	return path_get_base_dir(String(realpath(path, real) ? real : path));
#elif defined(__EMSCRIPTEN__)
	// There is no executable file. Whoever starts the module says where it put the runtime's files.
	String home = fs_get_env("BUBBLERT_HOME");
	return home.empty() ? String("/bubblert") : home;
#elif defined(__3DS__)
	return "romfs:"; // The files that build_3ds.py packs into the .3dsx.
#else
	char buf[4096];
	ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
	return n > 0 ? path_get_base_dir(String(buf, n)) : String(".");
#endif
}

#endif

bool fs_make_dir(const String &p_path) {
	String path = str_replace(p_path, "\\", "/");
	if (path.empty() || fs_dir_exists(path)) {
		return true;
	}
	String parent = path_get_base_dir(path);
	if (!parent.empty() && parent != path && parent[parent.size() - 1] != ':') { // Not a drive.
		if (!fs_make_dir(parent)) {
			return false;
		}
	}
	return make_one_dir(path);
}

void fs_list_files(const String &p_dir, std::vector<String> &r_files) {
	r_files.clear();
	list_into(p_dir, "", r_files);
	std::sort(r_files.begin(), r_files.end());
}

String fs_get_env(const String &p_name) {
	const char *v = getenv(p_name.c_str());
	return v ? String(v) : String();
}
