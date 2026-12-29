/*
 * ====================================================
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunPro, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */

/*
 * Reduced replacement of src/math_private.h of OpenLibm 0.8.7, written for GZH Neo: only what the files
 * in this folder use. The words of a floating point value are read and written with std::bit_cast
 * instead of through unions, there is no long double and no assembly.
 */

#ifndef LOGICMATH_MATH_PRIVATE_H
#define LOGICMATH_MATH_PRIVATE_H

#include <bit>
#include <cstdint>

typedef std::uint32_t u_int32_t;
using std::int32_t;
using std::uint32_t;
using std::uint64_t;

#define EXTRACT_WORDS(ix0, ix1, d) \
	do { \
		const std::uint64_t ew_u = std::bit_cast<std::uint64_t>(static_cast<double>(d)); \
		(ix0) = static_cast<std::uint32_t>(ew_u >> 32); \
		(ix1) = static_cast<std::uint32_t>(ew_u); \
	} while (0)

#define GET_HIGH_WORD(i, d) \
	do { \
		(i) = static_cast<std::uint32_t>(std::bit_cast<std::uint64_t>(static_cast<double>(d)) >> 32); \
	} while (0)

#define GET_LOW_WORD(i, d) \
	do { \
		(i) = static_cast<std::uint32_t>(std::bit_cast<std::uint64_t>(static_cast<double>(d))); \
	} while (0)

#define INSERT_WORDS(d, ix0, ix1) \
	do { \
		(d) = std::bit_cast<double>((static_cast<std::uint64_t>(static_cast<std::uint32_t>(ix0)) << 32) \
			| static_cast<std::uint32_t>(ix1)); \
	} while (0)

#define SET_HIGH_WORD(d, v) \
	do { \
		const std::uint64_t sh_u = std::bit_cast<std::uint64_t>(static_cast<double>(d)); \
		(d) = std::bit_cast<double>((static_cast<std::uint64_t>(static_cast<std::uint32_t>(v)) << 32) \
			| static_cast<std::uint32_t>(sh_u)); \
	} while (0)

#define SET_LOW_WORD(d, v) \
	do { \
		const std::uint64_t sl_u = std::bit_cast<std::uint64_t>(static_cast<double>(d)); \
		(d) = std::bit_cast<double>((sl_u & 0xffffffff00000000ull) | static_cast<std::uint32_t>(v)); \
	} while (0)

#define GET_FLOAT_WORD(i, d) \
	do { \
		(i) = std::bit_cast<std::uint32_t>(static_cast<float>(d)); \
	} while (0)

#define SET_FLOAT_WORD(d, i) \
	do { \
		(d) = std::bit_cast<float>(static_cast<std::uint32_t>(i)); \
	} while (0)

// FLT_EVAL_METHOD is 0 on every target (SSE2), an assignment rounds to the type.
#define STRICT_ASSIGN(type, lval, rval) ((lval) = (rval))

// The long double format of the compiler must not select code: MSVC has 53 bit, x86-64 GCC 64 bit.
#undef LDBL_MANT_DIG
#undef LDBL_MAX_EXP
#define LDBL_MANT_DIG 53
#define LDBL_MAX_EXP 1024

// Exports of the OpenLibm DLL: none here.
#define OLM_DLLEXPORT

// Not in <math.h> of a strict C++ compilation.
#ifndef M_PI_2
#define M_PI_2 1.57079632679489661923
#endif

// Payload of a NaN result of two NaN arguments; the original adds in long double. Never compared.
#define nan_mix(x, y) ((x) + (y))

#define __ieee754_sqrt sqrt
#define __ieee754_sqrtf sqrtf
#define __ieee754_acos acos
#define __ieee754_acosf acosf
#define __ieee754_asin asin
#define __ieee754_asinf asinf
#define __ieee754_atan2 atan2
#define __ieee754_atan2f atan2f
#define __ieee754_atanh atanh
#define __ieee754_atanhf atanhf
#define __ieee754_exp exp
#define __ieee754_expf expf
#define __ieee754_log log
#define __ieee754_logf logf
#define __ieee754_log10 log10
#define __ieee754_log10f log10f
#define __ieee754_pow pow
#define __ieee754_powf powf

#endif // LOGICMATH_MATH_PRIVATE_H
