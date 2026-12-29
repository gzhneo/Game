/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
**	Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// rtclassify.cpp -- see rtclassify.h.

#include "rtclassify.h"
#include <math.h>
#include <unordered_map>
#include <vector>

RtReason Rt_Classify(const RtCasterTraits& t)
{
	if (t.trees) return RT_REASON_TREES;
	if (t.skin_count > 0) return RT_REASON_SKIN;
	if (t.alpha_test) return RT_REASON_ALPHA;
	if (!t.triangle_list) return RT_REASON_TOPOLOGY;
	if (!t.position_ok || t.count < 3 || t.vb_stride < 12 || Rt_Vertex_Count(t) < 3) return RT_REASON_LAYOUT;
	if (t.indexed && t.base_vertex < 0) return RT_REASON_LAYOUT;
	// A copied range or a rewritten buffer changes from frame to frame: no cache entry, a structure for one frame.
	if (!t.indexed || t.dynamic_buffers || t.preserved) return RT_REASON_DYNAMIC;
	return t.ground ? RT_REASON_GROUND : RT_REASON_RIGID;
}

RtReason Rt_Classify_Cutout(const RtCasterTraits& t)
{
	const RtReason reason = Rt_Classify(t);
	if ((reason != RT_REASON_ALPHA && reason != RT_REASON_TREES) || t.ground) return reason;
	RtCasterTraits solid = t;
	solid.alpha_test = false;
	solid.trees = false;
	return Rt_Classify(solid);
}

unsigned Rt_Vertex_Count(const RtCasterTraits& t)
{
	if (!t.indexed) return (t.count >= 3) ? t.count - t.count % 3 : 0;
	if (t.vb_stride == 0 || t.base_vertex < 0 || t.vb_offset > t.vb_bytes) return 0;
	const unsigned available = (t.vb_bytes - t.vb_offset) / t.vb_stride;
	const unsigned base = static_cast<unsigned>(t.base_vertex);
	return (available > base && available - base >= 3) ? available - base : 0;
}

unsigned Rt_Instance_Mask(const RtCasterTraits& t)
{
	return t.rock ? RT_MASK_ROCK : (t.ground ? RT_MASK_GROUND : RT_MASK_OBJECTS);
}

unsigned Rt_Ray_Count(unsigned requested)
{
	return (requested > RT_MAX_RAYS) ? static_cast<unsigned>(RT_MAX_RAYS) : requested;
}

float Rt_Cone_Radius(float penumbra_per_distance, float scale)
{
	if (!(penumbra_per_distance > 0.0f) || !(scale > 0.0f)) return 0.0f;
	return 0.5f * penumbra_per_distance * scale;
}

void Rt_Cone_Basis(const float (&axis)[3], float radius, float (&u)[3], float (&v)[3])
{
	// The cross product with the coordinate axis the direction is least aligned with is well conditioned.
	const float ax = fabsf(axis[0]), ay = fabsf(axis[1]), az = fabsf(axis[2]);
	float helper[3] = { 0.0f, 0.0f, 0.0f };
	if (ax <= ay && ax <= az) helper[0] = 1.0f;
	else if (ay <= az) helper[1] = 1.0f;
	else helper[2] = 1.0f;
	float a[3] = { axis[1] * helper[2] - axis[2] * helper[1], axis[2] * helper[0] - axis[0] * helper[2], axis[0] * helper[1] - axis[1] * helper[0] };
	const float length = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
	const float scale = (length > 0.0f) ? radius / length : 0.0f;
	for (int i = 0; i < 3; ++i) u[i] = a[i] * scale;
	const float axis_length = sqrtf(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
	const float axis_scale = (axis_length > 0.0f) ? 1.0f / axis_length : 0.0f;
	// v = axis x u: perpendicular to both, as long as u for a unit axis.
	v[0] = (axis[1] * u[2] - axis[2] * u[1]) * axis_scale;
	v[1] = (axis[2] * u[0] - axis[0] * u[2]) * axis_scale;
	v[2] = (axis[0] * u[1] - axis[1] * u[0]) * axis_scale;
}

void Rt_Cone_Points(unsigned count, float (&points)[RT_MAX_RAYS][2])
{
	for (unsigned i = 0; i < RT_MAX_RAYS; ++i) points[i][0] = points[i][1] = 0.0f;
	if (count > RT_MAX_RAYS) count = RT_MAX_RAYS;
	if (count <= 1) return;
	const float golden_angle = 2.39996323f;
	for (unsigned i = 0; i < count; ++i) {
		const float radius = sqrtf((static_cast<float>(i) + 0.5f) / static_cast<float>(count));
		const float angle = static_cast<float>(i) * golden_angle;
		points[i][0] = cosf(angle) * radius;
		points[i][1] = sinf(angle) * radius;
	}
}

unsigned Rt_Choose_Lights(const RtLightRank* lights, unsigned count, unsigned limit, const RtLightRank* previous, unsigned previous_count,
						  bool* chosen)
{
	const float KEEP = 1.5f;			// weight of a light that had a shadow
	const float SAME = 0.25f;			// share of the radius a light may have moved since
	std::vector<float> score(count);
	for (unsigned i = 0; i < count; ++i) {
		const RtLightRank& l = lights[i];
		chosen[i] = false;
		score[i] = l.score;
		const float reach = l.radius * SAME;
		for (unsigned k = 0; k < previous_count; ++k) {
			const float dx = l.x - previous[k].x, dy = l.y - previous[k].y, dz = l.z - previous[k].z;
			if (dx * dx + dy * dy + dz * dz <= reach * reach) {
				score[i] *= KEEP;
				break;
			}
		}
	}
	unsigned taken = 0;
	while (taken < limit) {
		unsigned best = count;
		for (unsigned i = 0; i < count; ++i)
			if (!chosen[i] && (best == count || score[i] > score[best])) best = i;
		if (best == count) break;
		chosen[best] = true;
		++taken;
	}
	return taken;
}

bool Rt_Budget_Take(unsigned& used, unsigned limit, unsigned triangles)
{
	if (used > limit || triangles > limit - used) return false;
	used += triangles;
	return true;
}

const char* Rt_Reason_Name(RtReason reason)
{
	static const char* const names[RT_REASON_COUNT] = {
		"rigid", "ground", "dynamic", "topology", "alpha", "trees", "skin", "layout", "budget", "failed", "tile" };
	return (static_cast<unsigned>(reason) < static_cast<unsigned>(RT_REASON_COUNT)) ? names[reason] : "?";
}

bool Rt_Key_Equal(const RtKey& a, const RtKey& b)
{
	return a.vb == b.vb && a.ib == b.ib && a.vb_offset == b.vb_offset && a.vb_stride == b.vb_stride && a.start == b.start &&
		   a.count == b.count && a.base_vertex == b.base_vertex;
}

void Rt_Transform_From_Row_Matrix(const float (&m)[4][4], float (&out)[3][4])
{
	// v' = v * M (row vector): v'_j = sum_i v_i * M[i][j] + M[3][j]. The 3x4 matrix of column vectors holds row j of the
	// result in out[j]: its columns are the rows of M, and the translation is the fourth row.
	for (int j = 0; j < 3; ++j) {
		for (int i = 0; i < 3; ++i) out[j][i] = m[i][j];
		out[j][3] = m[3][j];
	}
}

// ==================================================================================================
// Cache
// ==================================================================================================

namespace {

struct CacheEntry
{
	RtKey		key;
	void*		handle;
	unsigned	last_frame;
};

size_t Key_Hash(const RtKey& k)
{
	size_t h = reinterpret_cast<size_t>(k.vb) * 0x9E3779B97F4A7C15ull;
	const size_t parts[] = { reinterpret_cast<size_t>(k.ib), k.vb_offset, k.vb_stride, k.start, k.count, static_cast<size_t>(static_cast<unsigned>(k.base_vertex)) };
	for (size_t p : parts) h = (h ^ (p + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2))) * 0xFF51AFD7ED558CCDull;
	return h;
}

}  // namespace

struct RtBlasCache::Impl
{
	std::unordered_multimap<size_t, CacheEntry>	entries;
	std::unordered_map<const void*, unsigned>	buffer_entries;		///< entries built from each buffer

	void Count(const RtKey& key, int delta)
	{
		const void* buffers[2] = { key.vb, key.ib };
		for (unsigned i = 0; i < 2; ++i) {
			if (!buffers[i] || (i == 1 && key.ib == key.vb)) continue;
			unsigned& n = buffer_entries[buffers[i]];
			n = static_cast<unsigned>(static_cast<int>(n) + delta);
			if (n == 0) buffer_entries.erase(buffers[i]);
		}
	}
};

RtBlasCache::RtBlasCache(unsigned max_entries, unsigned max_idle, ReleaseFunction release, void* user)
	: m_impl(new Impl), m_max_entries(max_entries), m_max_idle(max_idle), m_release(release), m_user(user)
{
}

RtBlasCache::~RtBlasCache()
{
	Clear();
	delete m_impl;
}

void* RtBlasCache::Find(const RtKey& key, unsigned frame)
{
	auto range = m_impl->entries.equal_range(Key_Hash(key));
	for (auto it = range.first; it != range.second; ++it) {
		if (Rt_Key_Equal(it->second.key, key)) {
			it->second.last_frame = frame;
			return it->second.handle;
		}
	}
	return nullptr;
}

bool RtBlasCache::Add(const RtKey& key, void* handle, unsigned frame)
{
	if (!handle) return false;
	if (m_impl->entries.size() >= m_max_entries) {
		// The entry unused for longest; frame - last_frame is the idle time (unsigned wrap-around is fine).
		auto oldest = m_impl->entries.end();
		unsigned oldest_idle = 0;
		for (auto it = m_impl->entries.begin(); it != m_impl->entries.end(); ++it) {
			const unsigned idle = frame - it->second.last_frame;
			if (idle > 0 && (oldest == m_impl->entries.end() || idle > oldest_idle)) {
				oldest = it;
				oldest_idle = idle;
			}
		}
		if (oldest == m_impl->entries.end()) return false;
		m_impl->Count(oldest->second.key, -1);
		m_release(m_user, oldest->second.handle);
		m_impl->entries.erase(oldest);
	}
	CacheEntry e = { key, handle, frame };
	m_impl->entries.emplace(Key_Hash(key), e);
	m_impl->Count(key, +1);
	return true;
}

void RtBlasCache::Buffer_Written(const void* buffer)
{
	if (!buffer || m_impl->buffer_entries.find(buffer) == m_impl->buffer_entries.end()) return;
	for (auto it = m_impl->entries.begin(); it != m_impl->entries.end();) {
		if (it->second.key.vb == buffer || it->second.key.ib == buffer) {
			m_impl->Count(it->second.key, -1);
			m_release(m_user, it->second.handle);
			it = m_impl->entries.erase(it);
		}
		else ++it;
	}
}

void RtBlasCache::Expire(unsigned frame)
{
	for (auto it = m_impl->entries.begin(); it != m_impl->entries.end();) {
		if (frame - it->second.last_frame > m_max_idle) {
			m_impl->Count(it->second.key, -1);
			m_release(m_user, it->second.handle);
			it = m_impl->entries.erase(it);
		}
		else ++it;
	}
}

void RtBlasCache::Clear()
{
	for (auto& e : m_impl->entries) m_release(m_user, e.second.handle);
	m_impl->entries.clear();
	m_impl->buffer_entries.clear();
}

unsigned RtBlasCache::Size() const
{
	return static_cast<unsigned>(m_impl->entries.size());
}

bool RtBlasCache::Uses_Buffer(const void* buffer) const
{
	return m_impl->buffer_entries.find(buffer) != m_impl->buffer_entries.end();
}

unsigned Rt_Take_Instance(unsigned& count)
{
	return (count < RT_INSTANCE_MAX) ? count++ : static_cast<unsigned>(RT_INSTANCE_MAX);
}

void Rt_Tile_Indices(unsigned short (&out)[RT_TILE_INDICES])
{
	unsigned short* ib = out;
	for (unsigned cell = 0; cell < RT_TILE_CELLS * RT_TILE_CELLS; ++cell) {
		const unsigned short i = static_cast<unsigned short>(cell * 4);
		ib[0] = i;
		ib[1] = static_cast<unsigned short>(i + 2);
		ib[2] = static_cast<unsigned short>(i + 3);
		ib[3] = i;
		ib[4] = static_cast<unsigned short>(i + 1);
		ib[5] = static_cast<unsigned short>(i + 2);
		ib += 6;
	}
}

namespace {

struct TileEntry
{
	unsigned	version;
	void*		handle;
	unsigned	last_frame;
};

unsigned long long Tile_Key(int x, int y)
{
	return (static_cast<unsigned long long>(static_cast<unsigned>(x)) << 32) | static_cast<unsigned long long>(static_cast<unsigned>(y));
}

}  // namespace

struct RtTileTable::Impl
{
	std::unordered_map<unsigned long long, TileEntry> entries;
};

RtTileTable::RtTileTable(unsigned max_idle, ReleaseFunction release, void* user)
	: m_impl(new Impl), m_max_idle(max_idle), m_release(release), m_user(user)
{
}

RtTileTable::~RtTileTable()
{
	Clear();
	delete m_impl;
}

void* RtTileTable::Find(int x, int y, unsigned version, unsigned frame)
{
	auto it = m_impl->entries.find(Tile_Key(x, y));
	if (it == m_impl->entries.end()) return nullptr;
	if (it->second.version != version) {
		m_release(m_user, it->second.handle);
		m_impl->entries.erase(it);
		return nullptr;
	}
	it->second.last_frame = frame;
	return it->second.handle;
}

void RtTileTable::Add(int x, int y, unsigned version, void* handle, unsigned frame)
{
	if (!handle) return;
	TileEntry& e = m_impl->entries[Tile_Key(x, y)];
	if (e.handle && e.handle != handle) m_release(m_user, e.handle);
	e.version = version;
	e.handle = handle;
	e.last_frame = frame;
}

void RtTileTable::Expire(unsigned frame)
{
	for (auto it = m_impl->entries.begin(); it != m_impl->entries.end();) {
		if (frame - it->second.last_frame > m_max_idle) {
			m_release(m_user, it->second.handle);
			it = m_impl->entries.erase(it);
		}
		else ++it;
	}
}

void RtTileTable::Clear()
{
	for (auto& e : m_impl->entries) m_release(m_user, e.second.handle);
	m_impl->entries.clear();
}

unsigned RtTileTable::Size() const
{
	return static_cast<unsigned>(m_impl->entries.size());
}
