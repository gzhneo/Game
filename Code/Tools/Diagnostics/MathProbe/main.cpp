/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// MathProbe: does this build compute the same bits as another one?
// Two builds can only play together if their game logic computes alike. It uses the functions of LogicMath
// (the lines "logic_...") and of the runtime only those that IEEE 754 defines exactly (sqrt, floor, ceil,
// fmod, scanf); the other functions of the runtime are listed for information. The probe evaluates each
// function over a fixed set of arguments and prints a checksum of the result bits. The arguments come from an integer generator and IEEE basic operations, so
// they are the same everywhere; each line also carries a checksum of the arguments to prove it.
//
//   MathProbe                              checksum of every function
//   MathProbe --blocks <function>          checksum of every block of 4096 arguments
//   MathProbe --dump <function> <first> <count>   arguments and results as bit patterns
//   MathProbe --eval <function> <x> [y]    one call; a value is a decimal number or a bit pattern 0x...

#include "LogicMath/LogicMath.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace
{

constexpr std::size_t VALUES = 1u << 20;	// arguments per function
constexpr std::size_t BLOCK = 4096;

std::uint64_t fnv(std::uint64_t hash, std::uint64_t value)
{
	for (int i = 0; i < 8; ++i)
	{
		hash ^= (value >> (8 * i)) & 0xffu;
		hash *= 0x100000001b3ull;
	}
	return hash;
}

constexpr std::uint64_t FNV_START = 0xcbf29ce484222325ull;

std::uint64_t floatBits(float value)
{
	std::uint32_t bits = 0;
	std::memcpy(&bits, &value, sizeof(bits));
	// The payload of a NaN is not compared.
	return std::isnan(value) ? 0x7fc00000u : bits;
}

std::uint64_t doubleBits(double value)
{
	std::uint64_t bits = 0;
	std::memcpy(&bits, &value, sizeof(bits));
	return std::isnan(value) ? 0x7ff8000000000000ull : bits;
}

float floatFromBits(std::uint32_t bits)
{
	float value = 0.0f;
	std::memcpy(&value, &bits, sizeof(value));
	return value;
}

class Random
{
public:
	explicit Random(std::uint64_t seed) : m_state(seed * 2685821657736338717ull + 1) {}

	std::uint32_t next()
	{
		m_state ^= m_state >> 12;
		m_state ^= m_state << 25;
		m_state ^= m_state >> 27;
		return static_cast<std::uint32_t>((m_state * 2685821657736338717ull) >> 32);
	}

	// uniform in [low, high]
	float uniform(float low, float high)
	{
		const float unit = static_cast<float>(next() >> 8) * (1.0f / 16777216.0f);
		const float scaled = unit * (high - low);
		return low + scaled;
	}

	int integer(int low, int high)
	{
		return low + static_cast<int>(next() % static_cast<std::uint32_t>(high - low + 1));
	}

	// any finite float with a magnitude from 2^-24 to 2^24
	float anyMagnitude()
	{
		const std::uint32_t r = next();
		const std::uint32_t exponent = static_cast<std::uint32_t>(integer(127 - 24, 127 + 24));
		return floatFromBits((r & 0x807fffffu) | (exponent << 23));
	}

private:
	std::uint64_t m_state;
};

constexpr float PI_F = 3.14159265359f;	// as in the game (Lib/BaseType.h)

enum class Domain
{
	Angle,		// angles as the logic uses them
	Unit,		// [-1, 1], with the neighbourhood of the ends (acos of dot products)
	Atan,		// ratios
	Atan2,		// direction vectors on the map
	Pow,		// base and exponent
	Exp,
	Positive,
	Any
};

const float EDGES[] = {
	0.0f, -0.0f, 1.0f, -1.0f, 0.5f, -0.5f, 2.0f, -2.0f, PI_F, -PI_F, PI_F / 2.0f, -PI_F / 2.0f, PI_F / 4.0f,
	2.0f * PI_F, 10.0f, 100.0f, 1000.0f, 1.0e-30f, -1.0e-30f, 1.0e30f, 0.99999994f, -0.99999994f, 1.0000001f
};
constexpr std::size_t EDGE_COUNT = sizeof(EDGES) / sizeof(EDGES[0]);

struct Arguments
{
	std::vector<float> x;
	std::vector<float> y;
};

// The same arguments for every function of a domain.
Arguments makeArguments(Domain domain)
{
	Arguments a;
	a.x.resize(VALUES);
	a.y.resize(VALUES);
	Random random(static_cast<std::uint64_t>(domain) + 17);
	for (std::size_t i = 0; i < VALUES; ++i)
	{
		float x = 0.0f;
		float y = 0.0f;
		const std::size_t kind = i % 4;
		switch (domain)
		{
			case Domain::Angle:
				if (kind == 0)
					x = random.uniform(-PI_F, PI_F);
				else if (kind == 1)
					x = random.uniform(-4.0f * PI_F, 4.0f * PI_F);
				else if (kind == 2)	// whole and tenth degrees, as INI values give them
					x = static_cast<float>(random.integer(-7200, 7200)) * 0.1f * (PI_F / 180.0f);
				else
					x = random.anyMagnitude();
				break;
			case Domain::Unit:
				if (kind == 0)
					x = random.uniform(-1.0f, 1.0f);
				else if (kind == 1)	// next to the ends
				{
					const float step = static_cast<float>(random.integer(0, 4096)) * (1.0f / 16777216.0f);
					x = (random.next() & 1u) ? 1.0f - step : step - 1.0f;
				}
				else	// cosine of the angle between two grid directions
				{
					const float ax = static_cast<float>(random.integer(-300, 300));
					const float ay = static_cast<float>(random.integer(1, 300));
					const float length = std::sqrt(ax * ax + ay * ay);
					x = ax / length;
				}
				break;
			case Domain::Atan:
				x = (kind == 0) ? random.uniform(-10.0f, 10.0f) : random.anyMagnitude();
				break;
			case Domain::Atan2:
				if (kind == 0)	// between cell centres of the path finder
				{
					x = static_cast<float>(random.integer(-600, 600)) * 10.0f;
					y = static_cast<float>(random.integer(-600, 600)) * 10.0f;
				}
				else if (kind == 1)	// between object positions
				{
					x = random.uniform(-4000.0f, 4000.0f);
					y = random.uniform(-4000.0f, 4000.0f);
				}
				else if (kind == 2)	// normalized direction
				{
					const float vx = random.uniform(-1.0f, 1.0f);
					const float vy = random.uniform(-1.0f, 1.0f);
					const float length = std::sqrt(vx * vx + vy * vy) + 1.0e-6f;
					x = vx / length;
					y = vy / length;
				}
				else
				{
					x = random.anyMagnitude();
					y = random.anyMagnitude();
				}
				break;
			case Domain::Pow:
				x = (kind == 0) ? random.uniform(0.0f, 1.0f) : random.uniform(0.0f, 100.0f);
				if (kind == 2)
					y = static_cast<float>(random.integer(-4, 4)) * 0.5f;
				else if (kind == 3)
					y = static_cast<float>(random.integer(0, 900));	// per frame factors
				else
					y = random.uniform(-4.0f, 4.0f);
				break;
			case Domain::Exp:
				x = random.uniform(-20.0f, 20.0f);
				break;
			case Domain::Positive:
				x = (kind == 0) ? random.uniform(0.0f, 1.0f) : random.uniform(0.0f, 100000.0f);
				break;
			case Domain::Any:
				x = (kind == 0) ? random.uniform(-10000.0f, 10000.0f) : random.anyMagnitude();
				y = (kind == 0) ? random.uniform(1.0f, 100.0f) : random.anyMagnitude();
				break;
		}
		if (i < EDGE_COUNT * EDGE_COUNT)
		{
			x = EDGES[i % EDGE_COUNT];
			y = EDGES[i / EDGE_COUNT];
		}
		a.x[i] = x;
		a.y[i] = y;
	}
	return a;
}

// The calls are written as the game writes them. Each argument is read from a volatile, so the compiler
// neither computes a result while compiling nor replaces the loop by a vector version of the function.
using Kernel = void (*)(float x, float y, std::uint64_t *out);

#define FLOAT1(name, expr) \
	void name(float x, float, std::uint64_t *out) { volatile float vx = x; const float a = vx; out[0] = floatBits(expr); }
#define FLOAT2(name, expr) \
	void name(float x, float y, std::uint64_t *out) { volatile float vx = x; volatile float vy = y; const float a = vx; const float b = vy; out[0] = floatBits(expr); }
// The double function on a float argument, as double and rounded to float as the logic stores it.
#define DOUBLE1(name, expr) \
	void name(float x, float, std::uint64_t *out) { volatile float vx = x; const double a = vx; const double r = expr; out[0] = doubleBits(r); out[1] = floatBits(static_cast<float>(r)); }
#define DOUBLE2(name, expr) \
	void name(float x, float y, std::uint64_t *out) { volatile float vx = x; volatile float vy = y; const double a = vx; const double b = vy; const double r = expr; out[0] = doubleBits(r); out[1] = floatBits(static_cast<float>(r)); }

FLOAT1(kLogicSinf, LogicMath::sinf(a))
FLOAT1(kLogicCosf, LogicMath::cosf(a))
FLOAT1(kLogicTanf, LogicMath::tanf(a))
FLOAT1(kLogicAsinf, LogicMath::asinf(a))
FLOAT1(kLogicAcosf, LogicMath::acosf(a))
FLOAT1(kLogicAtanf, LogicMath::atanf(a))
FLOAT1(kLogicExpf, LogicMath::expf(a))
FLOAT1(kLogicLogf, LogicMath::logf(a))
FLOAT1(kLogicLog10f, LogicMath::log10f(a))
FLOAT1(kLogicAtanhf, LogicMath::atanhf(a))
FLOAT2(kLogicAtan2f, LogicMath::atan2f(a, b))
FLOAT2(kLogicPowf, LogicMath::powf(a, b))
DOUBLE1(kLogicSin, LogicMath::sin(a))
DOUBLE1(kLogicCos, LogicMath::cos(a))
DOUBLE1(kLogicTan, LogicMath::tan(a))
DOUBLE1(kLogicAsin, LogicMath::asin(a))
DOUBLE1(kLogicAcos, LogicMath::acos(a))
DOUBLE1(kLogicAtan, LogicMath::atan(a))
DOUBLE1(kLogicExp, LogicMath::exp(a))
DOUBLE1(kLogicLog, LogicMath::log(a))
DOUBLE1(kLogicLog10, LogicMath::log10(a))
DOUBLE1(kLogicAtanh, LogicMath::atanh(a))
DOUBLE2(kLogicAtan2, LogicMath::atan2(a, b))
DOUBLE2(kLogicPow, LogicMath::pow(a, b))
FLOAT1(kSinf, sinf(a))
FLOAT1(kCosf, cosf(a))
FLOAT1(kTanf, tanf(a))
FLOAT1(kAsinf, asinf(a))
FLOAT1(kAcosf, acosf(a))
FLOAT1(kAtanf, atanf(a))
FLOAT2(kAtan2f, atan2f(a, b))
FLOAT2(kPowf, powf(a, b))
FLOAT1(kExpf, expf(a))
FLOAT1(kLogf, logf(a))
FLOAT1(kLog10f, log10f(a))
DOUBLE1(kSin, sin(a))
DOUBLE1(kCos, cos(a))
DOUBLE1(kTan, tan(a))
DOUBLE1(kAsin, asin(a))
DOUBLE1(kAcos, acos(a))
DOUBLE1(kAtan, atan(a))
DOUBLE2(kAtan2, atan2(a, b))
DOUBLE2(kPow, pow(a, b))
DOUBLE1(kExp, exp(a))
DOUBLE1(kLog, log(a))
DOUBLE1(kLog10, log10(a))
FLOAT1(kSqrtf, sqrtf(a))
DOUBLE1(kSqrt, sqrt(a))
FLOAT1(kFloorf, floorf(a))
FLOAT1(kCeilf, ceilf(a))
FLOAT2(kFmodf, fmodf(a, b))
DOUBLE2(kFmod, fmod(a, b))

// Sine and cosine of one angle together, as the rotations of Matrix3D do: compilers may turn this into one
// call of a combined function.
void kSinCos(float x, float, std::uint64_t *out)
{
	volatile float vx = x;
	const float a = vx;
	const float c = cosf(a);
	const float s = sinf(a);
	out[0] = floatBits(c);
	out[1] = floatBits(s);
}

// Numbers as the INI files write them (INI::scanReal uses sscanf).
void kScanFloat(float x, float, std::uint64_t *out)
{
	char text[64];
	const double value = x;
	std::snprintf(text, sizeof(text), (std::fabs(value) < 1.0e6) ? "%.6f" : "%.9g", value);
	float result = 0.0f;
	if (std::sscanf(text, "%f", &result) != 1)
		result = -12345.0f;
	out[0] = floatBits(result);
}

struct Function
{
	const char *name;
	Domain domain;
	Kernel kernel;
	int results;
	std::size_t step;	// every step-th argument (slow functions)
};

const Function FUNCTIONS[] = {
	{ "logic_sinf", Domain::Angle, kLogicSinf, 1, 1 },
	{ "logic_cosf", Domain::Angle, kLogicCosf, 1, 1 },
	{ "logic_tanf", Domain::Angle, kLogicTanf, 1, 1 },
	{ "logic_asinf", Domain::Unit, kLogicAsinf, 1, 1 },
	{ "logic_acosf", Domain::Unit, kLogicAcosf, 1, 1 },
	{ "logic_atanf", Domain::Atan, kLogicAtanf, 1, 1 },
	{ "logic_atan2f", Domain::Atan2, kLogicAtan2f, 1, 1 },
	{ "logic_powf", Domain::Pow, kLogicPowf, 1, 1 },
	{ "logic_expf", Domain::Exp, kLogicExpf, 1, 1 },
	{ "logic_logf", Domain::Positive, kLogicLogf, 1, 1 },
	{ "logic_log10f", Domain::Positive, kLogicLog10f, 1, 1 },
	{ "logic_atanhf", Domain::Unit, kLogicAtanhf, 1, 1 },
	{ "logic_sin", Domain::Angle, kLogicSin, 2, 1 },
	{ "logic_cos", Domain::Angle, kLogicCos, 2, 1 },
	{ "logic_tan", Domain::Angle, kLogicTan, 2, 1 },
	{ "logic_asin", Domain::Unit, kLogicAsin, 2, 1 },
	{ "logic_acos", Domain::Unit, kLogicAcos, 2, 1 },
	{ "logic_atan", Domain::Atan, kLogicAtan, 2, 1 },
	{ "logic_atan2", Domain::Atan2, kLogicAtan2, 2, 1 },
	{ "logic_pow", Domain::Pow, kLogicPow, 2, 1 },
	{ "logic_exp", Domain::Exp, kLogicExp, 2, 1 },
	{ "logic_log", Domain::Positive, kLogicLog, 2, 1 },
	{ "logic_log10", Domain::Positive, kLogicLog10, 2, 1 },
	{ "logic_atanh", Domain::Unit, kLogicAtanh, 2, 1 },
	{ "sinf", Domain::Angle, kSinf, 1, 1 },
	{ "cosf", Domain::Angle, kCosf, 1, 1 },
	{ "tanf", Domain::Angle, kTanf, 1, 1 },
	{ "sincosf", Domain::Angle, kSinCos, 2, 1 },
	{ "asinf", Domain::Unit, kAsinf, 1, 1 },
	{ "acosf", Domain::Unit, kAcosf, 1, 1 },
	{ "atanf", Domain::Atan, kAtanf, 1, 1 },
	{ "atan2f", Domain::Atan2, kAtan2f, 1, 1 },
	{ "powf", Domain::Pow, kPowf, 1, 1 },
	{ "expf", Domain::Exp, kExpf, 1, 1 },
	{ "logf", Domain::Positive, kLogf, 1, 1 },
	{ "log10f", Domain::Positive, kLog10f, 1, 1 },
	{ "sin", Domain::Angle, kSin, 2, 1 },
	{ "cos", Domain::Angle, kCos, 2, 1 },
	{ "tan", Domain::Angle, kTan, 2, 1 },
	{ "asin", Domain::Unit, kAsin, 2, 1 },
	{ "acos", Domain::Unit, kAcos, 2, 1 },
	{ "atan", Domain::Atan, kAtan, 2, 1 },
	{ "atan2", Domain::Atan2, kAtan2, 2, 1 },
	{ "pow", Domain::Pow, kPow, 2, 1 },
	{ "exp", Domain::Exp, kExp, 2, 1 },
	{ "log", Domain::Positive, kLog, 2, 1 },
	{ "log10", Domain::Positive, kLog10, 2, 1 },
	{ "sqrtf", Domain::Positive, kSqrtf, 1, 1 },
	{ "sqrt", Domain::Positive, kSqrt, 2, 1 },
	{ "floorf", Domain::Any, kFloorf, 1, 1 },
	{ "ceilf", Domain::Any, kCeilf, 1, 1 },
	{ "fmodf", Domain::Any, kFmodf, 1, 1 },
	{ "fmod", Domain::Any, kFmod, 2, 1 },
	{ "scanf", Domain::Any, kScanFloat, 1, 8 },
};

const Function *findFunction(const char *name)
{
	for (const Function &f : FUNCTIONS)
		if (std::strcmp(f.name, name) == 0)
			return &f;
	std::fprintf(stderr, "unknown function: %s\n", name);
	return nullptr;
}

std::uint64_t resultHash(const Function &f, const Arguments &args, std::size_t first, std::size_t end)
{
	std::uint64_t hash = FNV_START;
	for (std::size_t i = first; i < end; i += f.step)
	{
		std::uint64_t out[2] = { 0, 0 };
		f.kernel(args.x[i], args.y[i], out);
		for (int r = 0; r < f.results; ++r)
			hash = fnv(hash, out[r]);
	}
	return hash;
}

std::uint64_t argumentHash(const Function &f, const Arguments &args)
{
	std::uint64_t hash = FNV_START;
	for (std::size_t i = 0; i < VALUES; i += f.step)
		hash = fnv(hash, (floatBits(args.x[i]) << 32) | floatBits(args.y[i]));
	return hash;
}

void printCall(const Function &f, float x, float y)
{
	std::uint64_t out[2] = { 0, 0 };
	f.kernel(x, y, out);
	std::printf("x=%08x(%.9g) y=%08x(%.9g) ->", static_cast<unsigned>(floatBits(x)), static_cast<double>(x),
		static_cast<unsigned>(floatBits(y)), static_cast<double>(y));
	for (int r = 0; r < f.results; ++r)
		std::printf(" %llx", static_cast<unsigned long long>(out[r]));
	std::printf("\n");
}

float parseValue(const char *text)
{
	if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X'))
		return floatFromBits(static_cast<std::uint32_t>(std::strtoul(text + 2, nullptr, 16)));
	return std::strtof(text, nullptr);
}

const char *buildName()
{
#if defined(__clang__)
	return "clang " __clang_version__;
#elif defined(__MINGW64__)
	return "MinGW GCC " __VERSION__;
#elif defined(__GNUC__)
	return "GCC " __VERSION__;
#else
	return "MSVC";
#endif
}

}	// namespace

int main(int argc, char **argv)
{
	if (argc >= 2 && std::strcmp(argv[1], "--blocks") == 0 && argc == 3)
	{
		const Function *f = findFunction(argv[2]);
		if (f == nullptr)
			return 2;
		const Arguments args = makeArguments(f->domain);
		for (std::size_t first = 0; first < VALUES; first += BLOCK)
			std::printf("%zu %016llx\n", first, static_cast<unsigned long long>(resultHash(*f, args, first, first + BLOCK)));
		return 0;
	}
	if (argc >= 2 && std::strcmp(argv[1], "--dump") == 0 && argc == 5)
	{
		const Function *f = findFunction(argv[2]);
		if (f == nullptr)
			return 2;
		const Arguments args = makeArguments(f->domain);
		const std::size_t first = std::strtoull(argv[3], nullptr, 10);
		const std::size_t count = std::strtoull(argv[4], nullptr, 10);
		for (std::size_t i = first; i < VALUES && i < first + count; ++i)
		{
			std::printf("%zu ", i);
			printCall(*f, args.x[i], args.y[i]);
		}
		return 0;
	}
	if (argc >= 2 && std::strcmp(argv[1], "--eval") == 0 && (argc == 4 || argc == 5))
	{
		const Function *f = findFunction(argv[2]);
		if (f == nullptr)
			return 2;
		printCall(*f, parseValue(argv[3]), (argc == 5) ? parseValue(argv[4]) : 0.0f);
		return 0;
	}
	if (argc != 1)
	{
		std::fprintf(stderr, "usage: MathProbe [--blocks f | --dump f first count | --eval f x [y]]\n");
		return 2;
	}

	std::printf("mathprobe 1\n");
	std::printf("compiler %s\n", buildName());
	std::uint64_t total = FNV_START;
	std::vector<Arguments> cache(static_cast<std::size_t>(Domain::Any) + 1);
	for (const Function &f : FUNCTIONS)
	{
		Arguments &args = cache[static_cast<std::size_t>(f.domain)];
		if (args.x.empty())
			args = makeArguments(f.domain);
		const std::uint64_t in = argumentHash(f, args);
		const std::uint64_t out = resultHash(f, args, 0, VALUES);
		total = fnv(fnv(total, in), out);
		std::printf("%-8s %zu %016llx %016llx\n", f.name, VALUES / f.step, static_cast<unsigned long long>(in),
			static_cast<unsigned long long>(out));
		std::fflush(stdout);
	}
	std::printf("total %016llx\n", static_cast<unsigned long long>(total));
	return 0;
}
