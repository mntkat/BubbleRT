// io_interface.h - Sunaba's IoInterface system: file access through URL roots.
//
// Every IoInterface serves the paths under its PathUrl ("app://", "user://", ...):
//   IoInterface      the base; most operations do nothing until a subclass implements them
//   SystemIoBase     a folder on disk
//   FileSystemIo     SystemIoBase opened on a folder: Open("C:/data/", "user://")
//   VirtualIo        a read-only tree described by a filesystem.json
//   IoInterfaceZip   VirtualIo over an .fzx/.fzl (or .snb/.slib/.zip) package
//   IoManager        all the registered interfaces as one (scripts get it as __ioManager)
//
// The bound method names are Sunaba's (LoadText, GetFileList, PathUrl, ...), so libsunaba's
// sunaba.io classes and Lua code written for Sunaba call them unchanged. Bytes are binary
// strings (Lua strings) rather than ByteArrays.
#ifndef FZ_IO_INTERFACE_H
#define FZ_IO_INTERFACE_H

#include "../core/array.h"
#include "../core/callable.h"
#include "../core/ref_counted.h"

class IoInterface : public RefCounted {
	FZCLASS(IoInterface, RefCounted)

protected:
	String path_url;
	static void _bind_methods();

	// The bound forms: nil when the file is missing, as Sunaba's give null.
	Variant _load_text_bind(const String &p_path);
	Variant _load_bytes_bind(const String &p_path);
	void _save_text_bind(const String &p_path, const String &p_text) { save_text(p_path, p_text); }
	void _save_bytes_bind(const String &p_path, const String &p_bytes) { save_bytes(p_path, p_bytes); }

public:
	enum RequestType {
		REQUEST_TYPE_FILE = 0,
		REQUEST_TYPE_FILE_LIST = 1,
		REQUEST_TYPE_DIR_CREATE = 2,
		REQUEST_TYPE_DIR_EXISTS = 3,
	};

	IoInterface() :
			path_url("files://") {}

	void set_path_url(const String &p_path_url) { path_url = p_path_url; }
	String get_path_url() const { return path_url; }

	// A path on disk for p_path (for virtual interfaces, a temporary copy).
	virtual String get_file_path(const String &p_path) { return p_path; }
	virtual bool load_bytes(const String &p_path, String &r_bytes) { return false; }
	virtual bool load_text(const String &p_path, String &r_text) { return load_bytes(p_path, r_text); }
	virtual Error save_bytes(const String &p_path, const String &p_bytes) { return ERR_UNAVAILABLE; }
	virtual Error save_text(const String &p_path, const String &p_text) { return save_bytes(p_path, p_text); }
	virtual Array get_file_list_all(const String &p_extension, bool p_recursive = true) {
		return get_file_list(path_url, p_extension, p_recursive);
	}
	// File URLs under p_path. p_extension filters by ending; "/" lists folders (as URLs ending
	// in '/') instead of files.
	virtual Array get_file_list(const String &p_path, const String &p_extension = String(), bool p_recursive = true) { return Array(); }
	virtual bool file_exists(const String &p_path);
	virtual void delete_file(const String &p_path) {}
	void move_file(const String &p_source, const String &p_dest);
	// 0 created, 2 already there, 1 failed.
	virtual int create_directory(const String &p_path) { return 1; }
	virtual void delete_directory(const String &p_path) {}
	virtual bool directory_exists(const String &p_path) { return false; }
	String get_temp_filename();
	// Asks for p_path to be made available, then calls p_func(success, message). Local
	// interfaces have everything already, so they call it at once.
	virtual void request(const String &p_path, int p_request_type, const Callable &p_func);
};

// A folder on disk. Paths are given as URLs (PathUrl + relative path).
class SystemIoBase : public IoInterface {
	FZCLASS(SystemIoBase, IoInterface)

protected:
	static void _bind_methods();
	String _with_url(const String &p_path) const;
	bool _check_url(const String &p_path) const;

public:
	SystemIoBase() {}
	// The URL of a path on disk.
	virtual String get_file_url(const String &p_path) { return path_url + "/" + p_path; }

	virtual bool load_bytes(const String &p_path, String &r_bytes);
	virtual Error save_bytes(const String &p_path, const String &p_bytes);
	virtual Array get_file_list(const String &p_path, const String &p_extension = String(), bool p_recursive = true);
	virtual int create_directory(const String &p_path);
	virtual void delete_directory(const String &p_path);
	virtual void delete_file(const String &p_path);
	virtual bool directory_exists(const String &p_path);
};

class FileSystemIo : public SystemIoBase {
	FZCLASS(FileSystemIo, SystemIoBase)
	String path; // The folder, with '/' separators, ending in '/'.

protected:
	static void _bind_methods();

public:
	FileSystemIo() {}
	// Serves the folder p_path as p_path_url.
	void open(const String &p_path, const String &p_path_url);
	void set_path(const String &p_path);
	String get_path() const { return path; }

	virtual String get_file_path(const String &p_path);
	virtual String get_file_url(const String &p_path);
};

#endif
