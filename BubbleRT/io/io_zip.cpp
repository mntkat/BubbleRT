#include "io_zip.h"

#include "../core/class_db.h"
#include "../core/json.h"
#include "../core/string_utils.h"
#include "../project/fs.h"

// VirtualIo

void VirtualIo::load_file_system_json() {
	vfs = Dictionary();
	String text;
	if (!load_text(path_url + "filesystem.json", text)) {
		return;
	}
	Variant v;
	if (JSON::parse(text, v) == OK && v.get_type() == Variant::DICTIONARY) {
		vfs = v.as_dictionary();
	}
}

String VirtualIo::get_virtual_file_path(const String &p_path) const {
	String path = p_path;
	if (str_begins_with(path, path_url)) {
		path = path.substr(path_url.size());
	} else if (str_begins_with(path, "./")) {
		path = path.substr(2);
	}
	path = str_replace(path, "\\/", "/");
	path = str_replace(path, "\\", "/");
	return path;
}

String VirtualIo::get_file_path(const String &p_path) {
	String bytes;
	if (!load_bytes(p_path, bytes)) {
		return String();
	}
	String temp = fs_get_temp_dir() + path_get_file(get_virtual_file_path(p_path));
	ERR_FAIL_COND_V_MSG(!fs_write_file(temp, bytes), String(), "Cannot write " + temp);
	return temp;
}

static Array entries(const Dictionary &p_folder, const char *p_key) {
	Variant v = p_folder.get(p_key);
	return v.get_type() == Variant::ARRAY ? v.as_array() : Array();
}

static bool path_matches(const String &p_entry_path, const String &p_path) {
	return p_path == p_entry_path || (str_ends_with(p_path, "/") && p_entry_path + "/" == p_path);
}

bool VirtualIo::_find(const String &p_path, const Dictionary *p_folder, Dictionary &r_entry, bool &r_is_folder) const {
	const Dictionary &root = p_folder ? *p_folder : vfs;
	Array folders = entries(root, "folders");
	for (int i = 0; i < folders.size(); i++) {
		Dictionary f = folders[i].as_dictionary();
		if (path_matches(f.get("path").as_string(), p_path)) {
			r_entry = f;
			r_is_folder = true;
			return true;
		}
		if (_find(p_path, &f, r_entry, r_is_folder)) {
			return true;
		}
	}
	Array files = entries(root, "files");
	for (int i = 0; i < files.size(); i++) {
		Dictionary f = files[i].as_dictionary();
		if (path_matches(f.get("path").as_string(), p_path)) {
			r_entry = f;
			r_is_folder = false;
			return true;
		}
	}
	return false;
}

// The files (filtered by extension, or the subfolders when p_extension is "/") of one
// filesystem.json folder entry, as URLs.
static void list_folder(const String &p_url, const Dictionary &p_folder, const String &p_extension, bool p_recursive, Array &r_list) {
	Array files = entries(p_folder, "files");
	if (p_extension != "/") {
		for (int i = 0; i < files.size(); i++) {
			String path = files[i].as_dictionary().get("path").as_string();
			if (p_extension.empty() || str_ends_with(path, p_extension)) {
				r_list.push_back(p_url + path);
			}
		}
	}
	Array folders = entries(p_folder, "folders");
	for (int i = 0; i < folders.size(); i++) {
		Dictionary f = folders[i].as_dictionary();
		if (p_extension == "/") {
			r_list.push_back(p_url + f.get("path").as_string() + "/");
		}
		if (p_recursive) {
			list_folder(p_url, f, p_extension, p_recursive, r_list);
		}
	}
}

Array VirtualIo::get_file_list(const String &p_path, const String &p_extension, bool p_recursive) {
	Array list;
	String path = get_virtual_file_path(p_path);
	if (path.empty() || p_path == path_url) {
		list_folder(path_url, vfs, p_extension, p_recursive, list);
	} else {
		if (!str_ends_with(path, "/")) {
			path += "/";
		}
		Dictionary entry;
		bool is_folder = false;
		if (_find(path, NULL, entry, is_folder) && is_folder) {
			list_folder(path_url, entry, p_extension, p_recursive, list);
		}
	}
	list.sort();
	return list;
}

bool VirtualIo::directory_exists(const String &p_path) {
	String path = get_virtual_file_path(p_path);
	Dictionary entry;
	bool is_folder = false;
	return _find(path, NULL, entry, is_folder) && is_folder;
}

// IoInterfaceZip

void IoInterfaceZip::_bind_methods() {
	ClassDB::bind_method(D_METHOD("LoadFromPath", "path", "pathUrl"), &IoInterfaceZip::load_from_path);
	ClassDB::bind_method(D_METHOD("Open", "path", "pathUrl"), &IoInterfaceZip::load_from_path);
	ClassDB::bind_method(D_METHOD("LoadFromBytes", "bytes", "pathUrl"), &IoInterfaceZip::load_from_bytes);
	ClassDB::bind_method(D_METHOD("SanitizePath", "path"), &IoInterfaceZip::sanitize_path);
	ClassDB::bind_method(D_METHOD("GetFileUrl", "path"), &IoInterfaceZip::sanitize_path);
}

Error IoInterfaceZip::load_from_path(const String &p_path, const String &p_path_url) {
	path_url = p_path_url;
	const char *exts[] = { ".fzx", ".fzl", ".snb", ".slib", ".zip", NULL };
	bool known = false;
	for (int i = 0; exts[i]; i++) {
		known = known || str_ends_with(p_path, exts[i]);
	}
	ERR_FAIL_COND_V_MSG(!known, ERR_FILE_UNRECOGNIZED, "Invalid Zip File: " + p_path);
	// The whole file is read into memory, so it can be rebuilt while an app runs.
	Error err = zip.open(p_path);
	ERR_FAIL_COND_V_MSG(err != OK, err, "Cannot open " + p_path);
	load_file_system_json();
	return OK;
}

Error IoInterfaceZip::load_from_bytes(const String &p_bytes, const String &p_path_url) {
	path_url = p_path_url;
	Error err = zip.open_buffer(p_bytes);
	ERR_FAIL_COND_V_MSG(err != OK, err, "Invalid Zip File.");
	load_file_system_json();
	return OK;
}

String IoInterfaceZip::sanitize_path(const String &p_path) const {
	return str_replace(str_replace(p_path, "\\/", "\\"), "\\", "/");
}

bool IoInterfaceZip::_find_entry(const String &p_path, String &r_name) const {
	String path = get_virtual_file_path(p_path);
	if (zip.has(path)) {
		r_name = path;
		return true;
	}
	if (zip.has("/" + path)) {
		r_name = "/" + path;
		return true;
	}
	return false;
}

bool IoInterfaceZip::load_bytes(const String &p_path, String &r_bytes) {
	String name;
	return _find_entry(p_path, name) && zip.read(name, r_bytes) == OK;
}

bool IoInterfaceZip::file_exists(const String &p_path) {
	String name;
	return _find_entry(p_path, name);
}
