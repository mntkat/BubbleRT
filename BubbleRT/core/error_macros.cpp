#include "error_macros.h"
#include "error_list.h"
#include "string_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <vector>

#ifdef _WIN32
extern "C" __declspec(dllimport) void __stdcall OutputDebugStringA(const char *lpOutputString);
#endif

namespace {

struct HandlerEntry {
	ErrorHandlerFunc func;
	void *userdata;
};

std::vector<HandlerEntry> &handlers() {
	static std::vector<HandlerEntry> list;
	return list;
}

bool in_handler = false;

} // namespace

void add_error_handler(ErrorHandlerFunc p_func, void *p_userdata) {
	HandlerEntry e;
	e.func = p_func;
	e.userdata = p_userdata;
	handlers().push_back(e);
}

void remove_error_handler(ErrorHandlerFunc p_func, void *p_userdata) {
	std::vector<HandlerEntry> &list = handlers();
	for (size_t i = 0; i < list.size(); i++) {
		if (list[i].func == p_func && list[i].userdata == p_userdata) {
			list.erase(list.begin() + i);
			return;
		}
	}
}

void _err_print_error(const char *p_function, const char *p_file, int p_line, const String &p_message,
		ErrorHandlerType p_type) {
	bool handled = false;
	if (!in_handler) {
		// A handler that reports an error itself must not recurse.
		in_handler = true;
		std::vector<HandlerEntry> list = handlers();
		for (size_t i = 0; i < list.size(); i++) {
			if (list[i].func(list[i].userdata, p_function, p_file, p_line, p_message, p_type)) {
				handled = true;
			}
		}
		in_handler = false;
	}
	if (handled) {
		return;
	}
	String text = String(p_type == ERR_HANDLER_WARNING ? "WARNING: " : "ERROR: ") + p_message + "\n   at: " +
			p_function + " (" + p_file + ":" + itos(p_line) + ")\n";
	fputs(text.c_str(), stderr);
#ifdef _WIN32
	OutputDebugStringA(text.c_str());
#endif
}

void _err_print_index_error(const char *p_function, const char *p_file, int p_line, int64_t p_index,
		int64_t p_size, const char *p_index_str, const char *p_size_str) {
	_err_print_error(p_function, p_file, p_line,
			String("Index ") + p_index_str + " = " + itos(p_index) + " is out of bounds (" + p_size_str + " = " +
					itos(p_size) + ").");
}

void _err_flush_stdout() {
	fflush(stdout);
	fflush(stderr);
}

void _err_crash() {
	abort();
}

void print_line(const String &p_text) {
	fputs(p_text.c_str(), stdout);
	fputc('\n', stdout);
}

void print_error(const String &p_text) {
	fputs(p_text.c_str(), stderr);
	fputc('\n', stderr);
}

static const char *error_name_table[] = {
	"OK", "Failed", "Unavailable", "Unconfigured", "Unauthorized", "Parameter out of range", "Out of memory",
	"File not found", "File: Bad drive", "File: Bad path", "File: Permission denied", "File already in use",
	"Can't open file", "Can't write file", "Can't read file", "File unrecognized", "File corrupt",
	"Missing dependencies", "End of file", "Can't open", "Can't create", "Query failed", "Already in use",
	"Locked", "Timeout", "Can't connect", "Can't resolve", "Connection error", "Can't acquire resource",
	"Can't fork", "Invalid data", "Invalid parameter", "Already exists", "Does not exist",
	"Can't read database", "Can't write database", "Compilation failed", "Method not found", "Link failed",
	"Script failed", "Cyclic link", "Invalid declaration", "Duplicate symbol", "Parse error", "Busy", "Skip",
	"Help", "Bug", "Printer on fire"
};

const char *error_names(Error p_error) {
	if (p_error < 0 || p_error >= ERR_MAX) {
		return "Unknown error";
	}
	return error_name_table[p_error];
}
