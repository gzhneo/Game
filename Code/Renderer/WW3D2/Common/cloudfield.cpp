/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
**	Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// cloudfield.cpp -- see cloudfield.h.

#include "cloudfield.h"
#include <math.h>
#include <vector>

namespace {

// Height of the clouds, periods of the two layers and their drift (world units, units per second). The first layer gives
// the clouds, about as wide as the visible ground, the second frays them. Both drift the same way at different speed.
const float CLOUD_HEIGHT     = 400.0f;
const float CLOUD_PERIOD_A   = 2300.0f;
const float CLOUD_PERIOD_B   = 830.0f;
const double CLOUD_DRIFT_A[2] = { 9.0, 13.0 };
const double CLOUD_DRIFT_B[2] = { 12.0, 15.0 };
const float CLOUD_LAYER_B    = 0.35f;		// share of the second layer; the shader holds the same number
const float CLOUD_BEGIN      = 0.50f;
const float CLOUD_FULL       = 0.72f;
const float CLOUD_STRENGTH   = 0.75f;		// darkening under full cloud at setting 1, as a share of a full sun shadow
const float CLOUD_MAX_SLOPE  = 4.0f;		// a low sun must not move the shadow by whole periods

unsigned Hash(unsigned x, unsigned y, unsigned octave)
{
	unsigned h = x * 374761393u + y * 668265263u + octave * 2246822519u + 1013904223u;
	h = (h ^ (h >> 13)) * 1274126177u;
	return h ^ (h >> 16);
}

// Value noise with cells x cells lattice points, tiling, in 16.16 fixed point: the same result with every compiler.
unsigned Layer(unsigned px, unsigned py, unsigned cells, unsigned octave)
{
	const unsigned step = CLOUD_NOISE_SIZE / cells;
	const unsigned x0 = px / step, y0 = py / step;
	const unsigned x1 = (x0 + 1) % cells, y1 = (y0 + 1) % cells;
	const auto smooth = [step](unsigned offset) {			// 3t^2 - 2t^3 with t = offset / step, 0..65536
		const unsigned long long t = offset, s = step;
		return static_cast<unsigned long long>((t * t * (3 * s - 2 * t) * 65536ull) / (s * s * s));
	};
	const unsigned long long fx = smooth(px % step), fy = smooth(py % step);
	const unsigned long long a = Hash(x0, y0, octave) & 0xFFFFu, b = Hash(x1, y0, octave) & 0xFFFFu;
	const unsigned long long c = Hash(x0, y1, octave) & 0xFFFFu, d = Hash(x1, y1, octave) & 0xFFFFu;
	const unsigned long long top = a * (65536ull - fx) + b * fx, bottom = c * (65536ull - fx) + d * fx;
	return static_cast<unsigned>(((top >> 16) * (65536ull - fy) + (bottom >> 16) * fy) >> 16);
}

float Fraction(double v)
{
	const double f = v - floor(v);
	return static_cast<float>(f);
}

}  // namespace

void Cloud_Noise(unsigned char* texels)
{
	const unsigned count = CLOUD_NOISE_SIZE * CLOUD_NOISE_SIZE;
	std::vector<unsigned> value(count);
	unsigned highest = 0;
	for (unsigned y = 0; y < CLOUD_NOISE_SIZE; ++y) {
		for (unsigned x = 0; x < CLOUD_NOISE_SIZE; ++x) {
			unsigned sum = 0, octave = 0;
			for (unsigned cells = 4; cells <= 64; cells *= 2, ++octave)
				sum += Layer(x, y, cells, octave) >> octave;
			value[y * CLOUD_NOISE_SIZE + x] = sum;
			if (sum > highest) highest = sum;
		}
	}
	// By rank instead of by value: counting sort, equal sums keep the order of their texels.
	std::vector<unsigned> first(highest + 2, 0u);
	for (unsigned i = 0; i < count; ++i) ++first[value[i] + 1];
	for (unsigned v = 1; v < first.size(); ++v) first[v] += first[v - 1];
	for (unsigned i = 0; i < count; ++i) texels[i] = static_cast<unsigned char>((first[value[i]]++ * 256u) / count);
}

void Cloud_Field_Constants(const float (&to_sun)[3], float setting, unsigned milliseconds, const float (&shadow_color)[3],
	CloudFieldConstants& out)
{
	const float up = (to_sun[2] > 1e-3f) ? to_sun[2] : 1e-3f;
	float slope[2] = { to_sun[0] / up, to_sun[1] / up };
	const float length = sqrtf(slope[0] * slope[0] + slope[1] * slope[1]);
	if (length > CLOUD_MAX_SLOPE) {
		slope[0] *= CLOUD_MAX_SLOPE / length;
		slope[1] *= CLOUD_MAX_SLOPE / length;
	}
	float strength = (setting > 0.0f) ? CLOUD_STRENGTH * setting : 0.0f;
	if (strength > 1.0f) strength = 1.0f;
	out.sun[0] = slope[0];
	out.sun[1] = slope[1];
	out.sun[2] = CLOUD_HEIGHT;
	out.sun[3] = strength;
	out.shape[0] = 1.0f / CLOUD_PERIOD_A;
	out.shape[1] = 1.0f / CLOUD_PERIOD_B;
	out.shape[2] = CLOUD_BEGIN;
	out.shape[3] = 1.0f / (CLOUD_FULL - CLOUD_BEGIN);
	const double seconds = milliseconds / 1000.0;
	// Minus: the pattern moves toward positive x and y.
	out.drift[0] = Fraction(-seconds * CLOUD_DRIFT_A[0] / CLOUD_PERIOD_A);
	out.drift[1] = Fraction(-seconds * CLOUD_DRIFT_A[1] / CLOUD_PERIOD_A);
	out.drift[2] = Fraction(-seconds * CLOUD_DRIFT_B[0] / CLOUD_PERIOD_B);
	out.drift[3] = Fraction(-seconds * CLOUD_DRIFT_B[1] / CLOUD_PERIOD_B);
	for (int k = 0; k < 3; ++k) out.color[k] = shadow_color[k];
	out.color[3] = 0.0f;
}

float Cloud_Cover(const CloudFieldConstants& c, float first, float second)
{
	const float n = first + (second - first) * CLOUD_LAYER_B;
	float t = (n - c.shape[2]) * c.shape[3];
	t = (t < 0.0f) ? 0.0f : ((t > 1.0f) ? 1.0f : t);
	return t * t * (3.0f - 2.0f * t);
}

int Ground_Blocks(int points)
{
	return (points > 0) ? (points + GROUND_BLOCK - 1) / GROUND_BLOCK : 0;
}

void Ground_Smooth(const unsigned char* heights, int width, int height, float height_scale, float* out)
{
	const int nx = Ground_Blocks(width), ny = Ground_Blocks(height);
	std::vector<float> from(static_cast<size_t>(nx) * static_cast<size_t>(ny));
	for (int by = 0; by < ny; ++by) {
		for (int bx = 0; bx < nx; ++bx) {
			unsigned sum = 0, n = 0;
			for (int y = by * GROUND_BLOCK; y < (by + 1) * GROUND_BLOCK && y < height; ++y)
				for (int x = bx * GROUND_BLOCK; x < (bx + 1) * GROUND_BLOCK && x < width; ++x, ++n)
					sum += heights[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
			from[static_cast<size_t>(by * nx + bx)] = height_scale * static_cast<float>(sum) / static_cast<float>(n);
		}
	}
	// Two rounds of 1-2-1 in both directions, the border repeated.
	for (int round = 0; round < 2; ++round) {
		for (int y = 0; y < ny; ++y) {
			for (int x = 0; x < nx; ++x) {
				float sum = 0.0f;
				for (int dy = -1; dy <= 1; ++dy) {
					for (int dx = -1; dx <= 1; ++dx) {
						const int qx = (x + dx < 0) ? 0 : ((x + dx >= nx) ? nx - 1 : x + dx);
						const int qy = (y + dy < 0) ? 0 : ((y + dy >= ny) ? ny - 1 : y + dy);
						sum += from[static_cast<size_t>(qy * nx + qx)] * static_cast<float>((dx ? 1 : 2) * (dy ? 1 : 2));
					}
				}
				out[y * nx + x] = sum / 16.0f;
			}
		}
		from.assign(out, out + static_cast<size_t>(nx) * static_cast<size_t>(ny));
	}
}
