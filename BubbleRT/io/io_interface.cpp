#include "io_interface.h"

#include "../core/class_db.h"
#include "../core/math_funcs.h"
#include "../core/string_utils.h"
#include "../project/fs.h"

#include <algorithm>
#include <stdio.h>

// IoInterface

void IoInterface::_bind_methods() {
	ClassDB::bind_method(D_METHOD("SetPathUrl", "pathUrl"), &IoInterface::set_path_url);
	ClassDB::bind_method(D_METHOD("GetPathUrl"), &IoInterface::get_path_url);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "PathUrl"), "SetPathUrl", "GetPathUrl");

	ClassDB::bind_method(D_METHOD("GetFilePath", "path"), &IoInterface::get_file_path);
	ClassDB::bind_method(D_METHOD("LoadText", "assetPath"), &IoInterface::_load_text_bind);
	ClassDB::bind_method(D_METHOD("SaveText", "assetPath", "text"), &IoInterface::_save_text_bind);
	ClassDB::bind_method(D_METHOD("LoadBytes", "assetPath"), &IoInterface::_load_bytes_bind);
	ClassDB::bind_method(D_METHOD("SaveBytes", "assetPath", "bytes"), &IoInterface::_save_bytes_bind);
	ClassDB::bind_method(D_METHOD("GetFileListAll", "extension", "recursive"), &IoInterface::get_file_list_all, DEFVAL(""), DEFVAL(true));
	ClassDB::bind_method(D_METHOD("GetFileList", "path", "extension", "recursive"), &IoInterface::get_file_list, DEFVAL(""), DEFVAL(true));
	ClassDB::bind_method(D_METHOD("FileExists", "path"), &IoInterface::file_exists);
	ClassDB::bind_method(D_METHOD("DeleteFile", "path"), &IoInterface::delete_file);
	ClassDB::bind_method(D_METHOD("MoveFile", "source", "dest"), &IoInterface::move_file);
	ClassDB::bind_method(D_METHOD("CreateDirectory", "path"), &IoInterface::create_directory);
	ClassDB::bind_method(D_METHOD("DeleteDirectory", "path"), &IoInterface::delete_directory);
	ClassDB::bind_method(D_METHOD("DirectoryExists", "path"), &IoInterface::directory_exists);
	ClassDB::bind_method(D_METHOD("GetTempFilename"), &IoInterface::get_temp_filename);
	ClassDB::bind_method(D_METHOD("Request", "path", "reqType", "func"), &IoInterface::request);

	ClassDB::bind_integer_constant(get_class_static(), StringName(), "RequestTypeFile", REQUEST_TYPE_FILE);
	ClassDB::bind_integer_constant(get_class_static(), StringName(), "RequestTypeFileList", REQUEST_TYPE_FILE_LIST);
	ClassDB::bind_integer_constant(get_class_static(), StringName(), "RequestTypeDirCreate", REQUEST_TYPE_DIR_CREATE);
	ClassDB::bind_integer_constant(get_class_static(), StringName(), "RequestTypeDirExists", REQUEST_TYPE_DIR_EXISTS);
}

Variant IoInterface::_load_text_bind(const String &p_path) {
	String text;
	if (!load_text(p_path, text)) {
		return Variant();
	}
	return text;
}

Variant IoInterface::_load_bytes_bind(const String &p_path) {
	String bytes;
	if (!load_bytes(p_path, bytes)) {
		return Variant();
	}
	return bytes;
}

bool IoInterface::file_exists(const String &p_path) {
	String bytes;
	return load_bytes(p_path, bytes);
}

void IoInterface::move_file(const String &p_source, const String &p_dest) {
	String bytes;
	if (!load_bytes(p_source, bytes)) {
		ERR_PRINT("MoveFile: " + p_source + " not found.");
		return;
	}
	if (save_bytes(p_dest, bytes) == OK) {
		delete_file(p_source);
	}
}

String IoInterface::get_temp_filename() {
	static unsigned counter = 0;
	char name[64];
	sprintf(name, "fzrt%u_%u.tmp", (unsigned)Math::rand(), ++counter);
	return path_url + name;
}

void IoInterface::request(const String &p_path, int p_request_type, const Callable &p_func) {
	p_func.call(true, "");
}

// SystemIoBase

void SystemIoBase::_bind_methods() {
	ClassDB::bind_method(D_METHOD("GetFileUrl", "path"), &SystemIoBase::get_file_url);
}

String SystemIoBase::_with_url(const String &p_path) const {
	return p_path.find(path_url) == String::npos ? path_url + p_path : p_path;
}

bool SystemIoBase::_check_url(const String &p_path) const {
	if (p_path.find(path_url) == String::npos) {
		ERR_PRINT("Illegal Path: Path must start with " + path_url + ": " + p_path);
		return false;
	}
	return true;
}

bool SystemIoBase::load_bytes(const String &p_path, String &r_bytes) {
	String path = get_file_path(_with_url(p_path));
	if (path.empty() || !fs_file_exists(path)) {
		return false;
	}
	return fs_read_file(path, r_bytes);
}

Error SystemIoBase::save_bytes(const String &p_path, const String &p_bytes) {
	String path = get_file_path(_with_url(p_path));
	ERR_FAIL_COND_V_MSG(path.empty(), ERR_FILE_BAD_PATH, "Unable to save " + p_path);
	ERR_FAIL_COND_V_MSG(!fs_write_file(path, p_bytes), ERR_FILE_CANT_WRITE, "Unable to save " + p_path);
	return OK;
}

Array SystemIoBase::get_file_list(const String &p_path, const String &p_extension, bool p_recursive) {
	String path = str_replace(get_file_path(p_path), "\\", "/");
	Array assets;
	if (!fs_dir_exists(path)) {
		return assets;
	}
	if (!path.empty() && path[path.size() - 1] != '/') {
		path += "/";
	}
	std::vector<String> all;
	fs_list_files(path, all);
	// fs_list_files is recursive; split it into this folder's files and its folders.
	std::vector<String> dirs;
	for (size_t i = 0; i < all.size(); i++) {
		size_t slash = all[i].find('/');
		if (slash == String::npos) {
			if (p_extension.empty() || str_ends_with(all[i], p_extension)) {
				assets.push_back(get_file_url(path + all[i]));
			}
		} else {
			String dir = all[i].substr(0, slash);
			if (std::find(dirs.begin(), dirs.end(), dir) == dirs.end()) {
				dirs.push_back(dir);
			}
		}
	}
	for (size_t i = 0; i < dirs.size(); i++) {
		String directory = path + dirs[i];
		if (p_extension == "/") {
			assets.push_back(get_file_url(directory) + "/");
		}
		if (p_recursive) {
			assets.append_array(get_file_list(directory, p_extension, p_recursive));
		}
	}
	assets.sort();
	return assets;
}

int SystemIoBase::create_directory(const String &p_path) {
	if (!_check_url(p_path)) {
		return 1;
	}
	String path = get_file_path(p_path);
	if (path.empty()) {
		return 1;
	}
	if (fs_dir_exists(path)) {
		return 2;
	}
	return fs_make_dir(path) ? 0 : 1;
}

void SystemIoBase::delete_directory(const String &p_path) {
	if (!_check_url(p_path)) {
		return;
	}
	String path = get_file_path(p_path);
	if (!path.empty() && fs_dir_exists(path)) {
		fs_remove_dir(path);
	}
}

void SystemIoBase::delete_file(const String &p_path) {
	if (!_check_url(p_path)) {
		return;
	}
	String path = get_file_path(p_path);
	if (!path.empty()) {
		fs_remove_file(path);
	}
}

bool SystemIoBase::directory_exists(const String &p_path) {
	if (!_check_url(p_path)) {
		return false;
	}
	return fs_dir_exists(get_file_path(p_path));
}

// FileSystemIo

void FileSystemIo::_bind_methods() {
	ClassDB::bind_method(D_METHOD("Open", "path", "pathUrl"), &FileSystemIo::open);
	ClassDB::bind_method(D_METHOD("SetPath", "path"), &FileSystemIo::set_path);
	ClassDB::bind_method(D_METHOD("GetPath"), &FileSystemIo::get_path);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "Path"), "SetPath", "GetPath");
}

void FileSystemIo::set_path(const String &p_path) {
	path = str_replace(p_path, "\\", "/");
	if (path.empty() || path[path.size() - 1] != '/') {
		path += "/";
	}
}

void FileSystemIo::open(const String &p_path, const String &p_path_url) {
	set_path(p_path);
	path_url = p_path_url;
}

String FileSystemIo::get_file_path(const String &p_path) {
	String p = p_path;
	if (str_begins_with(p, path_url)) {
		p = path + p.substr(path_url.size());
	} else if (str_begins_with(p, "./")) {
		p = path + p.substr(2);
	}
	return str_replace(p, "\\", "/");
}

String FileSystemIo::get_file_url(const String &p_path) {
	String p = str_replace(p_path, "\\", "/");
	if (str_begins_with(p, path)) {
		return path_url + p.substr(path.size());
	}
	return str_replace(p, path, path_url);
}
