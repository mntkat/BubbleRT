// app.h - running .fzx packages and loose .fz/.lua files.
#ifndef FZ_APP_H
#define FZ_APP_H

#include "../core/typedefs.h"

#include <vector>

// Runs an app package with its libraries (.fzl); p_args become the script's `arg` table.
// Returns the process exit code.
int app_run_package(const String &p_path, const std::vector<String> &p_libraries, const std::vector<String> &p_args);

// Runs a .fz (compiled with fizzle.lua) or .lua file from disk.
int app_run_file(const String &p_path, const std::vector<String> &p_args);

// Prints a package's header and files.
int app_print_info(const String &p_path);

#endif
