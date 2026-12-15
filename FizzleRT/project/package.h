// package.h - reading .fzx (app) and .fzl (library) packages: uncompressed zips holding
// header.json, filesystem.json and the project's assets, as gamepak's .snb/.slib.
#ifndef FZ_PACKAGE_H
#define FZ_PACKAGE_H

#include "../core/dictionary.h"
#include "zip.h"

// header.json: {name, version, rootUrl, luabin, runtime, type[, pluginEntrypoint]}.
struct PackageHeader {
	String name;
	String version;
	String root_url;
	String luabin;
	String runtime; // "fizzle", "sunaba-lua" (or "lua").
	String type; // executable, minigame, library, plugin.
	String plugin_entrypoint;

	bool is_app() const { return type == "executable" || type == "minigame"; }
	Dictionary to_dict() const;
	static PackageHeader from_dict(const Dictionary &p_dict);
};

class Package {
	ZipReader zip;
	PackageHeader header;
	Dictionary filesystem;
	String path;

public:
	Error open(const String &p_path);
	const PackageHeader &get_header() const { return header; }
	const Dictionary &get_filesystem() const { return filesystem; }
	const String &get_path() const { return path; }

	// p_path may start with the package's rootUrl, "./" or "/".
	bool has_file(const String &p_path) const;
	bool read_file(const String &p_path, String &r_data) const;
	const std::vector<String> &get_files() const { return zip.get_files(); }
	String normalize(const String &p_path) const;
};

// An app and the libraries it uses, as one file system. A library's files are reached
// through its rootUrl ("mylib://Foo.fz") or under "@lib<N>/"; everything else is the app's.
class PackageSet {
	std::vector<Package *> packages; // [0] is the app.
	FZ_DISALLOW_COPY(PackageSet)

public:
	PackageSet() {}
	~PackageSet();

	Error open_app(const String &p_path);
	Error add_library(const String &p_path);
	Package *get_app() const { return packages.empty() ? NULL : packages[0]; }
	int get_library_count() const { return packages.size() > 0 ? (int)packages.size() - 1 : 0; }
	Package *get_library(int p_index) const { return packages[p_index + 1]; }

	bool read_file(const String &p_path, String &r_data) const;
	// For LuaRuntime::set_file_reader (p_userdata is the PackageSet).
	static bool reader(void *p_userdata, const String &p_path, String &r_data);
};

#endif
