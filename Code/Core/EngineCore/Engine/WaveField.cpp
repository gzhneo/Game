/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// WaveField.cpp -- see WaveField.h.
//
// The spectrum of each band is fixed at the start; a time only turns its phases, then an inverse Fourier transform gives
// the surface. Two real fields share one complex transform (slopes; crest and height). The transform works on whole
// rows, so its inner loops run over consecutive floats and the compiler can vectorize them.

#include "Engine/WaveField.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Engine
{

const WaveBand WAVE_BAND[WAVE_BANDS] =
{
	{ 389.0f, 0.0f, 13.0f, 52.0f, 14.0f, 0.0f },
	{ 97.0f, 0.51f, 3.1f, 13.0f, 7.0f, 0.01f },
	{ 31.0f, -0.29f, 0.6f, 3.1f, 3.0f, 0.05f },
};

namespace
{

constexpr int N = WAVE_SIZE;
constexpr std::size_t CELLS = static_cast<std::size_t>(N) * static_cast<std::size_t>(N);
constexpr double TWO_PI = 6.283185307179586;

/// The same numbers on every machine (the standard library's distributions differ between compilers).
class Random
{
public:
	double uniform()
	{
		m_state = m_state * 6364136223846793005ull + 1442695040888963407ull;
		return (static_cast<double>(m_state >> 33) + 0.5) / 2147483648.0;
	}
	void normalPair(double &a, double &b)
	{
		const double r = std::sqrt(-2.0 * std::log(uniform())), phi = TWO_PI * uniform();
		a = r * std::cos(phi);
		b = r * std::sin(phi);
	}
private:
	unsigned long long m_state = 0x5bd1e995u;
};

int waveNumber(int index) { return index < N / 2 ? index : index - N; }
/// Spectrum layout: rows are the wave number along x, columns that along y (see transform).
std::size_t cell(int ix, int iy) { return static_cast<std::size_t>(ix) * static_cast<std::size_t>(N) + static_cast<std::size_t>(iy); }

}	// namespace

WaveField::WaveField(float windX, float windY)
{
	int bits = 0;
	while ((1 << bits) < N)
		bits++;
	for (int i = 0; i < N; i++)
	{
		int r = 0;
		for (int b = 0; b < bits; b++)
			if (i & (1 << b))
				r |= 1 << (bits - 1 - b);
		m_reversed[i] = r;
	}
	m_twiddleRe.resize(N / 2);
	m_twiddleIm.resize(N / 2);
	for (int i = 0; i < N / 2; i++)
	{
		m_twiddleRe[static_cast<std::size_t>(i)] = static_cast<float>(std::cos(TWO_PI * i / N));
		m_twiddleIm[static_cast<std::size_t>(i)] = static_cast<float>(std::sin(TWO_PI * i / N));
	}

	Random random;
	int mostCycles = 0;
	std::vector<double> re(CELLS), im(CELLS);
	for (int n = 0; n < WAVE_BANDS; n++)
	{
		const WaveBand &shape = WAVE_BAND[n];
		Band &band = m_band[n];
		const double c = std::cos(static_cast<double>(shape.angle)), s = std::sin(static_cast<double>(shape.angle));
		const double wx = c * windX + s * windY, wy = c * windY - s * windX;		// the wind in the tile's frame
		std::fill(re.begin(), re.end(), 0.0);
		std::fill(im.begin(), im.end(), 0.0);
		double slopes = 0.0, crests = 0.0, heights = 0.0;
		for (int ix = 0; ix < N; ix++)
			for (int iy = 0; iy < N; iy++)
			{
				double a, b;
				random.normalPair(a, b);		// always drawn: the bands do not depend on each other's limits
				const int nx = waveNumber(ix), ny = waveNumber(iy);
				if (nx == -N / 2 || ny == -N / 2 || (nx == 0 && ny == 0))
					continue;
				const double k = TWO_PI * std::sqrt(static_cast<double>(nx * nx + ny * ny)) / shape.tile;
				const double length = TWO_PI / k;
				if (length < shape.shortest || length > shape.longest)
					continue;
				const double along = (nx * wx + ny * wy) * TWO_PI / shape.tile / k;
				const double toward = shape.against + (1.0 - shape.against) * (along > 0.0 ? std::pow(along, static_cast<double>(shape.narrow)) : 0.0);
				// the same slope in every octave of wavelengths (wind sea behind its peak)
				const double amplitude = std::sqrt(toward) / (k * k);
				re[cell(ix, iy)] = a * amplitude;
				im[cell(ix, iy)] = b * amplitude;
				const double power = 2.0 * (a * a + b * b) * amplitude * amplitude;
				heights += power;
				slopes += power * k * k;
				crests += power * k * k;
			}
		// slopes: standard deviation of the length of the slope vector; crest: sum of |k| * h has the same power
		const double slopeUnit = 1.0 / std::sqrt(slopes), crestUnit = 1.0 / std::sqrt(crests), heightUnit = 1.0 / std::sqrt(heights);
		band.aRe.resize(CELLS); band.aIm.resize(CELLS); band.bRe.resize(CELLS); band.bIm.resize(CELLS);
		band.cycles.resize(CELLS);
		band.slopeX.resize(CELLS); band.slopeY.resize(CELLS); band.crest.resize(CELLS); band.height.resize(CELLS);
		for (int ix = 0; ix < N; ix++)
			for (int iy = 0; iy < N; iy++)
			{
				const std::size_t at = cell(ix, iy), mirror = cell((N - ix) % N, (N - iy) % N);
				band.aRe[at] = static_cast<float>(re[at]);
				band.aIm[at] = static_cast<float>(im[at]);
				band.bRe[at] = static_cast<float>(re[mirror]);
				band.bIm[at] = static_cast<float>(-im[mirror]);
				const double kx = TWO_PI * waveNumber(ix) / shape.tile, ky = TWO_PI * waveNumber(iy) / shape.tile;
				const double k = std::sqrt(kx * kx + ky * ky);
				const bool used = re[at] != 0.0 || im[at] != 0.0 || re[mirror] != 0.0 || im[mirror] != 0.0;
				// Deep water: a wave of length L runs with sqrt(g * L / 2 pi). Rounded to whole oscillations per period.
				const int cycles = used ? static_cast<int>(std::lround(std::sqrt(static_cast<double>(WAVE_GRAVITY) * k) * WAVE_PERIOD / TWO_PI)) : 0;
				band.cycles[at] = cycles;
				mostCycles = std::max(mostCycles, cycles);
				band.slopeX[at] = static_cast<float>((c * kx - s * ky) * slopeUnit);
				band.slopeY[at] = static_cast<float>((s * kx + c * ky) * slopeUnit);
				band.crest[at] = static_cast<float>(k * crestUnit);
				band.height[at] = static_cast<float>(heightUnit);
			}
	}
	m_turnRe.resize(static_cast<std::size_t>(mostCycles) + 1);
	m_turnIm.resize(static_cast<std::size_t>(mostCycles) + 1);
	for (int i = 0; i < 2; i++)
	{
		m_re[i].resize(CELLS);
		m_im[i].resize(CELLS);
	}
	m_swapRe.resize(CELLS);
	m_swapIm.resize(CELLS);
	m_level.resize(CELLS * 4);
}

void WaveField::compute(double seconds, std::vector<std::uint16_t> &texels)
{
	const std::size_t perBand = waveLevelOffset(WAVE_LEVELS) * 4;
	texels.resize(perBand * WAVE_BANDS);
	const double turn = std::fmod(seconds, WAVE_PERIOD) / WAVE_PERIOD;
	for (std::size_t i = 0; i < m_turnRe.size(); i++)
	{
		const double turns = turn * static_cast<double>(i);
		const double phase = -TWO_PI * (turns - std::floor(turns));		// wave exp(i (k x - w t)) runs along k
		m_turnRe[i] = static_cast<float>(std::cos(phase));
		m_turnIm[i] = static_cast<float>(std::sin(phase));
	}
	for (int n = 0; n < WAVE_BANDS; n++)
		computeBand(m_band[n], texels.data() + perBand * static_cast<std::size_t>(n));
}

void WaveField::computeBand(const Band &band, std::uint16_t *out)
{
	for (int ix = 0; ix < N; ix++)
	{
		const std::size_t to = cell(m_reversed[ix], 0), from = cell(ix, 0);
		for (std::size_t i = 0; i < static_cast<std::size_t>(N); i++)
		{
			const std::size_t at = from + i;
			const std::size_t cycles = static_cast<std::size_t>(band.cycles[at]);
			const float tr = m_turnRe[cycles], ti = m_turnIm[cycles];
			const float hr = band.aRe[at] * tr - band.aIm[at] * ti + band.bRe[at] * tr + band.bIm[at] * ti;
			const float hi = band.aRe[at] * ti + band.aIm[at] * tr - band.bRe[at] * ti + band.bIm[at] * tr;
			// slope x + i * slope y, each i * k * h; crest + i * height
			m_re[0][to + i] = -band.slopeX[at] * hi - band.slopeY[at] * hr;
			m_im[0][to + i] = band.slopeX[at] * hr - band.slopeY[at] * hi;
			m_re[1][to + i] = band.crest[at] * hr - band.height[at] * hi;
			m_im[1][to + i] = band.crest[at] * hi + band.height[at] * hr;
		}
	}
	transform(m_re[0], m_im[0]);
	transform(m_re[1], m_im[1]);

	const auto store = [](float value)
	{
		const float v = value * (0.5f / WAVE_VALUE_RANGE) + 0.5f;
		return static_cast<std::uint16_t>(std::min(std::max(v, 0.0f), 1.0f) * 65535.0f + 0.5f);
	};
	float *level = m_level.data();
	for (std::size_t i = 0; i < CELLS; i++)
	{
		level[i * 4] = m_re[0][i];
		level[i * 4 + 1] = m_im[0][i];
		level[i * 4 + 2] = m_re[1][i];
		level[i * 4 + 3] = m_im[1][i];
	}
	for (std::size_t size = static_cast<std::size_t>(N); ; size /= 2)
	{
		const std::size_t values = size * size * 4;
		for (std::size_t i = 0; i < values; i++)
			out[i] = store(level[i]);
		out += values;
		if (size == 1)
			break;
		// The mean of four texels, in place: written behind what is still to be read.
		for (std::size_t y = 0; y < size / 2; y++)
			for (std::size_t x = 0; x < size / 2; x++)
				for (std::size_t c = 0; c < 4; c++)
				{
					const float *p = level + (y * 2 * size + x * 2) * 4 + c;
					level[(y * (size / 2) + x) * 4 + c] = (p[0] + p[4] + p[size * 4] + p[size * 4 + 4]) * 0.25f;
				}
	}
}

/// Inverse transform. In: rows by wave number along x (already in bit reversed order), columns along y. Out: rows along y.
void WaveField::transform(std::vector<float> &re, std::vector<float> &im)
{
	transformColumns(re.data(), im.data());
	for (int y = 0; y < N; y++)
	{
		float *toRe = m_swapRe.data() + cell(m_reversed[y], 0), *toIm = m_swapIm.data() + cell(m_reversed[y], 0);
		for (int x = 0; x < N; x++)
		{
			toRe[x] = re[cell(x, y)];
			toIm[x] = im[cell(x, y)];
		}
	}
	transformColumns(m_swapRe.data(), m_swapIm.data());
	std::swap(re, m_swapRe);
	std::swap(im, m_swapIm);
}

/// Along the columns, all columns at once; the rows come in bit reversed order.
void WaveField::transformColumns(float *re, float *im) const
{
	for (int half = 1; half < N; half *= 2)
		for (int start = 0; start < N; start += half * 2)
			for (int i = 0; i < half; i++)
			{
				const std::size_t t = static_cast<std::size_t>(i * (N / (half * 2)));
				const float wr = m_twiddleRe[t], wi = m_twiddleIm[t];
				float *aRe = re + cell(start + i, 0), *aIm = im + cell(start + i, 0);
				float *bRe = re + cell(start + i + half, 0), *bIm = im + cell(start + i + half, 0);
				for (int x = 0; x < N; x++)
				{
					const float pr = bRe[x] * wr - bIm[x] * wi, pi = bRe[x] * wi + bIm[x] * wr;
					bRe[x] = aRe[x] - pr;
					bIm[x] = aIm[x] - pi;
					aRe[x] += pr;
					aIm[x] += pi;
				}
			}
}

}	// namespace Engine
