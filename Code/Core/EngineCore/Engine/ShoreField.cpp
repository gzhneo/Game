/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// ShoreField.cpp -- see ShoreField.h.
//
// The waterline is found exactly on the lines between neighbouring texel centres (where the ground crosses the water
// level); every texel then takes the nearest of these points from its neighbours in two sweeps, so distances are not
// tied to the grid. The openness is measured with sweeps in eight directions, one texel row after the other.

#include "Engine/ShoreField.h"

#include <algorithm>
#include <cmath>

namespace Engine
{

namespace
{

constexpr float NO_LEVEL = -1.0e9f;
constexpr float FAR_AWAY = 1.0e9f;
constexpr float OPEN_RANGE = 1200.0f;		///< water that reaches farther counts as endless
constexpr float OPEN_START = 0.35f;			///< mean reach (of OPEN_RANGE / 2) up to which water is a lake
constexpr float OPEN_FULL = 0.70f;
constexpr float OPEN_BLUR = 30.0f;			///< world units: the eight directions must not show as a star

struct Grid
{
	int w = 0, h = 0;
	float originX = 0.0f, originY = 0.0f, texel = 0.0f;
	float cx(int x) const { return originX + (static_cast<float>(x) + 0.5f) * texel; }
	float cy(int y) const { return originY + (static_cast<float>(y) + 0.5f) * texel; }
	std::size_t at(int x, int y) const { return static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x); }
	std::size_t count() const { return static_cast<std::size_t>(w) * static_cast<std::size_t>(h); }
};

/// Nearest point of the waterline and the water level there.
struct Seed { float x, y, level; };

float groundAt(const ShoreInput &in, float x, float y)
{
	const float gx = std::min(std::max(x / in.cell + static_cast<float>(in.border), 0.0f), static_cast<float>(in.width - 1));
	const float gy = std::min(std::max(y / in.cell + static_cast<float>(in.border), 0.0f), static_cast<float>(in.height - 1));
	const int ix = std::min(static_cast<int>(gx), in.width - 2), iy = std::min(static_cast<int>(gy), in.height - 2);
	const float fx = gx - static_cast<float>(ix), fy = gy - static_cast<float>(iy);
	const std::uint8_t *p = in.heights.data() + static_cast<std::size_t>(iy) * static_cast<std::size_t>(in.width) + ix;
	const float a = static_cast<float>(p[0]) + (static_cast<float>(p[1]) - static_cast<float>(p[0])) * fx;
	const float b = static_cast<float>(p[in.width]) + (static_cast<float>(p[in.width + 1]) - static_cast<float>(p[in.width])) * fx;
	return (a + (b - a) * fy) * in.heightScale;
}

/// Level of the area at a point: the same everywhere on lakes, on rivers that of the nearest place of the bank.
float levelAt(const ShoreArea &area, bool flat, float x, float y)
{
	if (flat) return area.points[0].level;
	float best = FAR_AWAY, level = area.points[0].level;
	for (std::size_t i = 0, n = area.points.size(); i < n; ++i) {
		const ShoreArea::Point &a = area.points[i], &b = area.points[(i + 1) % n];
		const float dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy;
		const float t = (len2 > 0.0f) ? std::min(std::max(((x - a.x) * dx + (y - a.y) * dy) / len2, 0.0f), 1.0f) : 0.0f;
		const float ex = x - a.x - t * dx, ey = y - a.y - t * dy, d2 = ex * ex + ey * ey;
		if (d2 < best) {
			best = d2;
			level = a.level + (b.level - a.level) * t;
		}
	}
	return level;
}

/// Writes the level of the area to every texel centre inside the polygon; where areas overlap the higher one counts.
void rasterize(const ShoreArea &area, const Grid &g, std::vector<float> &level)
{
	const std::size_t n = area.points.size();
	if (n < 3) return;
	float lo = area.points[0].y, hi = lo;
	bool flat = true;
	for (const ShoreArea::Point &p : area.points) {
		lo = std::min(lo, p.y);
		hi = std::max(hi, p.y);
		if (p.level != area.points[0].level) flat = false;
	}
	const int y0 = static_cast<int>(std::max(std::floor((lo - g.originY) / g.texel), 0.0f));
	const int y1 = static_cast<int>(std::min(std::ceil((hi - g.originY) / g.texel), static_cast<float>(g.h - 1)));
	std::vector<float> cross;
	for (int y = y0; y <= y1; ++y) {
		const float cy = g.cy(y);
		cross.clear();
		for (std::size_t i = 0; i < n; ++i) {
			const ShoreArea::Point &a = area.points[i], &b = area.points[(i + 1) % n];
			if ((a.y <= cy) == (b.y <= cy)) continue;
			cross.push_back(a.x + (b.x - a.x) * (cy - a.y) / (b.y - a.y));
		}
		std::sort(cross.begin(), cross.end());
		for (std::size_t i = 0; i + 1 < cross.size(); i += 2) {
			const float from = std::max(std::ceil((cross[i] - g.originX) / g.texel - 0.5f), 0.0f);
			const float to = std::min(std::floor((cross[i + 1] - g.originX) / g.texel - 0.5f), static_cast<float>(g.w - 1));
			for (int x = static_cast<int>(from); static_cast<float>(x) <= to; ++x) {
				float &l = level[g.at(x, y)];
				l = std::max(l, levelAt(area, flat, g.cx(x), cy));
			}
		}
	}
}

/// How far the water reaches from every texel against the direction (dx, dy), one of them -1 or 1, the other -1..1;
/// `open` marks texels beyond which the water goes on (the edge of the map).
void sweep(const Grid &g, const std::vector<std::uint8_t> &wet, const std::vector<std::uint8_t> &open, float dx, float dy, float range,
	std::vector<float> &reach)
{
	const bool alongX = std::fabs(dx) >= std::fabs(dy);
	const int lines = alongX ? g.w : g.h, across = alongX ? g.h : g.w;
	const int step = ((alongX ? dx : dy) > 0.0f) ? 1 : -1;
	const float shift = (alongX ? dy : dx);		// texels across per line
	const float length = std::sqrt(1.0f + shift * shift) * g.texel;
	for (int k = 0; k < lines; ++k) {
		const int line = (step > 0) ? k : lines - 1 - k;
		const int before = line - step;
		for (int c = 0; c < across; ++c) {
			const std::size_t i = alongX ? g.at(line, c) : g.at(c, line);
			if (open[i]) { reach[i] = range; continue; }
			if (!wet[i]) { reach[i] = 0.0f; continue; }
			float r = range;
			if (k > 0) {
				const float from = static_cast<float>(c) - shift;
				const float base = std::floor(from), part = from - base;
				const int c0 = static_cast<int>(base);
				const auto value = [&](int q) {
					if (q < 0 || q >= across) return range;
					return reach[alongX ? g.at(before, q) : g.at(q, before)];
				};
				r = value(c0);
				if (part > 0.0f) r += (value(c0 + 1) - r) * part;
			}
			reach[i] = std::min(r + length, range);
		}
	}
}

/// Mean over a square of 2 * radius + 1 texels, counting only wet texels; dry ones near water take their mean.
void blurWet(const Grid &g, const std::vector<std::uint8_t> &wet, int radius, std::vector<float> &value)
{
	std::vector<float> sum(g.count()), weight(g.count());
	for (std::size_t i = 0; i < g.count(); ++i) {
		weight[i] = wet[i] ? 1.0f : 0.0f;
		value[i] *= weight[i];
	}
	std::vector<float> line(static_cast<std::size_t>(std::max(g.w, g.h)));
	const auto pass = [&](std::vector<float> &data, bool rows) {
		const int lines = rows ? g.h : g.w, n = rows ? g.w : g.h;
		for (int l = 0; l < lines; ++l) {
			const auto cell = [&](int k) -> float & { return data[rows ? g.at(k, l) : g.at(l, k)]; };
			double run = 0.0;
			for (int k = 0; k < n; ++k) line[static_cast<std::size_t>(k)] = cell(k);
			for (int k = -radius; k < n; ++k) {
				if (k + radius < n) run += line[static_cast<std::size_t>(k + radius)];
				if (k - radius - 1 >= 0) run -= line[static_cast<std::size_t>(k - radius - 1)];
				if (k >= 0) cell(k) = static_cast<float>(run);
			}
		}
	};
	sum = value;
	pass(sum, true);
	pass(sum, false);
	pass(weight, true);
	pass(weight, false);
	for (std::size_t i = 0; i < g.count(); ++i) value[i] = (weight[i] > 0.5f) ? sum[i] / weight[i] : 0.0f;
}

std::uint16_t unorm(float v)
{
	return static_cast<std::uint16_t>(std::min(std::max(v, 0.0f), 1.0f) * 65535.0f + 0.5f);
}

}	// namespace

bool buildShoreField(const ShoreInput &in, ShoreField &out)
{
	out = ShoreField();
	if (in.width < 2 || in.height < 2 || in.cell <= 0.0f || in.areas.empty() ||
		in.heights.size() < static_cast<std::size_t>(in.width) * static_cast<std::size_t>(in.height))
		return false;

	Grid g;
	const int fine = (2 * std::max(in.width, in.height) <= SHORE_MAX_TEXELS) ? 2 : 1;
	g.texel = in.cell / static_cast<float>(fine);
	g.w = (in.width - 1) * fine;
	g.h = (in.height - 1) * fine;
	g.originX = g.originY = -static_cast<float>(in.border) * in.cell;
	const std::size_t count = g.count();

	std::vector<float> level(count, NO_LEVEL), ground(count);
	for (const ShoreArea &area : in.areas) rasterize(area, g, level);
	std::vector<std::uint8_t> wet(count), open(count);
	const int margin = in.border * fine;
	for (int y = 0; y < g.h; ++y) {
		for (int x = 0; x < g.w; ++x) {
			const std::size_t i = g.at(x, y);
			ground[i] = groundAt(in, g.cx(x), g.cy(y));
			wet[i] = level[i] > ground[i];
			// Areas often end at the playable part: beyond it the water is thought to go on.
			open[i] = level[i] == NO_LEVEL && (x < margin || y < margin || x >= g.w - margin || y >= g.h - margin);
		}
	}

	// Waterline between neighbours: the ground crosses the level of the wet one. An area that ends over lower ground
	// makes no shore.
	std::vector<Seed> seed(count, Seed{ FAR_AWAY, FAR_AWAY, 0.0f });
	const auto distance2 = [&](const Seed &s, int x, int y) {
		const float dx = s.x - g.cx(x), dy = s.y - g.cy(y);
		return dx * dx + dy * dy;
	};
	const auto offer = [&](int x, int y, const Seed &s) {
		Seed &own = seed[g.at(x, y)];
		if (s.x < FAR_AWAY && distance2(s, x, y) < distance2(own, x, y)) own = s;
	};
	const auto waterline = [&](int ax, int ay, int bx, int by) {
		const std::size_t a = g.at(ax, ay), b = g.at(bx, by);
		if (wet[a] == wet[b]) return;
		const float l = wet[a] ? level[a] : level[b];
		const float da = l - ground[a], db = l - ground[b];
		if ((da > 0.0f) == (db > 0.0f)) return;
		const float t = da / (da - db);
		const Seed s = { g.cx(ax) + (g.cx(bx) - g.cx(ax)) * t, g.cy(ay) + (g.cy(by) - g.cy(ay)) * t, l };
		offer(ax, ay, s);
		offer(bx, by, s);
	};
	for (int y = 0; y < g.h; ++y) {
		for (int x = 0; x < g.w; ++x) {
			if (x + 1 < g.w) waterline(x, y, x + 1, y);
			if (y + 1 < g.h) waterline(x, y, x, y + 1);
		}
	}
	const auto take = [&](int x, int y, int nx, int ny) {
		if (nx >= 0 && ny >= 0 && nx < g.w && ny < g.h) offer(x, y, seed[g.at(nx, ny)]);
	};
	for (int pass = 0; pass < 2; ++pass) {
		const int s = (pass == 0) ? 1 : -1;
		for (int k = 0; k < g.h; ++k) {
			const int y = (pass == 0) ? k : g.h - 1 - k;
			for (int j = 0; j < g.w; ++j) {
				const int x = (pass == 0) ? j : g.w - 1 - j;
				take(x, y, x - s, y);
				take(x, y, x, y - s);
				take(x, y, x - s, y - s);
				take(x, y, x + s, y - s);
			}
			for (int j = 0; j < g.w; ++j) {
				const int x = (pass == 0) ? g.w - 1 - j : j;
				take(x, y, x + s, y);
			}
		}
	}

	std::vector<float> reach(count), openness(count, 0.0f);
	static const float directions[8][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 }, { 1, 1 }, { 1, -1 }, { -1, 1 }, { -1, -1 } };
	for (const float *d : directions) {
		sweep(g, wet, open, d[0], d[1], OPEN_RANGE, reach);
		for (std::size_t i = 0; i < count; ++i) openness[i] += reach[i] * (2.0f / (8.0f * OPEN_RANGE));
	}
	blurWet(g, wet, std::max(1, static_cast<int>(OPEN_BLUR / g.texel)), openness);
	const float windMost = std::max(std::max(std::fabs(in.windX), std::fabs(in.windY)), 1.0e-6f);
	sweep(g, wet, open, in.windX / windMost, in.windY / windMost, SHORE_LEE_RANGE, reach);

	out.width = g.w;
	out.height = g.h;
	out.originX = g.originX;
	out.originY = g.originY;
	out.texel = g.texel;
	out.texels.resize(count * 4);
	for (int y = 0; y < g.h; ++y) {
		for (int x = 0; x < g.w; ++x) {
			const std::size_t i = g.at(x, y);
			const Seed &s = seed[i];
			const bool shore = s.x < FAR_AWAY;
			const float d = shore ? std::sqrt(distance2(s, x, y)) : SHORE_RANGE;
			// Low ground without water of its own (beyond the edge of an area) is no land either.
			const bool water = wet[i] || (level[i] == NO_LEVEL && shore && ground[i] < s.level);
			const float share = std::min(std::max((openness[i] - OPEN_START) / (OPEN_FULL - OPEN_START), 0.0f), 1.0f);
			std::uint16_t *t = out.texels.data() + i * 4;
			t[0] = unorm(((water ? d : -d) + SHORE_RANGE) / (2.0f * SHORE_RANGE));
			t[1] = unorm(share * share * (3.0f - 2.0f * share));
			t[2] = unorm(reach[i] / SHORE_LEE_RANGE);
			t[3] = unorm((wet[i] ? level[i] : (shore ? s.level : 0.0f)) / SHORE_LEVEL_RANGE);
		}
	}
	return true;
}

}	// namespace Engine
