# LogicMath

The elementary functions of the game logic: `sin cos tan asin acos atan atan2 pow exp log log10 atanh`,
each for `float` (`sinf`, ...) and `double`, in the namespace `LogicMath` (`LogicMath.h`).

Builds can only play together and exchange replays if the game logic computes the same bits. The math
libraries differ (UCRT, the versions of glibc, MinGW), so these functions are compiled into the program.
They use IEEE 754 basic operations and, from the C runtime, only the functions it has to compute exactly
(`sqrt`, `sqrtf`, `fabs`, `fabsf`, `floor`). The project is built without fused multiply-add; `long double`
is not used.

`EngineTests` compares checksums of their results with fixed values and their error with the functions of
the C runtime.

## Sources

`openlibm/` holds files of [OpenLibm](https://github.com/JuliaMath/openlibm) 0.8.7 (commit
`9fbeafcd4f1b6ef6aa3946c1c8faead50f38a94d`), which derive from FreeBSD's msun and Sun's fdlibm. Every file
carries Sun Microsystems' notice (use, copy, modification and distribution freely granted, provided that
the notice is preserved); it is compatible with the GPL. `openlibm/LICENSE.md` is OpenLibm's license file
unchanged; it also covers parts that are not included here.

Taken from `src/`:

- `s_sin.c s_cos.c s_tan.c s_atan.c e_asin.c e_acos.c e_atan2.c e_exp.c e_log.c e_log10.c e_pow.c e_atanh.c
  s_log1p.c s_scalbn.c s_copysign.c k_sin.c k_cos.c k_tan.c k_rem_pio2.c e_rem_pio2.c k_log.h`
- `s_sinf.c s_cosf.c s_tanf.c s_atanf.c e_asinf.c e_acosf.c e_atan2f.c e_expf.c e_logf.c e_log10f.c
  e_powf.c e_atanhf.c s_log1pf.c s_scalbnf.c s_copysignf.c k_sinf.c k_cosf.c k_tanf.c e_rem_pio2f.c
  k_logf.h`

The only change to them: `#include <openlibm_math.h>` became `#include "openlibm_math.h"`, so that no
additional include path is needed. In `e_log.c e_log10.c e_log10f.c e_logf.c e_atanh.c e_atanhf.c s_log1p.c
s_log1pf.c` the special cases divide by a `volatile` zero, because MSVC rejects a division by a constant zero. In `e_asinf.c`
the square root is `sqrtf`, so that no compiler takes it in `double`.

Written for this project, in place of headers of OpenLibm:

- `openlibm/math_private.h`: only the macros the files use; the words of a value are read and written with
  `std::bit_cast` instead of unions, `long double` is taken to be `double` everywhere (it selects the size
  of a table), no inline assembly, `nan_mix` without `long double`.
- `openlibm/cdefs-compat.h`: the symbol aliases are empty.
- `openlibm/openlibm_math.h`: empty.

`LogicMath.cpp` compiles all files as C++ in one translation unit. It renames every function (`sinf` to
`msun_sinf`, ...), so that none replaces or is replaced by the function or built-in of the same name, and
gives each file a namespace for its constants. After an update run `EngineTests`: changed results are a
change of the game logic.
