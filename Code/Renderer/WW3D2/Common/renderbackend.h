/*
**	Command & Conquer Generals(tm) / Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**	Modified by GZH Neo, Copyright (C) 2026 GZH Neo
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// renderbackend.h --------------------------------------------------------------------------------
//
// The device-facing subset of the render interface.
//
// `RenderDevice` is the static facade used by game code. It holds the state cache (RenderStates,
// TextureStageStates, SamplerStates, texture slots), deferred state (`render_state`), statistics,
// registry and the device list. Everything that actually talks to the graphics device sits behind
// this class. The implementation is `RenderCore` (rendercore.cpp), which runs on one of the device
// layers built in (gpulayers.h: Direct3D 11, Vulkan).
//
// The state setters are not device calls; they write a shadow state that
// `Apply_Render_State_Changes`/`Draw_*` translate into state objects, constant buffers and the
// uber shader.
//
// Only the backend-neutral types from `ww3dtypes.h` appear here; the backend puts its own objects
// behind the handles.
// ------------------------------------------------------------------------------------------------

#if defined(_MSC_VER)
#pragma once
#endif

#ifndef RENDERBACKEND_H
#define RENDERBACKEND_H

#include "always.h"
#include "ww3dtypes.h"
#include "ww3dformat.h"
#include "presentlayout.h"

/// Requested device state (input for Build_Device_Parameters; in windowed mode bit_depth may be
/// taken from the desktop and adjusted).
struct RenderDeviceSetup
{
	unsigned	adapter;				///< adapter index
	void*		hwnd;					///< window
	int			width;
	int			height;
	int			bit_depth;				///< in/out
	bool		windowed;
	int			multisample_samples;	///< requested sample count (0/1 = off)
	int			swap_interval;			///< 0 = no VSync, 1..3 = every n-th frame (as RenderDevice::Set_Swap_Interval)
};

/// A light of the current frame (RenderDevice::Set_Dynamic_Lights), world space: a point, or a line from x, y, z over
/// ax, ay, az to its other end (laser beams), which lights a surface from the nearest point of the line. The color
/// already carries the intensity.
struct RenderDynamicLight
{
	float		x, y, z;
	float		radius;
	float		r, g, b;
	float		ax, ay, az;				///< 0 = point light
	bool		of_map;			///< a lamp of the map: the vertex light already has it, only water mirrors it
};

/// At most RENDER_MAX_DYNAMIC_LIGHTS lights are applied per frame, chosen from up to
/// RENDER_MAX_DYNAMIC_LIGHT_CANDIDATES submitted ones (those in view, strongest first).
enum { RENDER_MAX_DYNAMIC_LIGHTS = 32, RENDER_MAX_DYNAMIC_LIGHT_CANDIDATES = 64 };

/// The pressure wave of an explosion at this moment (RenderDevice::Set_Shock_Waves), world space: a thin shell around
/// x, y, z that shifts the image of the surfaces it runs over.
struct RenderShockWave
{
	float		x, y, z;
	float		radius;					///< of the shell
	float		width;					///< of the shell to either side
	float		shift;					///< largest shift of the image (world units)
	float		gain;					///< brightening at the crest (0 = none)
};

enum { RENDER_MAX_SHOCK_WAVES = 8 };

/// Inputs for shadow-mapped sun shadows. The game supplies sun direction, shadow color and the
/// terrain height range; RenderDevice::Shadow_Scene_Begin fills in the camera view and projection
/// (D3D layout, row vectors).
struct RenderShadowParams
{
	float			sun_direction[3];		///< direction to the sun (world, normalized)
	float			shadow_color[3];		///< factor in full shadow per channel, like the stencil shadows (0..1)
	float			ground_min_z;			///< lowest terrain point of the map
	float			ground_max_z;			///< highest terrain point of the map
	bool			clouds;					///< clouds may shade the map (not at night, not switched off)
	unsigned		milliseconds;			///< scene clock, moves the clouds and the mist
	WW3DTextureHandle	shroud;				///< brightness of the shroud by world position, nullptr = none
	float			shroud_uv[4];			///< world position to shroud: xy scale, zw offset
	WW3DMatrixRaw	view;					///< camera view matrix
	WW3DMatrixRaw	projection;				///< camera projection
};

/// Falling snow of the map. RenderDevice::Draw_Snow fills in the camera view.
struct RenderSnowParams
{
	unsigned			milliseconds;		///< scene clock
	float				density;			///< flakes, 1 = usual
	float				velocity;			///< world units per second downward
	float				swirl;				///< sideways movement (world)
	WW3DTextureHandle	shroud;				///< shroud texture or nullptr; dark cells hide the flakes
	float				shroud_scale[2];	///< texels per world unit
	float				shroud_offset[2];	///< texels
	WW3DMatrixRaw		view;				///< camera view matrix
};

/// Which terrain texture lies where in the terrain atlas. The atlas is split into grid cells
/// (WorldHeightMap::updateTileTexturePositions, cell = tile + border); per cell the detail material
/// of the class there (0 = no detail, 1..8) and its origin modulo one tile.
struct RenderTerrainDetailTable
{
	enum { MAX_CELLS = 1024 };
	float			atlas_width;		///< logical atlas width in pixels (normalizes U)
	float			atlas_height;		///< logical atlas height in pixels (normalizes V)
	float			cell_pixels;		///< edge length of a grid cell (tile + border)
	float			tile_pixels;		///< edge length of a tile; the detail texture covers exactly one
	unsigned		columns;
	unsigned		rows;
	unsigned		cells[MAX_CELLS];	///< material | (origin U mod tile) << 8 | (origin V mod tile) << 16
	/// Average color of the class in each cell, 0xAARRGGBB (A = 0: no class).
	unsigned		colors[MAX_CELLS];
};

/// The terrain prelighting lights (BaseHeightMapRenderObjClass::doTheLight), so the rock layer
/// computes per-pixel lighting with the same values.
struct RenderTerrainLighting
{
	float			ambient[3];			///< ambient light (first terrain light only)
	float			ray[3][3];			///< direction to each light (-m_terrainLightPos, not normalized)
	float			diffuse[3][3];		///< color per light
	unsigned		count;				///< active lights (0..3)
};

/// Terrain tessellation: heights of the terrain textures and how they mix (WorldHeightMap, when the atlas is
/// built). The height atlas has the layout of the terrain atlas; a class is placed in the world like the base
/// pass places its tiles.
struct RenderTerrainTessData
{
	enum { MAX_CLASSES = 256 };
	WW3DTextureHandle		atlas;				///< height atlas (R = height, 128 = mean)
	float					cell_u, cell_v;		///< atlas size of one terrain cell (u, v)
	unsigned				class_count;
	/// Per texture class: u of the origin, v of the upper edge, cells per class edge, 1 = has heights.
	float					classes[MAX_CLASSES][4];
	/// Per grid point (row by row, width x height): class A, weight A, class B, weight B.
	const unsigned char*	weights;
	int						width, height;
};

/// One particle for Draw_Particles (PointGroupClass): the quad is built by the vertex shader.
struct RenderParticleInstance
{
	float			x, y, z;			///< world position of the centre
	float			size;
	unsigned		color;				///< D3DCOLOR (Convert_Color_Clamp)
	unsigned short	orientation;		///< 65536 per turn as in PointGroupClass (the shader reads two bytes, low one first)
	unsigned char	seed[2];			///< stable number of the particle (16 bits): scatters the extra quads of gpu_smoke
};

/// Per draw: billboard or ground aligned, UVs of the four corners (frame of the point group).
struct RenderParticleSetup
{
	bool			billboard;
	bool			lit;				///< alpha blended or alpha tested: takes the particle lighting (not additive)
	float			uv[4][2];
};

/// A dynamic light on the terrain (W3DDynamicLight: explosions, muzzle flashes, ...), lit per vertex
/// by the backend as HeightMapRenderObjClass::doTheDynamicLight does on the CPU.
struct RenderTerrainDynamicLight
{
	enum { MAX_LIGHTS = 20 };
	float			position[3];		///< point light: world position; directional: direction to the light
	float			directional;		///< 1 = directional (factor 1), 0 = point or spot
	float			mid_range;			///< full strength up to here
	float			range;				///< no light from here on
	float			diffuse[3];
	float			ambient[3];
};

/// The static prelighting of the terrain tiles (BaseHeightMapRenderObjClass::doTheLight) for the vertex
/// shader: ambient and global lights as in RenderTerrainLighting plus the static scene lights (map lights).
struct RenderTerrainStaticLighting
{
	enum { MAX_SCENE_LIGHTS = 16 };
	RenderTerrainLighting		global;
	unsigned					scene_count;
	RenderTerrainDynamicLight	scene[MAX_SCENE_LIGHTS];	///< same light model as the dynamic lights
};

/// The shore of the loaded map by world position (Engine::ShoreField): distance to the waterline, openness, wind and
/// water level, 4 x 16 bits per texel.
struct RenderWaterMap
{
	const unsigned short*	texels;
	unsigned				width, height;
	float					origin_x, origin_y;	///< world position of the corner of the first texel
	float					texel;				///< world units per texel
	unsigned				version;			///< never 0; another number means other content
};

/// The waves of open water at one moment (Engine::WaveField): three square tiles with all mip levels, one after the
/// other, 4 x 16 bits per texel.
struct RenderWaterWaves
{
	const unsigned short*	texels;
	unsigned				size, levels;
	unsigned				version;			///< never 0; another number means other content
};

/// Wakes and rings on the water around the camera at one moment (Engine::RippleField), 4 x 16 bits per texel.
struct RenderWaterRipples
{
	const unsigned short*	texels;
	unsigned				size;
	unsigned				version;			///< never 0; another number means other content
};

/// Mean colors of the ground for ray traced reflections: size x size texels 0xAARRGGBB over a square of the world.
struct RenderGroundColors
{
	enum { SIZE = 512 };
	const unsigned*			texels;
	float					origin_x, origin_y, extent;
	unsigned				version;			///< never 0; another number means other content
};

/// Ray traced reflections on the water draws that follow.
struct RenderRayReflections
{
	float					shroud_uv[4];		///< xy scale, zw offset: world position to the shroud texture (all 0: none)
	WW3DTextureHandle		shroud = nullptr;	///< that texture for rivers; standing water has it as its own texture
};

/// Wet ground at the shore and the water that runs up the beach (shorewash.ps.hlsl), values of this frame.
struct RenderShoreWash
{
	WW3DTextureHandle		foam;				///< foam pattern (red, blue)
	WW3DTextureHandle		wind;				///< large-scale variation
	WW3DTextureHandle		shroud;				///< brightness of the shroud by world position, nullptr = none
	float					shroud_uv[4];		///< world position to shroud: xy scale, zw offset
	float					foam_color[3];		///< foam in the light of the map
	float					waves;				///< waves that have arrived so far, modulo 64
	float					spacing;			///< world units between two waves at the shore
	float					stretch;			///< world units of distance at which the spacing has doubled
	float					run_up_sea;			///< height above the water that a wave of the open sea reaches
	float					run_up_lake;		///< the same on closed water
	float					wet;				///< darkening of wet ground, 0..1
	float					foam_strength;		///< 0..1
};

/// Cells along one side of a ray tracing tile of the terrain (RT_TILE_CELLS in rtclassify.h).
enum { RENDER_TERRAIN_RAY_TILE_CELLS = 32 };

/// A tile of the terrain for the ray traced scene: RENDER_TERRAIN_RAY_TILE_CELLS squared cells of the map grid, fixed to the
/// map (not to the drawn window), starting at cell (x, y), a multiple of the tile size.
struct RenderTerrainRayTile
{
	int			x, y;
	unsigned	version;	///< moves with every change of the tile's geometry: the same version means the same positions
};

/// Writes the positions of the tile at (x, y) as the terrain draws them: cell by cell, row by row, four vertices
/// (TL, TR, BR, BL as drawn, so a flipped diagonal is in the order) of three floats each; cells outside the map stay degenerate.
typedef void (*RenderTerrainRayFill)(void* user, int x, int y, float* positions);

/// The tiles that touch the drawn window of this frame and how to fill one. fill is called when the scene pass builds the ray
/// traced scene, so user must stay valid until the end of the scene pass.
struct RenderTerrainRayTiles
{
	const RenderTerrainRayTile*	tiles;
	unsigned					count;
	RenderTerrainRayFill		fill;
	void*						user;
};

/// Texture of a map cell: the terrain atlas at the middle of the cell.
struct RenderTerrainCellTexture
{
	float	u0, v0;			///< first texture
	float	u1, v1;			///< second texture
	float	blend;			///< its mean share, 0..1
};

/// Part of the rock mantle the following terrain draws belong to.
enum RenderMantlePass
{
	RENDER_MANTLE_OFF,		///< the terrain itself
	RENDER_MANTLE_CASTERS,	///< only recorded as shadow casters (Set_Shadow_Caster_Only)
	RENDER_MANTLE_DEPTH,	///< only into the depth buffer
	RENDER_MANTLE_COLOR
};

class RenderBackend
{
public:
	virtual ~RenderBackend() {}

	// =============================================================================================
	// 1. Device, swap chain, frame
	// =============================================================================================
	/// Create the DXGI factory (no device yet). false if the runtime is missing.
	virtual bool				Create_Interface() = 0;
	virtual void				Release_Interface() = 0;
	virtual void				Set_Window(void* hwnd) = 0;
	virtual WW3DInterfaceHandle	Get_Interface() const = 0;
	virtual WW3DDeviceHandle	Get_Device() const = 0;

	// Adapter and mode queries; the device list itself (RenderDeviceDescClass) is kept by the wrapper.
	virtual unsigned			Get_Adapter_Count() = 0;
	virtual bool				Get_Adapter_Identifier(unsigned adapter, WW3DAdapterIdentifier* id) = 0;
	virtual unsigned			Get_Adapter_Mode_Count(unsigned adapter, unsigned device_format) = 0;
	virtual bool				Enum_Adapter_Mode(unsigned adapter, unsigned device_format, unsigned index,
										unsigned* width, unsigned* height, unsigned* format) = 0;
	virtual bool				Get_Adapter_Display_Mode(unsigned adapter, unsigned* width, unsigned* height, unsigned* format) = 0;

	/// Derive present parameters/formats from the requested state (mode search, multisampling).
	/// false if the request cannot be met. Follow with Create_Device or Reset_Device.
	virtual bool				Build_Device_Parameters(RenderDeviceSetup& setup) = 0;
	/// Create or release the device with the last built parameters.
	virtual bool				Create_Device() = 0;
	virtual void				Release_Device() = 0;
	/// Reset the device with the current parameters (recreates the buffers).
	/// The caller releases all DEFAULT pool resources before and recreates them afterwards.
	virtual HRESULT				Reset_Device() = 0;

	virtual HRESULT				Get_Device_State() = 0;		///< WW3D_OK / WW3D_ERR_DEVICELOST / WW3D_ERR_DEVICENOTRESET
	virtual bool				Validate_Device() = 0;

	virtual void				Begin_Scene() = 0;
	virtual void				End_Scene() = 0;
	virtual HRESULT				Present() = 0;
	virtual void				Clear(bool clear_color, bool clear_z_stencil, WW3DColor color, float z, unsigned stencil) = 0;
	virtual void				Set_Viewport(const WW3DViewport* viewport) = 0;
	virtual void				Get_Viewport(WW3DViewport* viewport) = 0;
	virtual void				Set_Gamma(float gamma, float bright, float contrast, bool calibrate, bool uselimit) = 0;
	virtual void				Set_Swap_Interval(int swap) = 0;	///< 0 = no VSync, 1..3 = every n-th frame
	virtual int					Get_Swap_Interval() = 0;
	virtual void				Set_Present_Size(int width, int height) = 0;	///< back buffer size for the next reset
	virtual PresentLayout		Get_Present_Layout() = 0;		///< scene position in the swap chain buffer

	virtual WW3DFormat			Get_Back_Buffer_Format() = 0;
	virtual bool				Has_Stencil() = 0;
	virtual WW3DSwapChainHandle	Create_Additional_Swap_Chain(void* render_window) = 0;
	/// Save the back buffer as a 24-bit BMP before present.
	virtual bool				Save_Back_Buffer_BMP(const char* path) = 0;
	/// Register a file name for the next present (NULL = cancel).
	virtual void				Request_Back_Buffer_Capture(const char* path) = 0;

	// =============================================================================================
	// 2. State
	// =============================================================================================
	virtual void				Set_Render_State(WW3DRenderStateType state, unsigned value) = 0;
	virtual void				Get_Render_State(WW3DRenderStateType state, unsigned* value) = 0;
	virtual void				Set_Texture_Stage_State(unsigned stage, WW3DTextureStageStateType state, unsigned value) = 0;
	virtual void				Set_Sampler_State(unsigned stage, WW3DSamplerStateType state, unsigned value) = 0;
	virtual void				Set_Texture(unsigned stage, WW3DTextureHandle texture) = 0;
	virtual void				Set_Material(const WW3DMaterial* material) = 0;
	virtual void				Set_Light(unsigned index, const WW3DLight* light) = 0;		///< NULL = light off
	virtual void				Set_Clip_Plane(unsigned index, const float* plane) = 0;
	virtual void				Set_Transform(WW3DTransformType transform, const WW3DMatrixRaw* m) = 0;
	virtual void				Get_Transform(WW3DTransformType transform, WW3DMatrixRaw* m) = 0;
	// Projection as a custom vertex shader needs it as a constant so it rasterizes like the
	// fixed-function path. D3D11 needs no half-pixel offset, so this is the unchanged matrix.
	virtual void				Get_Shader_Projection(WW3DMatrixRaw* m) { Get_Transform(WW3D_TS_PROJECTION, m); }

	// =============================================================================================
	// 3. Drawing
	// =============================================================================================
	virtual void				Set_Stream_Source(unsigned stream, WW3DVertexBufferHandle vb, unsigned offset, unsigned stride) = 0;
	virtual void				Set_Indices(WW3DIndexBufferHandle ib) = 0;
	virtual void				Draw_Indexed_Primitive(WW3DPrimitiveType type, int base_vertex, unsigned min_index,
										unsigned num_vertices, unsigned start_index, unsigned prim_count) = 0;
	virtual void				Draw_Primitive_UP(WW3DPrimitiveType type, unsigned prim_count, const void* data, unsigned stride) = 0;

	// =============================================================================================
	// 4. Shaders and vertex declarations
	// =============================================================================================
	virtual HRESULT				Set_Vertex_Shader(WW3DVertexShaderHandle shader) = 0;
	virtual HRESULT				Set_Pixel_Shader(WW3DPixelShaderHandle shader) = 0;
	virtual void				Set_Vertex_Shader_Constant(unsigned reg, const float* data, unsigned count4) = 0;
	virtual void				Set_Pixel_Shader_Constant(unsigned reg, const float* data, unsigned count4) = 0;
	virtual HRESULT				Create_Vertex_Shader_From_HLSL(const char* source, unsigned length, const char* debug_name, WW3DVertexShaderHandle* out) = 0;
	virtual HRESULT				Create_Pixel_Shader_From_HLSL(const char* source, unsigned length, const char* debug_name, WW3DPixelShaderHandle* out) = 0;
	virtual HRESULT				Create_Vertex_Declaration(const WW3DVertexElement* elements, WW3DVertexDeclHandle* out) = 0;
	virtual void				Set_Vertex_Declaration(WW3DVertexDeclHandle decl) = 0;

	// =============================================================================================
	// 5. Resources
	// =============================================================================================
	virtual HRESULT				Create_Texture(unsigned width, unsigned height, unsigned levels, unsigned usage,
										unsigned format, unsigned pool, WW3DTextureHandle* out) = 0;
	virtual HRESULT				Create_Vertex_Buffer(unsigned length, unsigned usage, unsigned fvf, unsigned pool, WW3DVertexBufferHandle* out) = 0;
	virtual HRESULT				Create_Index_Buffer(unsigned length, unsigned usage, unsigned format, unsigned pool, WW3DIndexBufferHandle* out) = 0;
	virtual WW3DSurfaceHandle	Create_Offscreen_Surface(unsigned width, unsigned height, unsigned device_format) = 0;

	virtual HRESULT				Get_Texture_Surface_Level(WW3DTextureHandle texture, unsigned level, WW3DSurfaceHandle* out) = 0;
	virtual HRESULT				Get_Texture_Level_Desc(WW3DTextureHandle texture, unsigned level, WW3DSurfaceDesc* desc) = 0;
	virtual HRESULT				Get_Surface_Desc(WW3DSurfaceHandle surface, WW3DSurfaceDesc* desc) = 0;
	virtual unsigned			Get_Texture_Level_Count(WW3DTextureHandle texture) = 0;
	/// A second handle on the same GPU texture that the pixel shader draws in a team colour (ZHCA textures);
	/// nullptr if the backend cannot, then the caller recolours on the CPU.
	virtual WW3DTextureHandle	Create_Team_Color_View(WW3DTextureHandle, unsigned) { return nullptr; }
	virtual unsigned			Get_Texture_Priority(WW3DTextureHandle texture) = 0;
	virtual unsigned			Set_Texture_Priority(WW3DTextureHandle texture, unsigned priority) = 0;
	virtual void				Set_Texture_LOD(WW3DTextureHandle texture, unsigned lod) = 0;

	virtual HRESULT				Lock_Surface(WW3DSurfaceHandle surface, WW3DLockedRect* out, const RECT* rect, unsigned flags) = 0;
	virtual HRESULT				Unlock_Surface(WW3DSurfaceHandle surface) = 0;
	virtual HRESULT				Lock_Texture(WW3DTextureHandle texture, unsigned level, WW3DLockedRect* out, const RECT* rect, unsigned flags) = 0;
	virtual HRESULT				Unlock_Texture(WW3DTextureHandle texture, unsigned level) = 0;
	virtual HRESULT				Lock_Vertex_Buffer(WW3DVertexBufferHandle vb, unsigned offset, unsigned size, void** data, unsigned flags) = 0;
	virtual HRESULT				Unlock_Vertex_Buffer(WW3DVertexBufferHandle vb) = 0;
	virtual HRESULT				Lock_Index_Buffer(WW3DIndexBufferHandle ib, unsigned offset, unsigned size, void** data, unsigned flags) = 0;
	virtual HRESULT				Unlock_Index_Buffer(WW3DIndexBufferHandle ib) = 0;

	virtual void				Add_Ref_Resource(WW3DTextureHandle texture) = 0;
	virtual void				Add_Ref_Resource(WW3DSurfaceHandle surface) = 0;
	virtual void				Release_Resource(WW3DTextureHandle texture) = 0;
	virtual void				Release_Resource(WW3DSurfaceHandle surface) = 0;
	virtual void				Release_Resource(WW3DVertexShaderHandle shader) = 0;
	virtual void				Release_Resource(WW3DPixelShaderHandle shader) = 0;
	virtual void				Release_Resource(WW3DVertexDeclHandle decl) = 0;
	virtual void				Release_Resource(WW3DVertexBufferHandle vb) = 0;
	virtual void				Release_Resource(WW3DIndexBufferHandle ib) = 0;

	/// Copy rectangles between two surfaces (CopySubresourceRegion).
	virtual void				Copy_Rects(WW3DSurfaceHandle source, const RECT* source_rects, unsigned num_rects,
										WW3DSurfaceHandle dest, const POINT* dest_points) = 0;
	/// Upload a system memory texture into the video memory texture.
	virtual void				Update_Texture(WW3DTextureHandle system, WW3DTextureHandle video) = 0;
	/// Copy the current color render target including alpha into a render target texture of the
	/// same size (multisampling is resolved). Scene copy for water refraction; false if size or
	/// format do not match.
	virtual bool				Copy_Render_Target_To_Texture(WW3DTextureHandle dest) = 0;

	virtual HRESULT				Get_Render_Target(WW3DSurfaceHandle* out) = 0;
	virtual HRESULT				Get_Depth_Stencil_Surface(WW3DSurfaceHandle* out) = 0;
	virtual HRESULT				Set_Render_Target_Surfaces(WW3DSurfaceHandle render_target, WW3DSurfaceHandle depth_stencil) = 0;
	/// Switch the render target, tracking the default target and the matching depth buffer.
	/// NULL restores the default target.
	virtual void				Set_Render_Target_Surface(WW3DSurfaceHandle render_target) = 0;
	virtual void				Set_Render_Target_Swap_Chain(WW3DSwapChainHandle swap_chain) = 0;
	virtual void				Release_Render_Target_Depth_Stencils() = 0;
	virtual WW3DSurfaceHandle	Get_Current_Render_Target() const = 0;	///< active texture render target (no AddRef), NULL = default target
	virtual WW3DSurfaceHandle	Get_Front_Buffer_Copy() = 0;		///< desktop-sized copy of the front buffer (screenshot)
	virtual HRESULT				Get_Back_Buffer(unsigned index, WW3DSurfaceHandle* out) = 0;

	// 64 bit so large amounts of video memory are not truncated.
	virtual unsigned __int64	Get_Free_Texture_RAM() = 0;

	// =============================================================================================
	// 6. Cursor and capabilities
	// =============================================================================================
	virtual BOOL				Show_Cursor(BOOL show) = 0;
	virtual HRESULT				Set_Cursor_Properties(unsigned hot_x, unsigned hot_y, WW3DSurfaceHandle bitmap) = 0;
	virtual void				Set_Cursor_Position(int x, int y, unsigned flags) = 0;

	/// Fills the Support_* fields of RenderCaps. They are fixed by feature level 11.0.
	virtual void				Compute_Caps() = 0;

	// =============================================================================================
	// 7. Graphics effects
	// =============================================================================================
	// The D3D11 backend implements them; the defaults here do nothing. Which effects are enabled
	// is given by RenderDevice::Get_Effect_Settings().

	/// The following draws are billboard particles (soft particles). Comes from RenderStateStruct.
	virtual void				Set_Soft_Particles(bool) {}
	/// The opaque part of the 3D scene is drawn (depth complete); water, transparent objects and
	/// particles follow: depth copy, ambient occlusion.
	virtual void				Scene_Opaque_Done() {}
	/// Water is drawn; tracers, translucent objects, particles and beams follow.
	virtual void				Scene_Effects_Begin() {}
	/// The 3D scene of the view (pixel rectangle) is done, the 2D UI follows: post processing.
	virtual void				Scene_3D_Done(int, int, int, int) {}
	/// The 3D scene of the view (pixel rectangle) begins. With RenderEffectSettings::render_scale below 1 the
	/// backend draws it into a share of the target until Scene_3D_Done scales it up (internal render resolution).
	virtual void				Scene_3D_Begin(int, int, int, int) {}
	/// Target pixels per engine pixel for draws into the current target (1 unless the scene is drawn scaled).
	virtual void				Get_Render_Scale(float* sx, float* sy) { if (sx) *sx = 1.0f; if (sy) *sy = 1.0f; }
	/// Request copies for later users (e.g. water), RENDER_SCENE_COPY_* (sticky until revoked).
	virtual void				Request_Scene_Copies(unsigned) {}
	/// Point lights (world space) for the next 3D scene; replaces the previous list. Used when
	/// RENDER_EFFECT_LIGHTS is on.
	virtual void				Set_Dynamic_Lights(const RenderDynamicLight*, unsigned) {}
	virtual void				Set_Shock_Waves(const RenderShockWave*, unsigned) {}
	/// true: the backend puts these lights on the opaque scene itself (Scene_Opaque_Done), so the terrain and object
	/// lighting leave them out. false: effect off, not available, or lights on the finished image.
	virtual bool				Lights_In_Scene_Pass() { return false; }
	/// Depth or color copy of this frame's opaque scene, otherwise NULL (Set_Device_Texture).
	virtual WW3DTextureHandle	Get_Scene_Depth_Copy() { return nullptr; }
	virtual WW3DTextureHandle	Get_Scene_Color_Copy() { return nullptr; }
	/// One line with the measured GPU times of the effects (empty if nothing was measured).
	virtual void				Get_Effect_Statistics(char* text, unsigned size) { if (text && size) text[0] = 0; }
	/// One line about objects the device builds behind the scenes (Vulkan: pipelines), empty if none.
	virtual void				Get_Device_Statistics(char* text, unsigned size) { if (text && size) text[0] = 0; }

	// Shadow-mapped sun shadows.
	/// The opaque part of the scene begins: shadow casters are recorded from here until
	/// Scene_Opaque_Done draws the map and applies the shadows to the image.
	virtual void				Shadow_Scene_Begin(const RenderShadowParams&) {}
	/// Terrain and roads are drawn; props, bridges and objects follow (from
	/// HeightMapRenderObjClass::Render). The backend keeps the depth and the casters recorded so far
	/// as terrain, so terrain shadows on terrain can be weaker (RenderEffectSettings::shadow_terrain_strength).
	virtual void				Scene_Terrain_Done() {}
	/// Start (end false) or end of a part of the frame with its own GPU time (RenderGpuPass).
	virtual void				Gpu_Pass_Mark(unsigned, bool) {}
	/// true while shadow maps run in this scene pass -- stencil shadow volumes and model projected
	/// shadows stay off then.
	virtual bool				Shadow_Maps_Active() { return false; }
	/// true while the cloud field shades this frame (RenderEffectSettings::clouds).
	virtual bool				Cloud_Field_Active() { return false; }
	/// The next model draws take lying snow (RenderEffectSettings::snow_cover).
	virtual void				Set_Snow_Cover(bool) {}
	/// The next draws are track marks with ruts in snow (RenderEffectSettings::snow_tracks, snowtracks.ps.hlsl); false: draw
	/// plain marks.
	virtual bool				Set_Snow_Tracks(bool) { return false; }
	/// Share of snow the terrain shader puts on flat ground of other kinds (RENDER_EFFECT_FLAT_SNOW), 0 = none.
	virtual float				Flat_Snow_Share() { return 0.0f; }
	/// Fills 16 floats of constants and binds the noise for the next draw's pixel shader; false while the field is off.
	virtual bool				Use_Cloud_Field(float*) { return false; }
	/// While on, indexed draws are not drawn but only recorded as shadow casters (geometry outside the view
	/// that can still shadow the visible ground). Only takes effect while shadow maps record.
	virtual void				Set_Shadow_Caster_Only(bool) {}
	/// While on, draws with a water shader take the sun's shadow of this scene pass per pixel (they come after the
	/// shadow mask of the opaque scene). No effect without shadow maps or outside the scene target.
	virtual void				Set_Shadow_Receiver(bool) {}
	/// true while the scene pass collects its opaque geometry for ray traced reflections: draws outside the view are worth
	/// recording then (Set_Shadow_Caster_Only).
	virtual bool				Ray_Reflections_Active() { return false; }
	/// Water draws from now on trace their reflections, nullptr = no longer. Only with Set_Shadow_Receiver on.
	virtual void				Set_Ray_Reflections(const RenderRayReflections*) {}
	/// Ground colors of the loaded map; the texels are copied when the version changes.
	virtual void				Set_Ground_Colors(const RenderGroundColors*) {}
	/// Shore of the loaded map; nullptr drops it. The texels are copied when the version changes.
	virtual void				Set_Water_Map(const RenderWaterMap*) {}
	/// Puts the water map into its slot for the water draws that follow, or takes it out. false: there is none.
	virtual bool				Bind_Water_Map(bool) { return false; }
	/// Waves of open water; nullptr drops them. The texels are copied when the version changes.
	virtual void				Set_Water_Waves(const RenderWaterWaves*) {}
	/// Puts the tiles of swell and wind waves into their slots for the water draws that follow, or takes them out. Returns
	/// the tile of the short waves for Set_Device_Texture; nullptr: there are none.
	virtual WW3DTextureHandle	Bind_Water_Waves(bool) { return nullptr; }
	/// Wakes and rings on the water; nullptr: there are none. The texels are copied when the version changes.
	virtual void				Set_Water_Ripples(const RenderWaterRipples*) {}
	/// Puts them into their slot for the water draws that follow, or takes them out. false: there are none.
	virtual bool				Bind_Water_Ripples(bool) { return false; }
	/// Puts the lights of Set_Dynamic_Lights that reach the view into their slot for the water draws that follow, or takes
	/// them out. false: there are none, or the effect is off.
	virtual bool				Bind_Water_Lights(bool) { return false; }
	/// Wet shore of the scene passes from now on, nullptr = none. Needs the water map and the depth copy.
	virtual void				Set_Shore_Wash(const RenderShoreWash*) {}

	// Terrain detail layer.
	/// Placement of the terrain textures in the atlas (when the atlas is built, WorldHeightMap::getTerrainTexture).
	virtual void				Set_Terrain_Detail_Table(const RenderTerrainDetailTable&) {}
	/// The following draws are terrain with atlas coordinates (HeightMapRenderObjClass::Render).
	virtual void				Set_Terrain_Detail(bool) {}
	/// Compiles the common vertex shader variants ahead of the first draw (map load); cheap once cached.
	virtual void				Warm_Shaders() {}
	// Terrain rock layer.
	/// Map height field (one byte per grid point, row by row), border in cells, cell size and height scale (world).
	virtual void				Set_Terrain_Height_Field(const unsigned char*, int, int, int, float, float, unsigned) {}
	/// Prelighting lights (map time of day).
	virtual void				Set_Terrain_Lighting(const RenderTerrainLighting&) {}
	/// Terrain relief: atlas of normals and gloss, laid out like the terrain atlas (WorldHeightMap). active =
	/// false drops it if it is the current one.
	virtual void				Set_Terrain_Relief_Atlas(WW3DTextureHandle, bool) {}
	/// Models lit per pixel: the normal map (<texture>_nrm.dds) of the stage 0 texture owner, nullptr for none. Used
	/// only while stage 0 holds owner.
	virtual void				Set_Model_Normal_Texture(WW3DTextureHandle, WW3DTextureHandle) {}
	// Terrain tessellation.
	/// The following draws are terrain geometry that may be tessellated (base pass, three-way blends, shroud).
	virtual void				Set_Terrain_Tessellation(bool) {}
	/// Largest distance (world units) the terrain tessellation moves the surface from its logic height, 0 when off.
	virtual float				Terrain_Tess_Max_Displacement() { return 0.0f; }
	// Rock mantle: a finer mesh over the steep terrain, drawn after it with the same shaders.
	/// The switch is on and the rock layer it needs works.
	virtual bool				Terrain_Mantle_Available() { return false; }
	/// The following terrain draws are the mantle: the parts z, w of the texture coordinates hold its normal and share.
	virtual void				Set_Terrain_Mantle(RenderMantlePass) {}
	/// The mantle gets ray traced light in this scene pass: draw it as CASTERS and DEPTH, then Trace_Terrain_Mantle, then COLOR.
	virtual bool				Terrain_Mantle_Rays() { return false; }
	virtual void				Trace_Terrain_Mantle() {}
	/// The textures of all map cells (width x height of the height field): what grows and lies around the rock. Needs the
	/// height field and the detail table of the map.
	virtual void				Set_Terrain_Ground_Cells(const RenderTerrainCellTexture*, int, int) {}
	virtual bool				Terrain_Ground_Cells_Missing() { return false; }
	/// Heights and mixing weights of the loaded map; active = false drops them if data.atlas is the current atlas.
	virtual void				Set_Terrain_Tess_Data(const RenderTerrainTessData&, bool) {}
	/// Displacement mask per grid point (255 = full, 0 = none: water, roads, buildings), same grid as the weights.
	virtual void				Set_Terrain_Tess_Mask(const unsigned char*, int, int) {}
	// Dynamic terrain lights on the GPU.
	/// true: the backend lights terrain draws with the lights from Set_Terrain_Dynamic_Lights, the
	/// terrain leaves its vertex buffers alone. Needs the height field (Set_Terrain_Height_Field).
	virtual bool				Supports_Terrain_Dynamic_Lights() { return false; }
	/// Lights of this frame (at most RenderTerrainDynamicLight::MAX_LIGHTS): all of them light particles, the first
	/// terrain_count also the terrain (the others come from the light pass, Lights_In_Scene_Pass).
	virtual void				Set_Terrain_Dynamic_Lights(const RenderTerrainDynamicLight*, unsigned, unsigned) {}
	/// The following draws are terrain tiles and get the dynamic lights (HeightMapRenderObjClass::Render).
	virtual void				Enable_Terrain_Dynamic_Lights(bool) {}
	/// Static prelighting of the terrain tiles in the vertex shader; nullptr = the vertex colors are prelit.
	/// With lighting, the tile vertex colors are white (times the shader's result) and keep the blend alpha.
	virtual void				Set_Terrain_Static_Lighting(const RenderTerrainStaticLighting*) {}
	// Terrain in the ray traced scene.
	/// true: this scene pass puts the terrain into the ray traced scene from tiles of its own, so reporting tiles is worth it.
	virtual bool				Wants_Terrain_Ray_Tiles() { return false; }
	/// The terrain draws that follow (up to the call with nullptr) are the tiles' terrain: the ray traced scene takes the
	/// tiles instead and leaves the draws out of the shadow map. false: not taken, the draws stay as they are.
	virtual bool				Set_Terrain_Ray_Tiles(const RenderTerrainRayTiles*) { return false; }
	// Skinning on the GPU.
	/// Most bones of one palette; 0 = no GPU skinning (the renderer deforms on the CPU).
	virtual unsigned			Max_Skin_Bones() { return 0; }
	/// Palette of the following draws: count bone matrices as 3x4 rows (Matrix3D), the vertex carries the
	/// bone index in UV set 2. count 0 switches skinning off.
	virtual void				Set_Skin_Bones(const float*, unsigned) {}
	// Particles built on the GPU.
	virtual bool				Supports_Particle_Instancing() { return false; }
	/// Instanced meshes: between the two calls, indexed draws that differ only in the object matrices
	/// may be merged; the caller changes nothing but lights and world transform in between.
	virtual void				Begin_Mesh_Instances() {}
	virtual void				End_Mesh_Instances() {}
	/// Orientation tables of PointGroupClass: 256 x 4 quad corners (x, y) for billboards, 256 x (X.x, X.y,
	/// Y.x, Y.y) ground vectors. Orientations between two entries are interpolated.
	virtual void				Set_Particle_Tables(const float*, const float*) {}
	/// Draws count particles as quads with the current state (shader, material, textures, view).
	virtual void				Draw_Particles(const RenderParticleInstance*, unsigned, const RenderParticleSetup&) {}
	/// Uploads particles once for several Draw_Particle_Batch calls (the sorting renderer: many short runs);
	/// false if they do not fit, then the caller uses Draw_Particles per run.
	virtual bool				Upload_Particle_Batch(const RenderParticleInstance*, unsigned) { return false; }
	/// Draws count particles of the last uploaded batch, starting at first.
	virtual void				Draw_Particle_Batch(unsigned, unsigned, const RenderParticleSetup&) {}
	/// Light of the current time of day relative to the afternoon, per channel (RENDER_EFFECT_PARTICLE_LIGHT).
	virtual void				Set_Particle_Lighting(const float*) {}
	/// Falling snow built by the vertex shader (RenderEffectSettings::snowfall); false: the caller draws its own.
	virtual bool				Draw_Snow(const RenderSnowParams&) { return false; }
};

struct GpuLayerInfo;

/// The render core on a device layer (gpulayers.h); `RenderDevice::Init` creates it (rendercore.cpp).
RenderBackend* Render_Core_Create(const GpuLayerInfo& layer);
/// The layer could not create its device on the window: continue on another layer.
bool Render_Core_Use_Layer(RenderBackend* backend, const GpuLayerInfo& layer);

#endif // RENDERBACKEND_H
