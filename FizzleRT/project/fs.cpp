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
	return path_simplify(fs_get_cwd() + "/" + p_path);
}

String fs_get_exe_dir() {
	char buf[4096];
	ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
	return n > 0 ? path_get_base_dir(String(buf, n)) : String(".");
}

#endif

bool fs_make_dir(const String &p_path) {
	String path = str_replace(p_path, "\\", "/");
	if (path.empty() || fs_dir_exists(path)) {
		return true;
	}
	String parent = path_get_base_dir(path);
	if (!parent.empty() && parent != path && !(parent.size() == 2 && parent[1] == ':')) {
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
