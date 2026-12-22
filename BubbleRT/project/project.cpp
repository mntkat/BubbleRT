#include "project.h"

#include "../core/error_macros.h"
#include "../core/json.h"
#include "../core/string_utils.h"
#include "app.h"
#include "fizzle_host.h"
#include "fs.h"
#include "msgpack.h"

#include <map>

static String get_str(const Dictionary &d, const char *p_key, const String &p_default = String()) {
	Variant v = d.get(p_key);
	if (v.get_type() == Variant::NIL) {
		return p_default;
	}
	String s = v.as_string();
	return s.empty() ? p_default : s;
}

static void get_str_list(const Dictionary &d, const char *p_key, std::vector<String> &r_list) {
	r_list.clear();
	Variant v = d.get(p_key);
	if (v.get_type() != Variant::ARRAY) {
		return;
	}
	Array a = v.as_array();
	for (int i = 0; i < a.size(); i++) {
		r_list.push_back(a[i].as_string());
	}
}

Error ProjectFile::load(const String &p_path, ProjectFile &r_project, String &r_error) {
	String text;
	if (!fs_read_file(p_path, text)) {
		r_error = "Cannot read " + p_path;
		return ERR_FILE_NOT_FOUND;
	}
	Variant v;
	int line = 0;
	if (JSON::parse(text, v, &r_error, &line) != OK || v.get_type() != Variant::DICTIONARY) {
		r_error = p_path + ":" + itos(line) + ": " + (r_error.empty() ? String("not a JSON object") : r_error);
		return ERR_PARSE_ERROR;
	}
	Dictionary d = v.as_dictionary();
	ProjectFile &p = r_project;
	p.name = get_str(d, "name");
	p.version = get_str(d, "version", "1.0.0");
	p.root_url = get_str(d, "rootUrl");
	p.type = get_str(d, "type", "executable");
	p.language = get_str(d, "language", "fizzle");
	p.scriptdir = get_str(d, "scriptdir");
	p.assetsdir = get_str(d, "assetsdir", "assets");
	p.luabin = get_str(d, "luabin");
	p.plugin_entrypoint = get_str(d, "pluginEntrypoint");
	get_str_list(d, "libraries", p.libraries);
	get_str_list(d, "compilerFlags", p.compiler_flags);

	if (p.name.empty()) {
		r_error = p_path + ": the project has no name.";
		return ERR_INVALID_DATA;
	}
	if (!p.is_app() && !p.is_library()) {
		r_error = p_path + ": unknown project type '" + p.type + "' (executable, minigame, library or plugin).";
		return ERR_INVALID_DATA;
	}
	if (p.language != "fizzle" && p.language != "lua") {
		r_error = p_path + ": unsupported language '" + p.language + "'. BubbleRT builds fizzle and lua projects.";
		return ERR_INVALID_DATA;
	}
	return OK;
}

bool project_is_resource_format(const String &p_path) {
	static const char *formats[] = { ".vscn", ".vpfb", ".vres", ".vchr", ".vclt", ".vhw", ".vdrs", ".smdl", ".ftd", NULL };
	for (int i = 0; formats[i]; i++) {
		if (str_ends_with(p_path, formats[i])) {
			return true;
		}
	}
	return false;
}

// filesystem.json: {folders: [{name, path, folders, files}], files: [{name, path}]}.
class VFileSystemBuilder {
	struct Folder {
		String name, path;
		std::vector<int> folders;
		Array files;
	};
	std::vector<Folder> all;
	std::vector<int> roots;
	std::map<String, int> by_path;
	Array root_files;

	static Dictionary file_dict(const String &p_name, const String &p_path) {
		Dictionary f;
		f["name"] = p_name;
		f["path"] = p_path;
		return f;
	}

	int ensure(const String &p_folder) {
		std::vector<String> segments = str_split(p_folder, "/", false);
		int parent = -1;
		String current;
		for (size_t i = 0; i < segments.size(); i++) {
			current = current.empty() ? segments[i] : current + "/" + segments[i];
			std::map<String, int>::iterator it = by_path.find(current);
			int index;
			if (it != by_path.end()) {
				index = it->second;
			} else {
				Folder f;
				f.name = segments[i];
				f.path = current;
				index = (int)all.size();
				all.push_back(f);
				by_path[current] = index;
				if (parent < 0) {
					roots.push_back(index);
				} else {
					all[parent].folders.push_back(index);
				}
			}
			parent = index;
		}
		return parent;
	}

	Dictionary folder_dict(int p_index) const {
		const Folder &f = all[p_index];
		Dictionary d;
		d["name"] = f.name;
		d["path"] = f.path;
		Array sub;
		for (size_t i = 0; i < f.folders.size(); i++) {
			sub.push_back(folder_dict(f.folders[i]));
		}
		d["folders"] = sub;
		d["files"] = f.files;
		return d;
	}

public:
	void add_file(const String &p_path) {
		size_t slash = p_path.rfind('/');
		if (slash == String::npos) {
			root_files.push_back(file_dict(p_path, p_path));
		} else {
			int folder = ensure(p_path.substr(0, slash));
			all[folder].files.push_back(file_dict(p_path.substr(slash + 1), p_path));
		}
	}

	Dictionary to_dict() const {
		Array folders;
		for (size_t i = 0; i < roots.size(); i++) {
			folders.push_back(folder_dict(roots[i]));
		}
		Dictionary d;
		d["folders"] = folders;
		d["files"] = root_files;
		return d;
	}
};

static bool has_flag(const ProjectFile &p, const char *p_flag) {
	for (size_t i = 0; i < p.compiler_flags.size(); i++) {
		if (p.compiler_flags[i] == p_flag) {
			return true;
		}
	}
	return false;
}

// The files to pack: their path in the package, mapped to their path on disk. Everything in the
// assets folder, then the scripts in scriptdir, which replace assets of the same path.
static void collect_package_files(const ProjectFile &p, const String &p_proj_dir, std::map<String, String> &r_files) {
	std::vector<String> list;
	String assets_path = p_proj_dir + "/" + p.assetsdir;
	if (fs_dir_exists(assets_path)) {
		fs_list_files(assets_path, list);
		for (size_t i = 0; i < list.size(); i++) {
			r_files[list[i]] = assets_path + "/" + list[i];
		}
	}
	if (!p.scriptdir.empty()) {
		String source_path = p_proj_dir + "/" + p.scriptdir;
		fs_list_files(source_path, list);
		for (size_t i = 0; i < list.size(); i++) {
			if (str_ends_with(str_to_lower(list[i]), p.get_script_extension())) {
				r_files[list[i]] = source_path + "/" + list[i];
			}
		}
	}
}

static String fix_output_path(const ProjectFile &p, const String &p_proj_dir, const String &p_output) {
	String want = p.is_app() ? ".fzx" : ".fzl";
	String other = p.is_app() ? ".fzl" : ".fzx";
	if (p_output.empty()) {
		return p_proj_dir + "/bin/" + p.name + want;
	}
	if (str_ends_with(p_output, want)) {
		return p_output;
	}
	if (str_ends_with(p_output, other)) {
		print_line("Warning: the output path ends with " + other + ", changing it to " + want);
		return p_output.substr(0, p_output.size() - other.size()) + want;
	}
	return p_output + want;
}


// The type check's file reader: URLs ("bubblert://BubbleRT.fz") through an IoManager with the
// libraries mounted, anything else from disk.
static bool check_reader(void *p_userdata, const String &p_path, String &r_data) {
	IoManager *io = static_cast<IoManager *>(p_userdata);
	String path = str_replace(p_path, "\\", "/");
	if (path.find("://") != String::npos) {
		return io->load_text(path, r_data);
	}
	return fs_read_file(p_path, r_data);
}

Error ProjectBuilder::build(const String &p_project_path, const String &p_output, String *r_output) {
	String proj_path = fs_absolute(p_project_path);
	String proj_dir = path_get_base_dir(proj_path);
	if (verbose) {
		print_line("Building project at: " + proj_path);
	}

	ProjectFile proj;
	String error;
	Error err = ProjectFile::load(proj_path, proj, error);
	if (err != OK) {
		print_error(error);
		return err;
	}
	if (verbose) {
		print_line("Project: " + proj.name + " " + proj.version + " (" + proj.type + ", " + proj.language + ")");
	}

	String assets_path = proj_dir + "/" + proj.assetsdir;
	String source_path = proj_dir + "/" + proj.get_source_dir();
	String output = fix_output_path(proj, proj_dir, p_output);
	if (!fs_make_dir(path_get_base_dir(output))) {
		print_error("Cannot create the output folder for " + output);
		return ERR_CANT_CREATE;
	}

	if (proj.is_app() && proj.luabin.empty()) {
		print_error("The project has no luabin (its main " + proj.get_script_extension() + " file, relative to " + proj.get_source_dir() + ").");
		return ERR_INVALID_DATA;
	}
	if (!proj.scriptdir.empty() && !fs_dir_exists(source_path)) {
		print_error("The source folder (scriptdir) does not exist: " + source_path);
		return ERR_FILE_NOT_FOUND;
	}
	if (!proj.luabin.empty() && !fs_file_exists(source_path + "/" + proj.luabin)) {
		print_error("The main file does not exist: " + source_path + "/" + proj.luabin);
		return ERR_FILE_NOT_FOUND;
	}

	// Type check fizzle, as gamepak does: the main file and what it imports, which is what the
	// runtime compiles when the app starts.
	if (proj.language == "fizzle" && !proj.luabin.empty() && !has_flag(proj, "--no-check")) {
		String compiler = fizzle_find_compiler();
		if (compiler.empty()) {
			print_line("Warning: skipping the fizzle type check: fizzle.lua was not found next to BubbleRT.exe (or in BUBBLERT_FIZZLE).");
		} else {
			if (verbose) {
				print_line("Type checking fizzle: " + proj.luabin);
			}
			// The libraries the project imports from: its "libraries" entries and the installed ones.
			Ref<IoManager> io = Ref<IoManager>(memnew(IoManager));
			std::vector<String> libs;
			for (size_t i = 0; i < proj.libraries.size(); i++) {
				String lib = library_resolve(proj.libraries[i], proj_dir);
				if (lib.empty()) {
					print_error("Library not found: " + proj.libraries[i] + " (a .fzl path relative to the project, or a name in " + library_get_dir() + ")");
					return ERR_FILE_NOT_FOUND;
				}
				libs.push_back(lib);
			}
			if (library_mount_all(io, libs) != OK) {
				return ERR_CANT_OPEN;
			}
			LuaRuntime rt;
			if (!rt.init() || !fizzle_load(rt, compiler)) {
				return ERR_CANT_OPEN;
			}
			rt.set_file_reader(check_reader, io.ptr());
			String diagnostics;
			bool ok = fizzle_check(rt, source_path + "/" + proj.luabin, proj.root_url, source_path, diagnostics);
			if (!diagnostics.empty()) {
				print_line(diagnostics);
			}
			if (!ok) {
				print_error("fizzle type check failed");
				return ERR_COMPILATION_FAILED;
			}
		}
	}

	ZipWriter zip;
	VFileSystemBuilder vfs;
	if (verbose && !fs_dir_exists(assets_path)) {
		print_line("Warning: no assets folder at " + assets_path);
	}
	std::map<String, String> files;
	collect_package_files(proj, proj_dir, files);
	for (std::map<String, String>::const_iterator it = files.begin(); it != files.end(); ++it) {
		const String &rel = it->first;
		String data;
		if (!fs_read_file(it->second, data)) {
			print_error("Cannot read " + it->second);
			return ERR_FILE_CANT_READ;
		}
		vfs.add_file(rel);
		String name = rel;
		if (project_is_resource_format(rel)) {
			Variant parsed;
			String msg;
			if (JSON::parse(data, parsed, &msg) != OK) {
				print_error(rel + ": " + msg);
				return ERR_PARSE_ERROR;
			}
			data = msgpack_encode(parsed);
			name += ".dat";
		}
		if (verbose) {
			print_line("Adding file: " + rel);
		}
		zip.add(name, data);
	}

	PackageHeader header;
	header.name = proj.name;
	header.version = proj.version;
	header.root_url = proj.root_url;
	header.luabin = proj.luabin;
	header.runtime = proj.language == "lua" ? String("sunaba-lua") : proj.language;
	header.type = proj.type;
	if (proj.language == "lua") {
		header.plugin_entrypoint = proj.plugin_entrypoint;
	}
	vfs.add_file("header.json");
	zip.add("header.json", JSON::stringify(header.to_dict()));
	zip.add("filesystem.json", JSON::stringify(vfs.to_dict()));

	err = zip.save(output);
	if (err != OK) {
		return err;
	}
	print_line("Built " + output + " (" + itos(zip.get_file_count()) + " files)");
	if (r_output) {
		*r_output = output;
	}
	return OK;
}
