// fs.h - the few file system calls the packager and runner need (Win32, with a POSIX fallback).
#ifndef FZ_FS_H
#define FZ_FS_H

#include "../core/typedefs.h"

#include <vector>

bool fs_read_file(const String &p_path, String &r_data);
bool fs_write_file(const String &p_path, const String &p_data);
bool fs_file_exists(const String &p_path);
bool fs_dir_exists(const String &p_path);
// Creates the folder and its parents.
bool fs_make_dir(const String &p_path);
bool fs_remove_file(const String &p_path);
// Removes a folder and everything in it.
bool fs_remove_dir(const String &p_path);
// Every file under p_dir, as paths relative to it with '/' separators, sorted.
void fs_list_files(const String &p_dir, std::vector<String> &r_files);
String fs_get_cwd();
String fs_absolute(const String &p_path);
// The system's temporary folder, ending in '/'.
String fs_get_temp_dir();
// Folder of the running executable, with '/' separators.
String fs_get_exe_dir();
String fs_get_env(const String &p_name);

#endif
