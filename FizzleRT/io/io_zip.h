// io_zip.h - read-only interfaces over a filesystem.json tree: VirtualIo, and IoInterfaceZip
// for .fzx/.fzl packages (and Sunaba's .snb/.slib).
#ifndef FZ_IO_ZIP_H
#define FZ_IO_ZIP_H

#include "../core/dictionary.h"
#include "../project/zip.h"
#include "io_interface.h"

class VirtualIo : public IoInterface {
	FZCLASS(VirtualIo, IoInterface)

protected:
	// filesystem.json: {folders: [{name, path, folders, files}], files: [{name, path}]}.
	Dictionary vfs;
	static void _bind_methods() {}

	// The folder or file entry at p_path (relative, no PathUrl), searched under p_folder or
	// the root. Sets r_is_folder.
	bool _find(const String &p_path, const Dictionary *p_folder, Dictionary &r_entry, bool &r_is_folder) const;

public:
	VirtualIo() {}
	void load_file_system_json();
	const Dictionary &get_vfs() const { return vfs; }

	// p_path with PathUrl or "./" removed and '/' separators: the path inside the package.
	String get_virtual_file_path(const String &p_path) const;

	// Copies the file to the temporary folder and returns that path.
	virtual String get_file_path(const String &p_path);
	virtual Array get_file_list(const String &p_path, const String &p_extension = String(), bool p_recursive = true);
	virtual bool directory_exists(const String &p_path);
};

class IoInterfaceZip : public VirtualIo {
	FZCLASS(IoInterfaceZip, VirtualIo)
	ZipReader zip;
	bool _find_entry(const String &p_path, String &r_name) const;

protected:
	static void _bind_methods();

public:
	IoInterfaceZip() {}
	// Opens a package (.fzx, .fzl, .snb, .slib or .zip) and serves it as p_path_url.
	Error load_from_path(const String &p_path, const String &p_path_url);
	// The same from the package's bytes.
	Error load_from_bytes(const String &p_bytes, const String &p_path_url);
	String sanitize_path(const String &p_path) const;

	virtual bool load_bytes(const String &p_path, String &r_bytes);
	virtual bool file_exists(const String &p_path);
};

#endif
