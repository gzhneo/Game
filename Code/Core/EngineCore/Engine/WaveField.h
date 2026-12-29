/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// WaveField.h -- waves of open water as they run: a sum of many waves, each with the speed that belongs to its length.
//
// Three bands of wavelengths, one tile each: swell, wind waves and short waves. A tile repeats seamlessly in space, the
// whole field after WAVE_PERIOD seconds. The tiles have different sizes and are turned against each other, so their sum
// does not repeat visibly. The result is a function of the time alone. Display only.
//
// Depends on no engine header so it runs in unit tests without the game.

#pragma once

#ifndef ENGINE_WAVEFIELD_H
#define ENGINE_WAVEFIELD_H

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Engine
{

constexpr int WAVE_SIZE = 128;				///< texels along the edge of a tile
constexpr int WAVE_LEVELS = 8;				///< mip levels down to one texel
constexpr int WAVE_BANDS = 3;
constexpr double WAVE_PERIOD = 200.0;		///< seconds until everything repeats
constexpr float WAVE_GRAVITY = 20.0f;		///< world units per second squared: length and speed of a wave
constexpr float WAVE_VALUE_RANGE = 4.0f;	///< stored values span +-4 standard deviations

struct WaveBand
{
	float tile;								///< world units per tile
	float angle;							///< the tile's x axis in the world, radians
	float shortest, longest;				///< wavelengths, world units
	float narrow;							///< exponent of the cosine around the wind direction: larger = longer crests
	float against;							///< share of waves in all other directions
};

/// The bands, longest waves first.
extern const WaveBand WAVE_BAND[WAVE_BANDS];

/// Texels of one band with all levels / before a level within them.
constexpr std::size_t waveLevelOffset(int level)
{
	std::size_t offset = 0;
	for (int i = 0; i < level; i++)
		offset += static_cast<std::size_t>(WAVE_SIZE >> i) * static_cast<std::size_t>(WAVE_SIZE >> i);
	return offset;
}

class WaveField
{
public:
	/// wind: direction the waves run to (length 1).
	WaveField(float windX, float windY);

	/// The field at a time. Four values of 16 bits per texel, band after band, each with its levels, row by row:
	///   0, 1  slope along the world axes x and y
	///   2     sharpness of the crest: large where a wave is about to break
	///   3     height
	/// each in standard deviations of its band: value / 65535 * 2 * WAVE_VALUE_RANGE - WAVE_VALUE_RANGE.
	void compute(double seconds, std::vector<std::uint16_t> &texels);

private:
	/// One pair of waves k and -k contributes a * turn + b * conj(turn) at spectrum point k.
	struct Band
	{
		std::vector<float> aRe, aIm, bRe, bIm;
		std::vector<int> cycles;			///< oscillations per WAVE_PERIOD
		std::vector<float> slopeX, slopeY, crest, height;	///< factors with the normalization
	};
	void computeBand(const Band &band, std::uint16_t *out);

	Band m_band[WAVE_BANDS];
	int m_reversed[WAVE_SIZE];
	std::vector<float> m_twiddleRe, m_twiddleIm;
	std::vector<float> m_turnRe, m_turnIm;	///< by oscillations per period, for the time being computed
	std::vector<float> m_re[2], m_im[2], m_swapRe, m_swapIm;
	std::vector<float> m_level;

	void transform(std::vector<float> &re, std::vector<float> &im);
	void transformColumns(float *re, float *im) const;
};

}	// namespace Engine

#endif	// ENGINE_WAVEFIELD_H
