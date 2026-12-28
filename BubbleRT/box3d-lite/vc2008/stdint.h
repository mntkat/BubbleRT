/* Visual C++ 2008 has no <stdint.h>. This folder is on the include path of compilers before Visual C++ 2010 only. */
#ifndef BOX3D_VC2008_STDINT_H
#define BOX3D_VC2008_STDINT_H

#include <limits.h>
#include <stddef.h>

typedef signed char int8_t;
typedef short int16_t;
typedef int int32_t;
typedef __int64 int64_t;
typedef unsigned char uint8_t;
typedef unsigned short uint16_t;
typedef unsigned int uint32_t;
typedef unsigned __int64 uint64_t;

#define INT8_MIN ( -127 - 1 )
#define INT8_MAX 127
#define UINT8_MAX 0xff
#define INT16_MIN ( -32767 - 1 )
#define INT16_MAX 32767
#define UINT16_MAX 0xffff
#define INT32_MIN ( -2147483647 - 1 )
#define INT32_MAX 2147483647
#define UINT32_MAX 0xffffffffu
#define INT64_MIN ( -9223372036854775807i64 - 1 )
#define INT64_MAX 9223372036854775807i64
#define UINT64_MAX 0xffffffffffffffffui64
#ifndef SIZE_MAX
#ifdef _WIN64
#define SIZE_MAX UINT64_MAX
#else
#define SIZE_MAX UINT32_MAX
#endif
#endif

#endif
