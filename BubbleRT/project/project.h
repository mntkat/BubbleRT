// project.h - the gamepak-style build: a .fzproj (JSON, the fields of gamepak's .sproj) is
// packed into an uncompressed zip, an app (.fzx) or a library (.fzl).
#ifndef FZ_PROJECT_H
#define FZ_PROJECT_H

#include "../core/array.h"
#include "../core/dictionary.h"
#include "package.h"

struct ProjectFile {
	String name;
	String version;
	String root_url; // rootUrl, e.g. "app://".
	String type; // executable, minigame, library, plugin.
	String language; // fizzle (the default) or lua.
	String scriptdir; // The source folder, e.g. "src". Empty: the scripts are in the assets folder.
	String assetsdir; // Default "assets".
	String luabin; // The main file, relative to the source folder (Main.fz, main.lua).
	String plugin_entrypoint;
	std::vector<String> libraries;
	std::vector<String> compiler_flags; // fizzle: "--no-check" skips the type check.

	bool is_app() const { return type == "executable" || type == "minigame"; }
	bool is_library() const { return type == "library" || type == "plugin"; }
	// The folder the scripts are in: scriptdir, or assetsdir without one.
	const String &get_source_dir() const { return scriptdir.empty() ? assetsdir : scriptdir; }
	// The extension of the project's scripts, the only files packed from scriptdir.
	String get_script_extension() const { return language == "lua" ? ".lua" : ".fz"; }
	static Error load(const String &p_path, ProjectFile &r_project, String &r_error);
};

// The JSON resource formats converted to MessagePack (with ".dat" appended), as in gamepak.
bool project_is_resource_format(const String &p_path);

class ProjectBuilder {
	bool verbose;

public:
	ProjectBuilder() :
			verbose(true) {}
	void set_verbose(bool p_verbose) { verbose = p_verbose; }

	// Builds p_project_path into p_output (default: <project dir>/bin/<name>.fzx or .fzl; the
	// extension is fixed to match the project type). r_output gets the path written.
	Error build(const String &p_project_path, const String &p_output, String *r_output = NULL);
};

#endif
