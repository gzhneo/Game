#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""No direct calls of the C runtime's math functions where the game logic computes.

  python3 tools/determinism/mathcheck.py              check the source tree (exit code 0: clean)
  python3 tools/determinism/mathcheck.py --selftest   check the check against planted calls

The math libraries of the compilers and C library versions return different bits, so builds would not
compute the same game. Code in the folders below calls LogicMath (Code/Core/LogicMath) instead of sin,
atan2, pow, ... of the runtime. Functions that IEEE 754 defines exactly (sqrt, fabs, floor, ceil, fmod,
lround) stay those of the runtime. The approximate SSE instructions (reciprocal, reciprocal square root)
differ between processors and are reported too.

The renderer (Code/Renderer) and the platform layers for window, input and sound are not checked: nothing
they compute goes back into the logic.

The check reads text only; it needs neither Git nor a build.
"""
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))

FOLDERS = ("Code/Core", "Code/GameEngine", "Code/Platform/W3DDevice", "Code/Games")
# The implementation itself, and code of others that computes no floating point.
SKIPPED = ("Code/Core/LogicMath/", "Code/Core/Monocypher/")
ENDINGS = (".cpp", ".c", ".h", ".hpp", ".inl", ".cc")

# file -> (names, reason). An entry that no longer matches anything is an error.
EXCEPTIONS = {
    "Code/Core/EngineCore/Engine/WaveField.cpp": (
        {"cos", "sin", "log", "pow"}, "waves of the water surface, read by the renderer only"),
    "Code/Core/EngineCore/Engine/RippleField.cpp": (
        {"cos", "sin", "exp"}, "ripples of the water surface, read by the renderer only"),
    "Code/Core/EngineCore/Engine/RockMantle.cpp": (
        {"pow"}, "rock surface over the steep terrain, read by the renderer only"),
    "Code/Platform/W3DDevice/GameClient/Drawable/Draw/W3DModelDraw.cpp": (
        {"log"}, "LogClass::log, a member function that writes text"),
}

NAMES = ("sin cos tan asin acos atan atan2 sinh cosh tanh asinh acosh atanh sincos exp exp2 expm1 "
         "log log2 log10 log1p pow cbrt hypot erf erfc tgamma lgamma").split()
ALTERNATIVES = "|".join(sorted(NAMES, key=len, reverse=True))
# the functions with or without the f or l suffix, the _hypot forms of MSVC and the compiler builtins
NAME = r"(?:__builtin_|_)?(?:%s)[fl]?" % ALTERNATIVES

# A call: the name, then "(" (also on the next line). Members (x.log, p->log) and names qualified with
# anything but std or the global namespace (LogicMath::sin, PortMapper::log) are other functions.
CALL = re.compile(r"(?<![\w.])(?<!->)(?P<qualifier>(?:\b\w+\s*)?::\s*)?(?P<name>%s)\b(?P<paren>\s*\()?" % NAME)
INTRINSIC = re.compile(r"\b_mm(?:256)?_r(?:cp|sqrt)\w*")
# The type before the name of a declaration ("void log(...)"), as opposed to "return log(x)".
DECLARATION = re.compile(r"(?<!\w)(?!return\b|else\b|case\b|throw\b|co_return\b|co_yield\b)[A-Za-z_]\w*[\s*&]+$")
SKIP = re.compile(r"""/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])+'""", re.S)


def code_only(text):
    """Comments and literals blanked, line structure kept."""
    return SKIP.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)), text)


def calls(text):
    """(line, name as written) of every forbidden use in the source text."""
    code = code_only(text)
    found = []
    for m in CALL.finditer(code):
        name = m.group("name")
        qualifier = re.sub(r"\s", "", m.group("qualifier") or "")
        if qualifier not in ("", "::", "std::"):
            continue
        suffixed = name.startswith("__builtin_") or (name.endswith("f") and name[:-1] in NAMES and name != "erf")
        # A bare "sin" without "(" is a variable; "std::sin", "::sin" and "sinf" name the function (a
        # pointer to it, a using-declaration).
        if not m.group("paren") and not (qualifier or suffixed):
            continue
        if m.group("paren"):
            if code[m.end():].lstrip().startswith(")"):
                continue        # no argument: another function of that name
            line_start = code.rfind("\n", 0, m.start()) + 1
            if not qualifier and DECLARATION.search(code[line_start:m.start()]):
                continue
        found.append((code.count("\n", 0, m.start("name")) + 1, qualifier + name))
    for m in INTRINSIC.finditer(code):
        found.append((code.count("\n", 0, m.start()) + 1, m.group(0)))
    return sorted(found)


def plain(name):
    return name.rsplit(":", 1)[-1]


def sources():
    for folder in FOLDERS:
        for base, _dirs, names in os.walk(os.path.join(ROOT, folder)):
            for name in sorted(names):
                rel = os.path.relpath(os.path.join(base, name), ROOT).replace(os.sep, "/")
                if name.lower().endswith(ENDINGS) and not rel.startswith(SKIPPED):
                    yield rel


def check():
    used, violations, files = set(), [], 0
    for rel in sorted(sources()):
        files += 1
        with open(os.path.join(ROOT, rel), "r", encoding="latin-1") as f:
            text = f.read()
        allowed = EXCEPTIONS.get(rel, (set(), ""))[0]
        for line, name in calls(text):
            if plain(name) in allowed:
                used.add((rel, plain(name)))
            else:
                violations.append("%s:%d: %s -- use LogicMath (\"LogicMath/LogicMath.h\")" % (rel, line, name))
    for rel, (names, _reason) in sorted(EXCEPTIONS.items()):
        for name in sorted(names):
            if (rel, name) not in used:
                violations.append("%s: exception for %s no longer matches; remove it" % (rel, name))
    for violation in violations:
        print(violation)
    if violations:
        print("Math calls of the game logic: %d violation(s)" % len(violations))
        return 1
    print("Math calls of the game logic: %d files, no direct call of the runtime's functions (%d exception(s))"
          % (files, len(used)))
    return 0


PLANTED = (
    "float a = sinf(x);",
    "float a = std::sin(x);",
    "double a = ::sin(x);",
    "float a = atan2f\n\t\t(y, x);",
    "float a = std::\n\tpow(x, 2);",
    "return sin(x);",
    "if (a > log(b)) {}",
    "float (*f)(float) = &sinf;",
    "using std::cos;",
    "float a = __builtin_expf(x);",
    "double a = _hypot(x, y);",
    "__m128 a = _mm_rsqrt_ss(b);",
)
ALLOWED = (
    "float a = LogicMath::sinf(x) + LogicMath::sin(x);",
    "float a = sqrtf(x) + std::floor(x) + fmod(x, y);",
    "// sin(x) in a comment\n/* cos(x) */ const char *s = \"tan(x)\";",
    "void log(const char *format, ...);",
    "std::vector<std::string> log() const;",
    "std::vector<std::string> PortMapper::log() const { return m_log; }",
    "object.log(\"x\"); pointer->exp(1);",
    "int sin = 0; sin += exp;",
    "Real Sin(Real x); Real a = Sin(x);",
)


def selftest():
    failed = [text for text in PLANTED if not calls(text)] + [text for text in ALLOWED if calls(text)]
    for text in failed:
        print("selftest: wrong result for %r: %s" % (text, calls(text)))
    if failed:
        return 1
    print("Selftest: %d planted calls found, %d other texts accepted" % (len(PLANTED), len(ALLOWED)))
    return 0


if __name__ == "__main__":
    if "--selftest" in sys.argv[1:]:
        sys.exit(selftest())
    sys.exit(check())
