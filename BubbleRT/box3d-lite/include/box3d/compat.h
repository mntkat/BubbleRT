// SPDX-License-Identifier: MIT

#pragma once

// What lets the same code be C17 and C++03. Visual C++ 2008's C is C89, so there Box3D is compiled
// as C++ (/TP), with the vc2008 folder on the include path for <stdint.h> and such.

#if defined( _MSC_VER ) && _MSC_VER < 1900 && !defined( __clang__ )
#define B3_OLD_MSVC
#ifndef __cplusplus
#error "Compile Box3D as C++ (/TP) with this compiler"
#endif
#endif

#include <stddef.h>

// A type's zero value as an expression, and an initializer that zeroes a variable.
#ifdef __cplusplus
#define B3_ZERO( T ) T()
#define B3_ZERO_INIT {}
#else
#define B3_ZERO( T ) ( ( T ){ 0 } )
#define B3_ZERO_INIT { 0 }
#endif

// Only for declarations, at file scope or in a function.
#if defined( __cplusplus ) && ( defined( B3_OLD_MSVC ) || __cplusplus < 201103L ) && !( defined( _MSC_VER ) && _MSC_VER >= 1900 )
#define B3_JOIN_( a, b ) a##b
#define B3_JOIN( a, b ) B3_JOIN_( a, b )
#define B3_STATIC_ASSERT( condition, message ) typedef char B3_JOIN( b3StaticAssert, __LINE__ )[( condition ) ? 1 : -1]
#elif defined( __cplusplus )
#define B3_STATIC_ASSERT( condition, message ) static_assert( condition, message )
#else
#define B3_STATIC_ASSERT( condition, message ) _Static_assert( condition, message )
#endif

// N has to be a plain number for old compilers.
#if defined( _MSC_VER ) && !defined( __clang__ )
#define B3_ALIGN_AS( N ) __declspec( align( N ) )
#elif defined( __cplusplus )
#define B3_ALIGN_AS( N ) __attribute__( ( aligned( N ) ) )
#else
#define B3_ALIGN_AS( N ) _Alignas( N )
#endif

// Memory from b3Alloc as the type of the pointer that gets it. C converts it by itself.
#ifdef __cplusplus
template <typename T>
inline T* b3SameType( T*, void* memory )
{
	return (T*)memory;
}
#define B3_SAME_TYPE( pointer, memory ) b3SameType( pointer, memory )
#else
#define B3_SAME_TYPE( pointer, memory ) ( memory )
#endif

#ifdef B3_OLD_MSVC

#include <float.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>

#define __func__ __FUNCTION__

#ifndef INFINITY
#define INFINITY ( (float)HUGE_VAL )
#endif
#ifndef NAN
#define NAN ( (float)( HUGE_VAL - HUGE_VAL ) )
#endif
#define isnan( x ) ( _isnan( (double)( x ) ) != 0 )
#define isfinite( x ) ( _finite( (double)( x ) ) != 0 )
#define isinf( x ) ( !_finite( (double)( x ) ) && !_isnan( (double)( x ) ) )

// x - n * y for the integer n nearest to x / y, and the even one of two. Exact, as the standard has it.
inline float remainderf( float x, float y )
{
	double r = fmod( (double)x, (double)y );
	double ay = fabs( (double)y );
	double ar = fabs( r );
	if ( ar > 0.5 * ay || ( ar == 0.5 * ay && fmod( fabs( (double)x ), 2.0 * ay ) > ay ) )
	{
		r += r > 0.0 ? -ay : ay;
	}
	return (float)r;
}

inline float nextafterf( float x, float y )
{
	union
	{
		float f;
		int i;
	} u;
	if ( _isnan( x ) || _isnan( y ) )
	{
		return x + y;
	}
	if ( x == y )
	{
		return y;
	}
	u.f = x;
	if ( x == 0.0f )
	{
		u.i = 1;
		return y > 0.0f ? u.f : -u.f;
	}
	u.i += ( x < y ) == ( x > 0.0f ) ? 1 : -1;
	return u.f;
}

inline float roundf( float x )
{
	return (float)( x < 0.0f ? ceil( x - 0.5 ) : floor( x + 0.5 ) );
}

inline float fminf( float a, float b )
{
	return a < b || _isnan( b ) ? a : b;
}

inline float fmaxf( float a, float b )
{
	return a > b || _isnan( b ) ? a : b;
}

inline float log2f( float x )
{
	return (float)( log( (double)x ) * 1.4426950408889634 );
}

inline double log2( double x )
{
	return log( x ) * 1.4426950408889634;
}

// Always ends the text with a zero, and returns the length that it would have without the limit.
inline int b3OldVsnprintf( char* buffer, size_t size, const char* format, va_list args )
{
	int length = _vscprintf( format, args );
	if ( size > 0 )
	{
		_vsnprintf( buffer, size, format, args );
		buffer[size - 1] = 0;
	}
	return length;
}

inline int b3OldSnprintf( char* buffer, size_t size, const char* format, ... )
{
	va_list args;
	va_start( args, format );
	int length = b3OldVsnprintf( buffer, size, format, args );
	va_end( args );
	return length;
}

#define snprintf b3OldSnprintf
#define vsnprintf b3OldVsnprintf

#endif
