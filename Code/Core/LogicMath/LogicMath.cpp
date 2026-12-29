/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// LogicMath.cpp -- builds the OpenLibm sources in openlibm/ as C++ under names of their own.
//
// Every function of the originals is renamed with a macro, so that it can neither replace nor be replaced
// by the function of the C runtime (or the compiler's built-in of the same name), and every file gets a
// namespace of its own for its constants. The files are included in the order of their dependencies.

#include "LogicMath.h"

// Only functions that are exact by IEEE 754 come from the runtime: sqrt, sqrtf, fabs, fabsf, floor.
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <bit>
#include <cstdint>

#include "openlibm/math_private.h"

#if defined(_MSC_VER)
// Code of others, not written for these warnings. No fused multiply-add, as everywhere else.
#pragma warning(push, 0)
#pragma warning(disable : 4056 4146 4189 4244 4305 4456 4457 4459 4701 4703 4723 4756)
#pragma float_control(precise, on)
#pragma fp_contract(off)
#endif
#define __kernel_sindf msun_kernel_sindf
#define __kernel_cosdf msun_kernel_cosdf
#define __kernel_tandf msun_kernel_tandf
#define __kernel_rem_pio2 msun_kernel_rem_pio2
#define __ieee754_rem_pio2f msun_ieee754_rem_pio2f
#define sinf msun_sinf
#define cosf msun_cosf
#define tanf msun_tanf
#define asinf msun_asinf
#define acosf msun_acosf
#define atanf msun_atanf
#define atan2f msun_atan2f
#define scalbnf msun_scalbnf
#define copysignf msun_copysignf
#define powf msun_powf
#define expf msun_expf
#define logf msun_logf
#define log10f msun_log10f
#define log1pf msun_log1pf
#define atanhf msun_atanhf
#define __kernel_sin msun_kernel_sin
#define __kernel_cos msun_kernel_cos
#define __kernel_tan msun_kernel_tan
#define __ieee754_rem_pio2 msun_ieee754_rem_pio2
#define sin msun_sin
#define cos msun_cos
#define tan msun_tan
#define asin msun_asin
#define acos msun_acos
#define atan msun_atan
#define atan2 msun_atan2
#define scalbn msun_scalbn
#define copysign msun_copysign
#define pow msun_pow
#define exp msun_exp
#define log msun_log
#define log10 msun_log10
#define log1p msun_log1p
#define atanh msun_atanh

namespace LogicMath
{
namespace msun
{

namespace file_s_copysign
{
#include "openlibm/s_copysign.c"
}
using file_s_copysign::copysign;

namespace file_s_scalbn
{
#include "openlibm/s_scalbn.c"
}
using file_s_scalbn::scalbn;

namespace file_s_copysignf
{
#include "openlibm/s_copysignf.c"
}
using file_s_copysignf::copysignf;

namespace file_s_scalbnf
{
#include "openlibm/s_scalbnf.c"
}
using file_s_scalbnf::scalbnf;

namespace file_k_sinf
{
#include "openlibm/k_sinf.c"
}
using file_k_sinf::__kernel_sindf;

namespace file_k_cosf
{
#include "openlibm/k_cosf.c"
}
using file_k_cosf::__kernel_cosdf;

namespace file_k_tanf
{
#include "openlibm/k_tanf.c"
}
using file_k_tanf::__kernel_tandf;

namespace file_k_rem_pio2
{
#include "openlibm/k_rem_pio2.c"
}
using file_k_rem_pio2::__kernel_rem_pio2;

namespace file_e_rem_pio2f
{
#include "openlibm/e_rem_pio2f.c"
}
using file_e_rem_pio2f::__ieee754_rem_pio2f;

namespace file_s_sinf
{
#include "openlibm/s_sinf.c"
}
using file_s_sinf::sinf;

namespace file_s_cosf
{
#include "openlibm/s_cosf.c"
}
using file_s_cosf::cosf;

namespace file_s_tanf
{
#include "openlibm/s_tanf.c"
}
using file_s_tanf::tanf;

namespace file_e_asinf
{
#include "openlibm/e_asinf.c"
}
using file_e_asinf::asinf;

namespace file_e_acosf
{
#include "openlibm/e_acosf.c"
}
using file_e_acosf::acosf;

namespace file_s_atanf
{
#include "openlibm/s_atanf.c"
}
using file_s_atanf::atanf;

namespace file_e_atan2f
{
#include "openlibm/e_atan2f.c"
}
using file_e_atan2f::atan2f;

namespace file_e_powf
{
#include "openlibm/e_powf.c"
}
using file_e_powf::powf;

namespace file_e_expf
{
#include "openlibm/e_expf.c"
}
using file_e_expf::expf;

namespace file_e_logf
{
#include "openlibm/e_logf.c"
}
using file_e_logf::logf;

namespace file_e_log10f
{
#include "openlibm/e_log10f.c"
}
#undef float_t
using file_e_log10f::log10f;

namespace file_s_log1pf
{
#include "openlibm/s_log1pf.c"
}
using file_s_log1pf::log1pf;

namespace file_e_atanhf
{
#include "openlibm/e_atanhf.c"
}
using file_e_atanhf::atanhf;

namespace file_k_sin
{
#include "openlibm/k_sin.c"
}
using file_k_sin::__kernel_sin;

namespace file_k_cos
{
#include "openlibm/k_cos.c"
}
using file_k_cos::__kernel_cos;

namespace file_k_tan
{
#include "openlibm/k_tan.c"
}
#undef one
#undef pio4
#undef pio4lo
#undef T
using file_k_tan::__kernel_tan;

namespace file_e_rem_pio2
{
#include "openlibm/e_rem_pio2.c"
}
using file_e_rem_pio2::__ieee754_rem_pio2;

namespace file_s_sin
{
#include "openlibm/s_sin.c"
}
using file_s_sin::sin;

namespace file_s_cos
{
#include "openlibm/s_cos.c"
}
using file_s_cos::cos;

namespace file_s_tan
{
#include "openlibm/s_tan.c"
}
using file_s_tan::tan;

namespace file_e_asin
{
#include "openlibm/e_asin.c"
}
using file_e_asin::asin;

namespace file_e_acos
{
#include "openlibm/e_acos.c"
}
using file_e_acos::acos;

namespace file_s_atan
{
#include "openlibm/s_atan.c"
}
using file_s_atan::atan;

namespace file_e_atan2
{
#include "openlibm/e_atan2.c"
}
using file_e_atan2::atan2;

namespace file_e_pow
{
#include "openlibm/e_pow.c"
}
using file_e_pow::pow;

namespace file_e_exp
{
#include "openlibm/e_exp.c"
}
using file_e_exp::exp;

namespace file_e_log
{
#include "openlibm/e_log.c"
}
using file_e_log::log;

namespace file_e_log10
{
#include "openlibm/e_log10.c"
}
using file_e_log10::log10;

namespace file_s_log1p
{
#include "openlibm/s_log1p.c"
}
using file_s_log1p::log1p;

namespace file_e_atanh
{
#include "openlibm/e_atanh.c"
}
using file_e_atanh::atanh;

} // namespace msun
} // namespace LogicMath

#undef __kernel_sindf
#undef __kernel_cosdf
#undef __kernel_tandf
#undef __kernel_rem_pio2
#undef __ieee754_rem_pio2f
#undef sinf
#undef cosf
#undef tanf
#undef asinf
#undef acosf
#undef atanf
#undef atan2f
#undef scalbnf
#undef copysignf
#undef powf
#undef expf
#undef logf
#undef log10f
#undef log1pf
#undef atanhf
#undef __kernel_sin
#undef __kernel_cos
#undef __kernel_tan
#undef __ieee754_rem_pio2
#undef sin
#undef cos
#undef tan
#undef asin
#undef acos
#undef atan
#undef atan2
#undef scalbn
#undef copysign
#undef pow
#undef exp
#undef log
#undef log10
#undef log1p
#undef atanh

#if defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace LogicMath
{

float sinf(float x)
{
	return msun::msun_sinf(x);
}

float cosf(float x)
{
	return msun::msun_cosf(x);
}

float tanf(float x)
{
	return msun::msun_tanf(x);
}

float asinf(float x)
{
	return msun::msun_asinf(x);
}

float acosf(float x)
{
	return msun::msun_acosf(x);
}

float atanf(float x)
{
	return msun::msun_atanf(x);
}

float atan2f(float y, float x)
{
	return msun::msun_atan2f(y, x);
}

float powf(float x, float y)
{
	return msun::msun_powf(x, y);
}

float expf(float x)
{
	return msun::msun_expf(x);
}

float logf(float x)
{
	return msun::msun_logf(x);
}

float log10f(float x)
{
	return msun::msun_log10f(x);
}

float atanhf(float x)
{
	return msun::msun_atanhf(x);
}

double sin(double x)
{
	return msun::msun_sin(x);
}

double cos(double x)
{
	return msun::msun_cos(x);
}

double tan(double x)
{
	return msun::msun_tan(x);
}

double asin(double x)
{
	return msun::msun_asin(x);
}

double acos(double x)
{
	return msun::msun_acos(x);
}

double atan(double x)
{
	return msun::msun_atan(x);
}

double atan2(double y, double x)
{
	return msun::msun_atan2(y, x);
}

double pow(double x, double y)
{
	return msun::msun_pow(x, y);
}

double exp(double x)
{
	return msun::msun_exp(x);
}

double log(double x)
{
	return msun::msun_log(x);
}

double log10(double x)
{
	return msun::msun_log10(x);
}

double atanh(double x)
{
	return msun::msun_atanh(x);
}

} // namespace LogicMath
