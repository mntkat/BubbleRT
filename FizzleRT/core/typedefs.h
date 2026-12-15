// typedefs.h - basic types and macros for the FizzleRT core.
//
// The core is written in C++03 so it builds with Visual C++ 2008 and runs on old Windows.
// No C++11 features: no auto, nullptr, override, move semantics or <stdint.h> on VS2008.
#ifndef FZ_TYPEDEFS_H
#define FZ_TYPEDEFS_H

// Keep <windows.h> from defining min and max macros, which break Vector2::min and friends.
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <stddef.h>
#include <string>

#if defined(_MSC_VER) && _MSC_VER < 1600
// Visual C++ 2008 and older have no <stdint.h>.
typedef signed __int8 int8_t;
typedef unsigned __int8 uint8_t;
typedef signed __int16 int16_t;
typedef unsigned __int16 uint16_t;
typedef signed __int32 int32_t;
typedef unsigned __int32 uint32_t;
typedef signed __int64 int64_t;
typedef unsigned __int64 uint64_t;
#else
#include <stdint.h>
#endif

#ifdef _MSC_VER
#define FZ_INLINE __forceinline
#define FZ_PRId64 "I64d"
#define FZ_PRIu64 "I64u"
#else
#define FZ_INLINE inline
#define FZ_PRId64 "lld"
#define FZ_PRIu64 "llu"
#endif

#ifndef NULL
#define NULL 0
#endif

#define FZ_INT32_MAX 2147483647
#define FZ_INT32_MIN (-FZ_INT32_MAX - 1)

// Strings are UTF-8 byte strings, the same as Lua's.
typedef std::string String;

// Floating point type of vectors, rects and colors (float, as in Godot).
typedef float real_t;

// Compile-time assertion that works in C++03.
#define FZ_STATIC_ASSERT(m_cond, m_name) typedef char fz_static_assert_##m_name[(m_cond) ? 1 : -1]

#define FZ_DISALLOW_COPY(m_class) \
private:                          \
	m_class(const m_class &);     \
	m_class &operator=(const m_class &);

template <class T>
FZ_INLINE T fz_min(T a, T b) { return a < b ? a : b; }
template <class T>
FZ_INLINE T fz_max(T a, T b) { return a > b ? a : b; }
template <class T>
FZ_INLINE T fz_clamp(T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }

#endif
