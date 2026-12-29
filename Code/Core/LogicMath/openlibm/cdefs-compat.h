/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// Stands in for OpenLibm's compiler compatibility header. The aliases of the originals (long double
// names, ldexp) are not wanted here: they would define symbols of the system's math library.

#ifndef LOGICMATH_CDEFS_COMPAT_H
#define LOGICMATH_CDEFS_COMPAT_H

#define openlibm_weak_reference(sym, alias)
#define openlibm_strong_reference(sym, alias)

#endif
