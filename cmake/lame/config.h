/* Tune's config.h for LAME's libmp3lame (encoder only), in place of the one configure
   writes. Windows x64 (MSVC) and macOS x86_64 (clang): both have SSE intrinsics. */
#pragma once

#define STDC_HEADERS 1
#define HAVE_ERRNO_H 1
#define HAVE_FCNTL_H 1
#define HAVE_LIMITS_H 1
#define HAVE_STDINT_H 1
#define HAVE_STRCHR 1
#define HAVE_MEMCPY 1
#define PROTOTYPES 1
#define USE_FAST_LOG 1
#define PACKAGE "lame"
#define LAME_LIBRARY_BUILD 1

#if defined(__SSE__) || defined(_M_X64)
 #define HAVE_XMMINTRIN_H 1
 #define MIN_ARCH_SSE 1
#endif

#include <stdint.h>

typedef float ieee754_float32_t;
typedef double ieee754_float64_t;
