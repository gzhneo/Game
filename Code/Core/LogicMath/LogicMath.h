/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// LogicMath.h -- the elementary functions of the game logic. Builds can only play together and exchange
// replays if they compute the same bits, and the math libraries of the compilers and of different C library
// versions do not. These functions are compiled into the program (from OpenLibm, see README.md), so every
// build computes them alike. Game logic and everything it reads use them instead of sin(), atan2() etc. of
// the C runtime; sqrt(), fabs(), floor(), ceil() and fmod() are exact by IEEE 754 and stay those of the
// runtime.
//
// The float and double functions have different names, as in C, so the precision of a call is visible.

#pragma once

namespace LogicMath
{

float sinf(float x);
float cosf(float x);
float tanf(float x);
float asinf(float x);
float acosf(float x);
float atanf(float x);
float atan2f(float y, float x);
float powf(float x, float y);
float expf(float x);
float logf(float x);
float log10f(float x);
float atanhf(float x);

double sin(double x);
double cos(double x);
double tan(double x);
double asin(double x);
double acos(double x);
double atan(double x);
double atan2(double y, double x);
double pow(double x, double y);
double exp(double x);
double log(double x);
double log10(double x);
double atanh(double x);

} // namespace LogicMath
