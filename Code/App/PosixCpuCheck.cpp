/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// PosixCpuCheck.cpp -- the AVX2/FMA3 check of CpuCheck.cpp on Linux: a clear message instead of an
// illegal instruction. Built without AVX (no other project code here), runs before the ordinary
// static initialisers.

#include <cstdio>
#include <cstdlib>

namespace
{
	__attribute__((constructor(101))) void checkCpuAtStartup()
	{
		__builtin_cpu_init();
		if (__builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma"))
			return;
		fputs("GZH Neo: this build requires a CPU with AVX2 and FMA3 support\n"
			"(Intel Haswell 2013 or later, AMD Excavator 2015 or Ryzen).\n"
			"The processor of this computer (or the virtual machine) does not support both.\n", stderr);
		_Exit(1);
	}
}
