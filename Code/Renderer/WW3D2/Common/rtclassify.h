/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
**	Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// rtclassify.h -- the parts of ray traced shadows that need no device: which shadow casters go into the ray traced
// scene, the key and the cache of their bottom-level structures, and the matrix conversion for the instances.

#pragma once

/// Which class a caster belongs to: the first three go into the ray traced scene, the others stay in the shadow map.
enum RtReason
{
	RT_REASON_RIGID = 0,		///< indexed triangle list of an unchanging buffer without alpha test; structure kept in the cache
	RT_REASON_GROUND,			///< the same for terrain (own instance mask)
	RT_REASON_DYNAMIC,			///< buffer rewritten from frame to frame, copied range, draw without index buffer; structure of one frame
	RT_REASON_TOPOLOGY,			///< strips and fans
	RT_REASON_ALPHA,			///< alpha test (fences, leaves)
	RT_REASON_TREES,			///< wind sway in the vertex shader
	RT_REASON_SKIN,				///< GPU skinning
	RT_REASON_LAYOUT,			///< no float3 position at the start of the vertex, or a range the structure cannot use
	RT_REASON_BUDGET,			///< dynamic, but the frame's structures are full (RT_FRAME_TRIANGLES)
	RT_REASON_FAILED,			///< the structure could not be built
	RT_REASON_TILE,				///< a draw of the terrain, replaced by the map's tiles in the scene (left out of the shadow map)
	RT_REASON_COUNT
};

/// Instance masks of the ray traced scene: the mask shader asks for objects and terrain separately. The rock mantle counts as
/// terrain there. Cutouts (trees, fences: the texture's alpha decides about a hit) are for reflections only, the shadow map
/// keeps drawing their shadows. The shaders name the bits by number.
enum { RT_MASK_OBJECTS = 1, RT_MASK_GROUND = 2, RT_MASK_CUTOUTS = 4, RT_MASK_ROCK = 8 };

/// Triangles of the structures built anew in one frame (dynamic casters); beyond that they stay in the shadow map.
enum { RT_FRAME_TRIANGLES = 200000 };
/// The same for cutouts, apart from it: they must not push a shadow caster out of the scene.
enum { RT_CUTOUT_TRIANGLES = 100000 };

/// What the classification knows about a recorded caster.
struct RtCasterTraits
{
	bool		indexed;
	bool		triangle_list;
	bool		ground;
	bool		rock;				///< the rock mantle
	bool		alpha_test;
	bool		trees;
	bool		dynamic_buffers;	///< vertex or index buffer is dynamic
	bool		preserved;			///< the record points to a copy of the buffer
	bool		position_ok;		///< stream 0 starts with the float3 position
	unsigned	skin_count;
	unsigned	count;				///< indices, or vertices without index buffer
	unsigned	vb_stride;
	unsigned	vb_bytes;			///< size of the vertex buffer
	unsigned	vb_offset;
	int			base_vertex;
};

/// The class of the caster (RT_REASON_RIGID, _GROUND and _DYNAMIC: traced; otherwise the first reason that keeps it in the shadow map).
RtReason Rt_Classify(const RtCasterTraits& traits);

/// For reflections: the class of a tree or an alpha tested object if the alpha is tested along the ray (RT_REASON_RIGID and
/// _DYNAMIC: traced as a cutout). Everything else, and alpha tested ground, gets the reason of Rt_Classify.
RtReason Rt_Classify_Cutout(const RtCasterTraits& traits);

/// Vertices the structure may read, 0 if there are fewer than three: from base_vertex to the end of the buffer, or
/// the vertices of the draw itself without index buffer.
unsigned Rt_Vertex_Count(const RtCasterTraits& traits);

/// RT_MASK_ROCK for the rock mantle, RT_MASK_GROUND for terrain, otherwise RT_MASK_OBJECTS.
unsigned Rt_Instance_Mask(const RtCasterTraits& traits);

/// Takes the triangles from the budget of a frame (used: triangles taken so far); false and nothing taken if they do not fit.
bool Rt_Budget_Take(unsigned& used, unsigned limit, unsigned triangles);

const char* Rt_Reason_Name(RtReason reason);

/// Identity of the geometry a bottom-level structure was built from.
struct RtKey
{
	const void*	vb;
	const void*	ib;
	unsigned	vb_offset;
	unsigned	vb_stride;
	unsigned	start;
	unsigned	count;
	int			base_vertex;
};

bool Rt_Key_Equal(const RtKey& a, const RtKey& b);

/// World matrix in the engine's row-vector layout (v * M, translation in the fourth row) to the 3x4 matrix for
/// column vectors that acceleration structures take.
void Rt_Transform_From_Row_Matrix(const float (&row_major)[4][4], float (&out)[3][4]);

/// Most rays per pixel (rtshadows=n). The mask shader takes the points of its cone from a fixed array of this size.
enum { RT_MAX_RAYS = 8 };

/// The setting as a number of rays: 0 stays 0 (off), anything above RT_MAX_RAYS becomes RT_MAX_RAYS.
unsigned Rt_Ray_Count(unsigned requested);

/// Radius of the cone around the direction to the sun, as the tangent of its angle. The penumbra of a caster at some distance
/// is as wide as that distance times penumbra_per_distance (times scale): the cone spans exactly that width.
float Rt_Cone_Radius(float penumbra_per_distance, float scale);

/// Two directions perpendicular to the unit vector axis and to each other, both of length radius: a ray's direction is
/// normalize(axis + x * u + y * v) for a point (x, y) of the unit disk.
void Rt_Cone_Basis(const float (&axis)[3], float radius, float (&u)[3], float (&v)[3]);

/// count points in the unit disk (golden angle spiral, equal area per point; count 1 is the center). The mask shader turns
/// them by an angle per pixel, so the points of neighboring pixels differ and a blur averages them.
void Rt_Cone_Points(unsigned count, float (&points)[RT_MAX_RAYS][2]);

/// A dynamic light as the choice of the shadowed ones sees it: world position, radius and strength.
struct RtLightRank
{
	float	x, y, z, radius;
	float	score;
};

/// Picks the limit strongest lights for ray traced shadows (chosen[i], count entries) and returns how many. A light near one
/// of the previous frame's choice counts half as much again, so lights of similar strength do not take turns.
unsigned Rt_Choose_Lights(const RtLightRank* lights, unsigned count, unsigned limit, const RtLightRank* previous, unsigned previous_count,
						  bool* chosen);

/// Tiles of the terrain in the ray traced scene: a square of RT_TILE_CELLS cells fixed to the map, drawn as the terrain draws a
/// cell: four vertices per cell (so that the diagonal can run either way), cells row by row, two triangles each.
enum { RT_TILE_CELLS = 32, RT_TILE_VERTICES = RT_TILE_CELLS * RT_TILE_CELLS * 4, RT_TILE_INDICES = RT_TILE_CELLS * RT_TILE_CELLS * 6 };

/// Most tiles of one scene pass; beyond that the terrain draws go into the scene as they are.
enum { RT_TILE_MAX = 512 };

/// Entries of the instance list of the ray traced scene: every tile and every recorded caster (8192, checked where the
/// list is allocated).
enum { RT_INSTANCE_MAX = 8192 + RT_TILE_MAX };

/// The next free entry of the instance list, or RT_INSTANCE_MAX if it is full (count stays). The caller leaves the caster
/// out then, and its shadow stays in the shadow map.
unsigned Rt_Take_Instance(unsigned& count);

/// The indices of one tile: the triangles (0, 2, 3) and (0, 1, 2) of every cell's four vertices, the index buffer the terrain draws with.
void Rt_Tile_Indices(unsigned short (&out)[RT_TILE_INDICES]);

/// The vertex buffers of the tiles, by position on the map. A tile is valid for one version; asking with another one drops
/// the old handle. The table only stores the handles; release is called with a handle that leaves it (replaced, expired,
/// dropped or cleared). Entries live for the frames since their last use, at most max_idle.
class RtTileTable
{
public:
	typedef void (*ReleaseFunction)(void* user, void* handle);

	RtTileTable(unsigned max_idle, ReleaseFunction release, void* user);
	~RtTileTable();

	/// The handle of the tile at (x, y) if it was stored with this version (marked as used in this frame); a stored handle of
	/// another version is released and nullptr returned.
	void*	Find(int x, int y, unsigned version, unsigned frame);
	/// Stores a handle (the table owns it from now on); a handle already stored for the position is released.
	void	Add(int x, int y, unsigned version, void* handle, unsigned frame);
	/// Entries not used for more than max_idle frames go.
	void	Expire(unsigned frame);
	void	Clear();
	unsigned Size() const;

private:
	struct Impl;
	Impl*			m_impl;
	unsigned		m_max_idle;
	ReleaseFunction	m_release;
	void*			m_user;

	RtTileTable(const RtTileTable&);
	RtTileTable& operator=(const RtTileTable&);
};

/// Cache of bottom-level structures. The cache only stores the handles; release is called with a handle that leaves it
/// (evicted, expired, invalidated or cleared). Entries live for the frames since their last use, at most max_idle.
class RtBlasCache
{
public:
	typedef void (*ReleaseFunction)(void* user, void* handle);

	RtBlasCache(unsigned max_entries, unsigned max_idle, ReleaseFunction release, void* user);
	~RtBlasCache();

	/// The handle for the key, or nullptr; marks the entry as used in this frame.
	void*	Find(const RtKey& key, unsigned frame);
	/// Stores a handle (the cache owns it from now on). When the cache is full, the entry unused for longest goes, but never
	/// one used in this frame; false (the handle is not taken) if there is none.
	bool	Add(const RtKey& key, void* handle, unsigned frame);
	/// The buffer was written or released: every entry built from it goes.
	void	Buffer_Written(const void* buffer);
	/// Entries not used for more than max_idle frames go.
	void	Expire(unsigned frame);
	void	Clear();
	unsigned Size() const;
	bool	Uses_Buffer(const void* buffer) const;

private:
	struct Impl;
	Impl*			m_impl;
	unsigned		m_max_entries;
	unsigned		m_max_idle;
	ReleaseFunction	m_release;
	void*			m_user;

	RtBlasCache(const RtBlasCache&);
	RtBlasCache& operator=(const RtBlasCache&);
};
