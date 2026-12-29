// compat_cxx.cpp - the parts of libc++ that are not in its headers. Mac OS X 10.6 has no libc++, but it
// has GCC's libstdc++ with what the compiler itself calls: new, throw, dynamic_cast and std::exception.
// See compat.sh.
#include <new>
#include <stdexcept>
#include <stdlib.h>
#include <string.h>
#include <string>

template class std::basic_string<char>;
template std::string std::operator+(const char *, const std::string &);

// What an exception says is never freed: one of these ends the program.
_LIBCPP_BEGIN_NAMESPACE_STD
__libcpp_refstring::__libcpp_refstring(const char *p_text) :
		__imp_(strdup(p_text)) {}
__libcpp_refstring::__libcpp_refstring(const __libcpp_refstring &p_other) _NOEXCEPT : __imp_(p_other.__imp_) {}
__libcpp_refstring &__libcpp_refstring::operator=(const __libcpp_refstring &p_other) _NOEXCEPT {
	__imp_ = p_other.__imp_;
	return *this;
}
__libcpp_refstring::~__libcpp_refstring() {}
_LIBCPP_END_NAMESPACE_STD

namespace std {

logic_error::logic_error(const char *p_text) :
		__imp_(p_text) {}
logic_error::logic_error(const logic_error &p_other) _NOEXCEPT : exception(p_other), __imp_(p_other.__imp_) {}
logic_error::~logic_error() _NOEXCEPT {}
const char *logic_error::what() const _NOEXCEPT {
	return __imp_.c_str();
}
length_error::~length_error() _NOEXCEPT {}
out_of_range::~out_of_range() _NOEXCEPT {}

bad_alloc::bad_alloc() _NOEXCEPT {} // libstdc++ has the rest of it
bad_array_new_length::bad_array_new_length() _NOEXCEPT {}
bad_array_new_length::~bad_array_new_length() _NOEXCEPT {}
const char *bad_array_new_length::what() const _NOEXCEPT {
	return "bad_array_new_length";
}

} // namespace std
