// error_macros.h - Godot-style error reporting macros.
//
// The macros print the error and return from the function; they never throw or abort,
// except CRASH_COND and CRASH_NOW.
#ifndef FZ_ERROR_MACROS_H
#define FZ_ERROR_MACROS_H

#include "typedefs.h"

enum ErrorHandlerType {
	ERR_HANDLER_ERROR,
	ERR_HANDLER_WARNING
};

// Called for every reported error. Return true to stop the default printing.
typedef bool (*ErrorHandlerFunc)(void *p_userdata, const char *p_function, const char *p_file, int p_line,
		const String &p_message, ErrorHandlerType p_type);

void add_error_handler(ErrorHandlerFunc p_func, void *p_userdata);
void remove_error_handler(ErrorHandlerFunc p_func, void *p_userdata);

void _err_print_error(const char *p_function, const char *p_file, int p_line, const String &p_message,
		ErrorHandlerType p_type = ERR_HANDLER_ERROR);
void _err_print_index_error(const char *p_function, const char *p_file, int p_line, int64_t p_index,
		int64_t p_size, const char *p_index_str, const char *p_size_str);
void _err_flush_stdout();
void _err_crash();

// Plain output, routed through the same handlers as print().
void print_line(const String &p_text);
void print_error(const String &p_text);

#define FZ_ERR(m_msg) _err_print_error(__FUNCTION__, __FILE__, __LINE__, m_msg)
#define FZ_WARN(m_msg) _err_print_error(__FUNCTION__, __FILE__, __LINE__, m_msg, ERR_HANDLER_WARNING)

#define ERR_PRINT(m_msg) FZ_ERR(m_msg)
#define WARN_PRINT(m_msg) FZ_WARN(m_msg)

#define ERR_FAIL() \
	do { FZ_ERR("Method failed."); return; } while (0)
#define ERR_FAIL_MSG(m_msg) \
	do { FZ_ERR(m_msg); return; } while (0)
#define ERR_FAIL_V(m_ret) \
	do { FZ_ERR("Method failed."); return m_ret; } while (0)
#define ERR_FAIL_V_MSG(m_ret, m_msg) \
	do { FZ_ERR(m_msg); return m_ret; } while (0)

#define ERR_FAIL_COND(m_cond) \
	do { if (m_cond) { FZ_ERR("Condition \"" #m_cond "\" is true."); return; } } while (0)
#define ERR_FAIL_COND_MSG(m_cond, m_msg) \
	do { if (m_cond) { FZ_ERR(String("Condition \"" #m_cond "\" is true. ") + (m_msg)); return; } } while (0)
#define ERR_FAIL_COND_V(m_cond, m_ret) \
	do { if (m_cond) { FZ_ERR("Condition \"" #m_cond "\" is true. Returning: " #m_ret); return m_ret; } } while (0)
#define ERR_FAIL_COND_V_MSG(m_cond, m_ret, m_msg) \
	do { if (m_cond) { FZ_ERR(String("Condition \"" #m_cond "\" is true. Returning: " #m_ret ". ") + (m_msg)); return m_ret; } } while (0)

#define ERR_FAIL_NULL(m_ptr) \
	do { if ((m_ptr) == NULL) { FZ_ERR("Parameter \"" #m_ptr "\" is null."); return; } } while (0)
#define ERR_FAIL_NULL_V(m_ptr, m_ret) \
	do { if ((m_ptr) == NULL) { FZ_ERR("Parameter \"" #m_ptr "\" is null."); return m_ret; } } while (0)

#define ERR_FAIL_INDEX(m_index, m_size)                                                                   \
	do {                                                                                                  \
		if ((m_index) < 0 || (m_index) >= (m_size)) {                                                     \
			_err_print_index_error(__FUNCTION__, __FILE__, __LINE__, (m_index), (m_size), #m_index, #m_size); \
			return;                                                                                       \
		}                                                                                                 \
	} while (0)
#define ERR_FAIL_INDEX_V(m_index, m_size, m_ret)                                                          \
	do {                                                                                                  \
		if ((m_index) < 0 || (m_index) >= (m_size)) {                                                     \
			_err_print_index_error(__FUNCTION__, __FILE__, __LINE__, (m_index), (m_size), #m_index, #m_size); \
			return m_ret;                                                                                 \
		}                                                                                                 \
	} while (0)

#define CRASH_COND(m_cond)                                                     \
	do {                                                                       \
		if (m_cond) {                                                          \
			FZ_ERR("FATAL: Condition \"" #m_cond "\" is true.");                \
			_err_flush_stdout();                                               \
			_err_crash();                                                      \
		}                                                                      \
	} while (0)
#define CRASH_NOW_MSG(m_msg) \
	do { FZ_ERR(String("FATAL: ") + (m_msg)); _err_flush_stdout(); _err_crash(); } while (0)

#endif
