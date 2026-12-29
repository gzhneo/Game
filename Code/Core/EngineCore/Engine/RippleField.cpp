/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// RippleField.cpp -- see RippleField.h.
//
// Vertical acceleration of deep water is -g * sqrt(-laplace) of the height. That operator is a convolution; its kernel,
// smoothed to the grid, is cut off after REACH cells (Tessendorf, "Interactive Water Surfaces").

#include "Engine/RippleField.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace Engine
{

namespace
{

constexpr int N = RIPPLE_SIZE;
constexpr float GRAVITY = 32.0f;				// world units per second squared
constexpr float DAMPING = 0.35f;				// per second
constexpr float SMOOTHING = 0.06f;				// share of the short-wave motion that is taken out per step
constexpr float FOAM_LIFE = 3.2f;				// seconds
constexpr float FOAM_SPREAD = 0.12f;
constexpr float FLAT = 1.0e-5f;					// a row below this height is flat; higher and waves would stop at its edge
constexpr float FAINT = 1.5e-3f;				// below this height nothing is seen any more
constexpr float FLAT_FOAM = 4.0e-3f;
constexpr int BORDER = 28;						// cells over which the square fades out
constexpr float HEIGHT_RANGE = 4.0f;
constexpr double KERNEL_SMOOTH = 0.15;			// more would turn the force on the shortest waves around: they would grow

std::size_t at(int x, int y)
{
	return static_cast<std::size_t>(y) * static_cast<std::size_t>(N) + static_cast<std::size_t>(x);
}

float smooth(float t)
{
	t = (std::min)((std::max)(t, 0.0f), 1.0f);
	return t * t * (3.0f - 2.0f * t);
}

/// Bessel function J0 from its integral.
double bessel0(double x)
{
	constexpr int POINTS = 48;
	double sum = 0.0;
	for (int i = 0; i < POINTS; i++)
		sum += std::cos(x * std::sin(3.14159265358979323846 * (i + 0.5) / POINTS));
	return sum / POINTS;
}

/// Share of a hull over a point: 1 inside, soft at the edge, narrow at the bow.
float hullShape(const RippleHull &hull, const RipplePose &pose, float x, float y)
{
	const float dx = x - pose.x, dy = y - pose.y;
	const float along = dx * pose.dirX + dy * pose.dirY, across = std::fabs(dy * pose.dirX - dx * pose.dirY);
	const float soft = 1.5f * RIPPLE_CELL + 0.25f * hull.halfWidth;
	const float bow = smooth((along / hull.halfLength - 0.25f) / 0.75f);
	const float width = hull.halfWidth * (1.0f - 0.75f * bow);
	return smooth((hull.halfLength + 0.5f * soft - std::fabs(along)) / soft) * smooth((width + 0.5f * soft - across) / soft);
}

RipplePose between(const RipplePose &a, const RipplePose &b, float t)
{
	RipplePose p;
	p.x = a.x + (b.x - a.x) * t;
	p.y = a.y + (b.y - a.y) * t;
	p.dirX = a.dirX + (b.dirX - a.dirX) * t;
	p.dirY = a.dirY + (b.dirY - a.dirY) * t;
	const float length = std::sqrt(p.dirX * p.dirX + p.dirY * p.dirY);
	if (length > 1.0e-3f)
	{
		p.dirX /= length;
		p.dirY /= length;
	}
	else
	{
		p.dirX = b.dirX;
		p.dirY = b.dirY;
	}
	return p;
}

std::uint16_t stored(float value)				// -1..1
{
	return static_cast<std::uint16_t>((std::min)((std::max)(value * 0.5f + 0.5f, 0.0f), 1.0f) * 65535.0f + 0.5f);
}

}	// namespace

RippleField::RippleField() : m_cellX(0), m_cellY(0), m_still(true)
{
	const std::size_t cells = static_cast<std::size_t>(N) * static_cast<std::size_t>(N);
	for (std::vector<float> *v : { &m_height, &m_before, &m_next, &m_foam, &m_foamNext })
		v->assign(cells, 0.0f);
	m_active.assign(static_cast<std::size_t>(N), 0);
	m_border.resize(static_cast<std::size_t>(N));
	for (int i = 0; i < N; i++)
		m_border[static_cast<std::size_t>(i)] = smooth(static_cast<float>((std::min)(i, N - 1 - i)) / static_cast<float>(BORDER));

	// Kernel per cell: 1 / (2 pi) * integral of q^2 exp(-KERNEL_SMOOTH q^2) J0(q r)
	constexpr double DQ = 0.02;
	double sum = 0.0;
	for (int j = 0; j <= REACH; j++)
	{
		for (int i = 0; i <= REACH; i++)
		{
			const double r = std::sqrt(static_cast<double>(i * i + j * j));
			double value = 0.0;
			for (int n = 1; n <= 400; n++)
			{
				const double q = n * DQ;
				value += q * q * std::exp(-KERNEL_SMOOTH * q * q) * bessel0(q * r);
			}
			value *= DQ / (2.0 * 3.14159265358979323846);
			m_kernel[j][i] = static_cast<float>(value);
			sum += value * (i ? 2.0 : 1.0) * (j ? 2.0 : 1.0);
		}
	}
	m_kernel[0][0] -= static_cast<float>(sum);		// level water has no force, also with the kernel cut off
}

void RippleField::clear(float x, float y)
{
	for (std::vector<float> *v : { &m_height, &m_before, &m_foam })
		std::fill(v->begin(), v->end(), 0.0f);
	std::fill(m_active.begin(), m_active.end(), static_cast<unsigned char>(0));
	m_still = true;
	m_cellX = static_cast<int>(std::floor(x / RIPPLE_CELL)) - N / 2;
	m_cellY = static_cast<int>(std::floor(y / RIPPLE_CELL)) - N / 2;
}

void RippleField::move(std::vector<float> &values, int dx, int dy) const
{
	// In the order that never overwrites a row still to be read.
	for (int n = 0; n < N; n++)
	{
		const int y = (dy >= 0) ? n : N - 1 - n;
		const int from = y + dy;
		float *row = &values[at(0, y)];
		if (from < 0 || from >= N)
		{
			std::fill(row, row + N, 0.0f);
			continue;
		}
		const float *source = &values[at(0, from)];
		if (dx >= 0)
		{
			std::copy(source + dx, source + N, row);
			std::fill(row + (N - dx), row + N, 0.0f);
		}
		else
		{
			std::copy_backward(source, source + (N + dx), row + N);
			std::fill(row, row - dx, 0.0f);
		}
	}
}

void RippleField::follow(float x, float y)
{
	const int dx = static_cast<int>(std::floor(x / RIPPLE_CELL)) - N / 2 - m_cellX;
	const int dy = static_cast<int>(std::floor(y / RIPPLE_CELL)) - N / 2 - m_cellY;
	if (m_still || std::abs(dx) >= N || std::abs(dy) >= N)
	{
		clear(x, y);
		return;
	}
	if (std::abs(dx) < 8 && std::abs(dy) < 8)
		return;
	for (std::vector<float> *v : { &m_height, &m_before, &m_foam })
		move(*v, dx, dy);
	std::fill(m_active.begin(), m_active.end(), static_cast<unsigned char>(1));	// sorted out by the next step
	m_cellX += dx;
	m_cellY += dy;
}

void RippleField::markRows(int first, int last)
{
	for (int y = (std::max)(first, 0); y <= (std::min)(last, N - 1); y++)
		m_active[static_cast<std::size_t>(y)] = 1;
	m_still = false;
}

void RippleField::hit(const RippleImpact &impact)
{
	// crater with a rim, as much water up as down
	const float cx = impact.x - originX(), cy = impact.y - originY(), reach = impact.radius * 2.6f;
	const int x0 = (std::max)(static_cast<int>((cx - reach) / RIPPLE_CELL), 0), x1 = (std::min)(static_cast<int>((cx + reach) / RIPPLE_CELL) + 1, N - 1);
	const int y0 = (std::max)(static_cast<int>((cy - reach) / RIPPLE_CELL), 0), y1 = (std::min)(static_cast<int>((cy + reach) / RIPPLE_CELL) + 1, N - 1);
	if (x0 > x1 || y0 > y1 || cx + reach < 0.0f || cy + reach < 0.0f)
		return;
	for (int y = y0; y <= y1; y++)
	{
		for (int x = x0; x <= x1; x++)
		{
			const float dx = (static_cast<float>(x) + 0.5f) * RIPPLE_CELL - cx, dy = (static_cast<float>(y) + 0.5f) * RIPPLE_CELL - cy;
			const float r = (dx * dx + dy * dy) / (impact.radius * impact.radius);
			const float h = -impact.height * (1.0f - r) * std::exp(-r);
			m_height[at(x, y)] += h;
			m_before[at(x, y)] += h;
			float &foam = m_foam[at(x, y)];
			foam = (std::max)(foam, 0.9f * std::exp(-r));
		}
	}
	markRows(y0, y1);
}

void RippleField::pushHull(const RippleHull &hull, const RipplePose &from, const RipplePose &to, float moved)
{
	const float reach = hull.halfLength + hull.halfWidth + 3.0f * RIPPLE_CELL;
	const float left = (std::min)(from.x, to.x) - reach - originX(), right = (std::max)(from.x, to.x) + reach - originX();
	const float low = (std::min)(from.y, to.y) - reach - originY(), high = (std::max)(from.y, to.y) + reach - originY();
	if (right < 0.0f || high < 0.0f || left > extent() || low > extent())
		return;
	const int x0 = (std::max)(static_cast<int>(left / RIPPLE_CELL), 0), x1 = (std::min)(static_cast<int>(right / RIPPLE_CELL) + 1, N - 1);
	const int y0 = (std::max)(static_cast<int>(low / RIPPLE_CELL), 0), y1 = (std::min)(static_cast<int>(high / RIPPLE_CELL) + 1, N - 1);
	for (int y = y0; y <= y1; y++)
	{
		for (int x = x0; x <= x1; x++)
		{
			const float wx = originX() + (static_cast<float>(x) + 0.5f) * RIPPLE_CELL, wy = originY() + (static_cast<float>(y) + 0.5f) * RIPPLE_CELL;
			const float now = hullShape(hull, to, wx, wy);
			// The water in front has to make room, behind the hull it falls into the gap.
			const float h = hull.push * (now - hullShape(hull, from, wx, wy));
			m_height[at(x, y)] += h;
			m_before[at(x, y)] += h;
			float &foam = m_foam[at(x, y)];
			foam = (std::max)(foam, now * hull.foam * moved);
		}
	}
	markRows(y0, y1);
}

void RippleField::step(const std::vector<RippleHull> &hulls, int part, int parts)
{
	for (const RippleHull &hull : hulls)
	{
		const RipplePose from = between(hull.from, hull.to, static_cast<float>(part) / static_cast<float>(parts));
		const RipplePose to = between(hull.from, hull.to, static_cast<float>(part + 1) / static_cast<float>(parts));
		const float way = std::sqrt((to.x - from.x) * (to.x - from.x) + (to.y - from.y) * (to.y - from.y));
		pushHull(hull, from, to, smooth(way / (22.0f * RIPPLE_STEP)));
	}
	if (m_still)
		return;

	const float pull = GRAVITY * RIPPLE_STEP * RIPPLE_STEP / RIPPLE_CELL;
	const float keep = 1.0f - DAMPING * RIPPLE_STEP;
	const float foamKeep = 1.0f - RIPPLE_STEP / FOAM_LIFE;
	std::vector<unsigned char> active(static_cast<std::size_t>(N), 0);
	bool still = true;
	float force[N];
	for (int y = 0; y < N; y++)
	{
		float *next = &m_next[at(0, y)], *foamNext = &m_foamNext[at(0, y)];
		bool waves = false;
		for (int n = (std::max)(y - REACH, 0); n <= (std::min)(y + REACH, N - 1) && !waves; n++)
			waves = m_active[static_cast<std::size_t>(n)] != 0;
		if (!waves || y < REACH || y >= N - REACH)
		{
			std::fill(next, next + N, 0.0f);
			std::fill(foamNext, foamNext + N, 0.0f);
			continue;
		}
		const float *height = &m_height[at(0, y)], *before = &m_before[at(0, y)], *foam = &m_foam[at(0, y)];
		std::fill(force, force + N, 0.0f);
		for (int j = 0; j <= REACH; j++)
		{
			const float *up = height - static_cast<std::ptrdiff_t>(j) * N, *down = height + static_cast<std::ptrdiff_t>(j) * N;
			for (int i = 0; i <= REACH; i++)
			{
				// each mirrored offset once
				const float k = m_kernel[j][i] * (i ? 1.0f : 0.5f) * (j ? 1.0f : 0.5f);
				for (int x = REACH; x < N - REACH; x++)
					force[x] += k * (up[x - i] + up[x + i] + down[x - i] + down[x + i]);
			}
		}
		std::fill(next, next + REACH, 0.0f);
		std::fill(next + (N - REACH), next + N, 0.0f);
		std::fill(foamNext, foamNext + REACH, 0.0f);
		std::fill(foamNext + (N - REACH), foamNext + N, 0.0f);
		const float inside = m_border[static_cast<std::size_t>(y)];
		float highest = 0.0f, densest = 0.0f;
		for (int x = REACH; x < N - REACH; x++)
		{
			const float motion = height[x] - before[x];
			const float around = 0.25f * ((height[x - 1] - before[x - 1]) + (height[x + 1] - before[x + 1])
				+ (height[x - N] - before[x - N]) + (height[x + N] - before[x + N]));
			// waves that reach the border run out there instead of coming back
			const float open = 0.85f + 0.15f * (std::min)(inside, m_border[static_cast<std::size_t>(x)]);
			next[x] = (height[x] + motion * keep + SMOOTHING * (around - motion) - pull * force[x]) * open;
			const float foamAround = 0.25f * (foam[x - 1] + foam[x + 1] + foam[x - N] + foam[x + N]);
			foamNext[x] = (foam[x] + FOAM_SPREAD * (foamAround - foam[x])) * foamKeep;
			highest = (std::max)(highest, std::fabs(next[x]));
			densest = (std::max)(densest, foamNext[x]);
		}
		if (highest < FLAT && densest < 0.1f * FLAT_FOAM)
		{
			std::fill(next, next + N, 0.0f);
			std::fill(foamNext, foamNext + N, 0.0f);
			continue;
		}
		active[static_cast<std::size_t>(y)] = 1;
		still = still && highest < FAINT && densest < FLAT_FOAM;
	}
	m_before.swap(m_height);
	m_height.swap(m_next);
	m_foam.swap(m_foamNext);
	m_active.swap(active);
	m_still = still;
}

void RippleField::write(float fraction, std::vector<std::uint16_t> &texels) const
{
	texels.resize(static_cast<std::size_t>(N) * static_cast<std::size_t>(N) * 4);
	const std::uint16_t level = stored(0.0f);
	std::vector<float> rows[3];
	for (std::vector<float> &row : rows)
		row.resize(static_cast<std::size_t>(N));
	const auto shown = [&](int y, std::vector<float> &row)
	{
		const float *height = &m_height[at(0, y)], *before = &m_before[at(0, y)];
		for (int x = 0; x < N; x++)
			row[static_cast<std::size_t>(x)] = before[x] + (height[x] - before[x]) * fraction;
	};
	shown(0, rows[0]);
	shown(0, rows[1]);
	for (int y = 0; y < N; y++)
	{
		shown((std::min)(y + 1, N - 1), rows[2]);
		std::uint16_t *out = &texels[at(0, y) * 4];
		const float inside = m_border[static_cast<std::size_t>(y)];
		for (int x = 0; x < N; x++, out += 4)
		{
			const float fade = (std::min)(inside, m_border[static_cast<std::size_t>(x)]);
			if (fade <= 0.0f)
			{
				out[0] = out[1] = out[3] = level;
				out[2] = 0;
				continue;
			}
			// not at the border: the fade is 0 there
			const std::size_t i = static_cast<std::size_t>(x);
			const float k = fade / (2.0f * RIPPLE_CELL * RIPPLE_SLOPE_RANGE);
			out[0] = stored((rows[1][i + 1] - rows[1][i - 1]) * k);
			out[1] = stored((rows[2][i] - rows[0][i]) * k);
			out[2] = static_cast<std::uint16_t>((std::min)(m_foam[at(x, y)] * fade, 1.0f) * 65535.0f + 0.5f);
			out[3] = stored(rows[1][i] * fade / HEIGHT_RANGE);
		}
		rows[0].swap(rows[1]);
		rows[1].swap(rows[2]);
	}
}

}	// namespace Engine
