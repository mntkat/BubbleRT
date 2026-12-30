// native_extension.h - native extensions: DLLs that add classes to the engine, in the manner
// of Godot's GDExtension. The C interface they are written against is bubblert_extension.h.
//
// An extension is described by a .fzext file (INI, like Godot's .gdextension):
//
//     [configuration]
//     entry_symbol = "sample_extension_init"
//     compatibility_minimum = "1.0"
//
//     [libraries]
//     windows.x86_32 = "bin/sample.dll"      ; paths are relative to the .fzext file
//     windows.debug = "bin/sample_d.dll"     ; the entry whose tags match best wins
//
//     [dependencies]
//     windows.x86_32 = ["bin/helper.dll"]    ; other DLLs to put next to it (packages only)
//
// Extensions are loaded from the "extensions" folder next to the executable (or
// $BUBBLERT_EXTENSIONS), from `--ext <file.fzext>` on the command line, and from inside app
// and library packages, whose DLLs are first copied to a temporary folder.
//
// WebAssembly has no DLLs: there the extensions are linked into the program (see
// extensions/web/static_extensions.cpp), and `web = "static/<name>"` says which one it is.
#ifndef FZ_NATIVE_EXTENSION_H
#define FZ_NATIVE_EXTENSION_H

#include "../core/ref_counted.h"
#include "../io/io_interface.h"
#include "bubblert_extension.h"

#include <vector>

#if defined(__EMSCRIPTEN__) || defined(__3DS__)
// There are no DLLs to load: extensions are linked in (see extensions/web/static_extensions.cpp).
#define FZ_STATIC_EXTENSIONS
#endif

// A parsed .fzext file, with the library chosen for this build.
struct NativeExtensionConfig {
	String entry_symbol;
	String compatibility_minimum;
	String library; // As written; empty when no entry matches this platform.
	std::vector<String> dependencies;

	// Parses .fzext text. On failure returns an error and sets r_message.
	Error parse(const String &p_text, String &r_message);
	// The tags a [libraries] key may use here: windows, x86_32, debug or release.
	static void get_features(std::vector<String> &r_tags);
};

class NativeExtension : public RefCounted {
	FZCLASS(NativeExtension, RefCounted)

public:
	class ClassData;

private:
	String config_path; // The .fzext, as a path or URL.
	String library_path; // The DLL loaded, on disk.
	String temp_dir; // Where a package's DLLs were copied, removed when closed.
	void *module;
	FZInitialization initialization;
	int level; // The highest level initialized, -1 for none.
	std::vector<ClassData *> classes; // In registration order.

	friend struct NativeExtensionInterface;
	ClassData *_find_class(const StringName &p_class) const;
	void _remove_class(ClassData *p_class);

protected:
	static void _bind_methods();

public:
	NativeExtension();
	~NativeExtension();

	// Loads the DLL and calls its entry symbol. Initialization levels are run separately.
	Error open_library(const String &p_library_path, const String &p_entry_symbol);
	void initialize_level(int p_level);
	void deinitialize_level(int p_level);
	// Runs the deinitialization levels, unregisters the extension's classes (objects of them
	// still alive lose their extension data, with a warning), and unloads the DLL.
	void close();

	bool is_loaded() const { return module != NULL; }
	String get_config_path() const { return config_path; }
	String get_library_path() const { return library_path; }
	Array get_class_list() const; // Names of the classes it registered.
	int get_initialization_level() const { return level; }

	void _set_config_path(const String &p_path) { config_path = p_path; }
	void _set_temp_dir(const String &p_dir) { temp_dir = p_dir; }
};

// Every loaded extension, and the initialization level the engine has reached.
class NativeExtensionManager : public Object {
	FZCLASS(NativeExtensionManager, Object)

protected:
	static void _bind_methods();

public:
	NativeExtensionManager() {}

	// Loads a .fzext from disk. The extension runs every level the engine has reached.
	static Ref<NativeExtension> load_extension(const String &p_fzext_path);
	// Loads a .fzext from an IoInterface (a package): its DLLs are copied to a temporary folder.
	static Ref<NativeExtension> load_extension_from_io(const Ref<IoInterface> &p_io, const String &p_url);
	static void unload_extension(const Ref<NativeExtension> &p_extension);

	// The installed extensions: every .fzext in the "extensions" folder next to the executable
	// (or $BUBBLERT_EXTENSIONS), and in its subfolders.
	static String get_installed_dir();
	static void load_installed();

	// Called by the engine as it starts and stops: runs the level on every extension.
	static void initialize_extensions(int p_level);
	static void deinitialize_extensions(int p_level);
	static int get_current_level();
#ifdef FZ_STATIC_EXTENSIONS
	// Makes an extension that is linked in known, by the name that .fzext files have for it.
	static void add_static_extension(const char *p_name, FZInitializationFunction p_entry);
#endif
	// Deinitializes and unloads every extension. Call before the core types are unregistered.
	static void unload_all();

	static Array get_loaded_extensions(); // The .fzext paths.
	static Ref<NativeExtension> get_extension(const String &p_config_path);
	static bool is_extension_loaded(const String &p_config_path);
};

void register_extension_types();

#endif
