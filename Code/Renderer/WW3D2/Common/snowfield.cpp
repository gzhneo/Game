/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// snowfield.cpp -- see snowfield.h.

#include "snowfield.h"

#include <math.h>

namespace {

struct Layer
{
	float	flakes;			///< at strength and density 1
	float	width, height;	///< of the box (world)
	float	ahead;			///< center of the box in front of the camera (world)
	float	size;			///< diameter of a flake (world)
	float	opacity;
	float	appear, fade;	///< distance to the camera where the flakes begin, length of the transition
	float	sharpness;		///< edge of the flake, low = blurred
};

// The wide box covers what the usual camera sees of the ground. Its flakes would be huge right in front of the camera,
// so they begin further away, where the middle and the near layer end.
const Layer LAYER[SNOW_LAYERS] = {
	{ 49152.0f, SNOW_WIDE_BOX, 384.0f, 610.0f, 1.30f, 0.90f, 70.0f, 80.0f, 2.2f },
	{ 16384.0f,        384.0f, 256.0f, 170.0f, 0.85f, 0.80f, 30.0f, 40.0f, 1.8f },
	{  2048.0f,        160.0f, 160.0f,  75.0f, 0.75f, 0.45f,  6.0f, 14.0f, 1.1f },
};
const float ABOVE_CAMERA = 8.0f;		///< the wide box ends this far above the camera

// Light flakes fall slower and drift further.
const double FALL[SNOW_CLASSES]  = { 1.20, 1.05, 0.90, 0.75 };
const double DRIFT[SNOW_CLASSES] = { 0.80, 0.95, 1.10, 1.30 };

// Direction of the clouds (cloudfield.cpp), speed in world units per second and gusts: share, angular speed, start.
const double WIND_DIRECTION[2] = { 0.5692, 0.8222 };
const double WIND_SPEED = 6.0;
const double GUST[2][3] = { { 0.45, 0.37, 0.0 }, { 0.30, 0.91, 1.3 } };

const double SWIRL[4] = { 0.70, 0.53, 1.31, 1.07 };		///< angular speeds
const double TWO_PI = 6.283185307179586;

const float MOST = 2.5f;		///< flakes: largest product of strength and density

float Clamp(float v, float lo, float hi)
{
	return (v < lo) ? lo : ((v > hi) ? hi : v);
}

float Fraction(double v)
{
	const float f = static_cast<float>(v - floor(v));
	return (f >= 1.0f) ? 0.0f : f;		// rounding up to 1 is the start of the next repetition
}

}  // namespace

double Snow_Wind_Way(double seconds)
{
	double way = seconds;
	for (const double (&g)[3] : GUST) way += g[0] / g[1] * (cos(g[2]) - cos(g[1] * seconds + g[2]));
	return way * WIND_SPEED;
}

void Snow_Wide_Center(const float (&camera)[3], const float (&forward)[3], float (&center)[3])
{
	center[0] = camera[0] + forward[0] * LAYER[0].ahead;
	center[1] = camera[1] + forward[1] * LAYER[0].ahead;
	center[2] = camera[2] + ABOVE_CAMERA - 0.5f * LAYER[0].height;
}

void Snow_Field_Constants(const SnowFieldInput& in, SnowFieldConstants& out)
{
	const double seconds = in.milliseconds / 1000.0;
	const double wind = Snow_Wind_Way(seconds);
	const double fall = seconds * static_cast<double>(Clamp(in.velocity, 3.0f, 40.0f));
	const float amount = Clamp(Clamp(in.strength, 0.0f, 2.0f) * Clamp(in.density, 0.25f, 2.0f), 0.0f, MOST);
	const float swirl = Clamp(in.swirl, 0.0f, 10.0f);
	unsigned flakes = 0;
	for (int l = 0; l < SNOW_LAYERS; ++l) {
		const Layer& s = LAYER[l];
		flakes += static_cast<unsigned>(s.flakes * amount);
		out.layer[l][0] = static_cast<float>(flakes);
		out.layer[l][1] = s.width;
		out.layer[l][2] = s.height;
		out.layer[l][3] = s.size;
		float center[3];
		if (l == 0) Snow_Wide_Center(in.camera, in.forward, center);
		else {
			for (int k = 0; k < 3; ++k) center[k] = in.camera[k] + in.forward[k] * s.ahead;
		}
		for (int k = 0; k < 3; ++k) out.center[l][k] = center[k];
		out.center[l][3] = s.opacity;
		out.look[l][0] = s.appear;
		out.look[l][1] = 1.0f / s.fade;
		out.look[l][2] = s.sharpness;
		out.look[l][3] = (l == 0) ? swirl : 0.5f * swirl;
		for (int c = 0; c < SNOW_CLASSES; ++c) {
			float* phase = out.phase[l * SNOW_CLASSES + c];
			phase[0] = Fraction(wind * DRIFT[c] * WIND_DIRECTION[0] / static_cast<double>(s.width));
			phase[1] = Fraction(wind * DRIFT[c] * WIND_DIRECTION[1] / static_cast<double>(s.width));
			phase[2] = Fraction(-fall * FALL[c] / static_cast<double>(s.height));
			phase[3] = 0.0f;
		}
	}
	for (int k = 0; k < 4; ++k) out.swirl[k] = static_cast<float>(fmod(seconds * SWIRL[k], TWO_PI));
	out.flakes = flakes;
}
