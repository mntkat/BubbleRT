#include "package.h"

#include "../core/error_macros.h"
#include "../core/json.h"
#include "../core/string_utils.h"

Dictionary PackageHeader::to_dict() const {
	Dictionary d;
	d["name"] = name;
	d["version"] = version;
	d["rootUrl"] = root_url;
	d["luabin"] = luabin;
	d["runtime"] = runtime;
	d["type"] = type;
	if (!plugin_entrypoint.empty()) {
		d["pluginEntrypoint"] = plugin_entrypoint;
	}
	return d;
}

static String dict_string(const Dictionary &d, const char *p_key) {
	Variant v = d.get(p_key);
	return v.get_type() == Variant::NIL ? String() : v.as_string();
}

PackageHeader PackageHeader::from_dict(const Dictionary &p_dict) {
	PackageHeader h;
	h.name = dict_string(p_dict, "name");
	h.version = dict_string(p_dict, "version");
	h.root_url = dict_string(p_dict, "rootUrl");
	h.luabin = dict_string(p_dict, "luabin");
	h.runtime = dict_string(p_dict, "runtime");
	h.type = dict_string(p_dict, "type");
	h.plugin_entrypoint = dict_string(p_dict, "pluginEntrypoint");
	return h;
}

// Package

Error Package::open(const String &p_path) {
	path = p_path;
	Error err = zip.open(p_path);
	if (err != OK) {
		ERR_PRINT("Cannot open package " + p_path + ": " + error_names(err));
		return err;
	}
	String text;
	err = zip.read("header.json", text);
	ERR_FAIL_COND_V_MSG(err != OK, ERR_FILE_CORRUPT, p_path + " has no header.json.");
	Variant h;
	String msg;
	err = JSON::parse(text, h, &msg);
	ERR_FAIL_COND_V_MSG(err != OK || h.get_type() != Variant::DICTIONARY, ERR_FILE_CORRUPT, p_path + ": bad header.json: " + msg);
	header = PackageHeader::from_dict(h.as_dictionary());

	if (zip.read("filesystem.json", text) == OK) {
		Variant fsv;
		if (JSON::parse(text, fsv) == OK && fsv.get_type() == Variant::DICTIONARY) {
			filesystem = fsv.as_dictionary();
		}
	}
	return OK;
}

String Package::normalize(const String &p_path) const {
	String p = str_replace(p_path, "\\", "/");
	if (!header.root_url.empty() && str_begins_with(p, header.root_url)) {
		p = p.substr(header.root_url.size());
	}
	p = path_simplify(p);
	while (!p.empty() && p[0] == '/') {
		p = p.substr(1);
	}
	return p;
}

bool Package::has_file(const String &p_path) const {
	return zip.has(normalize(p_path));
}

bool Package::read_file(const String &p_path, String &r_data) const {
	String p = normalize(p_path);
	if (!zip.has(p)) {
		return false;
	}
	return zip.read(p, r_data) == OK;
}
