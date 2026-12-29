/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
**	Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// rendercore_reflections.cpp -- ray traced reflections on water: what the ray needs to know about the things it hits.
//
// The traced scene (rendercore_raytracing.cpp) holds triangles only. For the color at a hit the water shader
// (waterreflection.hlsli, reflection.hlsli) reads, without any texture table:
//
//  - a record per instance: the addresses of its vertices and indices, where texture coordinate and vertex color lie, and
//    the light its own draw had (Rr_Record takes them from the draw, Rr_Describe writes the record, Frame_Data uploads);
//  - the texture as a thumbnail of 128 texels with three smaller levels in one atlas. A texture gets its cell when it is
//    first seen, a few per frame, and loses it to another one when it has not been seen for longest. One cell per frame is
//    drawn again, because a texture may have been loaded after its thumbnail was made. The trees share textures of many small
//    pictures, which get cells of 512 texels;
//  - the ground from a map of its mean colors, in a corner of the atlas.
//
// Trees and alpha tested objects (fences) are in the scene as cutouts: the shader reads the thumbnail's alpha at each hit and
// lets the ray pass where the draw would leave a hole. Trees stand still there; the wind bends them in the vertex shader only.
//
// Objects outside the view are recorded as well while reflections are on (RTS3DScene): a building just above the upper edge
// of the image stands in the water below it.

#include <string.h>
#include <unordered_map>
#include "rendercore_internal.h"
#include "renderobjects.h"
#include "rendercore.h"
#include "rendercb.h"
#include "renderdevice.h"
#include "renderslots.h"
#include "wwdebug.h"

namespace {

const unsigned NONE = 0xFFFF;
const unsigned NEW_THUMBNAILS_PER_FRAME = 48;
const unsigned IDLE_FRAMES = 600;					// a texture not seen for so long loses its cell
const unsigned FLAG_GROUND = 1, FLAG_TEAM = 2, FLAG_LARGE = 4, FLAG_ALPHA_SHIFT = 8;		// as in reflection.hlsli
const float UNKNOWN_LIGHT = 0.4f;					// gray of a draw whose shader says nothing about its color
const float RAY_LENGTH = 1200.0f;
const float RAY_START = 0.3f;						// above the water: what stands in it is hit right at the waterline
const float WAVE_BLUR = 2.0f;						// size of a pixel in the reflection against a flat mirror, for the mip level

bool Large_Cell(unsigned cell)
{
	return cell / RR_CELLS_PER_ROW < RR_LARGE_ROWS;
}

/// The cell can hold a thumbnail of this kind: not the ground's, not inside a large one.
bool Cell_Usable(unsigned cell, bool large)
{
	if (Large_Cell(cell) != large) return false;
	return !large || (cell != 0 && cell % RR_CELLS_PER_ROW % RR_LARGE == 0 && cell / RR_CELLS_PER_ROW % RR_LARGE == 0);
}

/// Offset of a vertex element in stream 0, NONE without it.
unsigned Element_Offset(WW3DVertexDeclHandle decl, int usage, unsigned index, int smallest, int largest)
{
	for (unsigned i = 0; decl && i < decl->element_count; ++i) {
		const WW3DVertexElement& e = decl->elements[i];
		if (e.Usage == usage && e.UsageIndex == index && e.Stream == 0 && e.Type >= smallest && e.Type <= largest) return e.Offset;
	}
	return NONE;
}

}  // namespace

bool RenderCore::Rr_Available() const
{
	const RenderEffectSettings& fx = RenderDevice::Get_Effect_Settings();
	if (fx.rt_reflections == 0 || !(fx.flags & RENDER_EFFECT_SHADOW_MAP) || !M->device || M->rr_failed) return false;
	GpuRayTracing* rt = M->device->Ray_Tracing();
	return rt && rt->Shader_Addresses();
}

// Only while the map has water and some of it was drawn just now: everything else would pay for a scene nobody looks at.
bool RenderCore::Rt_Reflections_Wanted() const
{
	return M->wm_srv != nullptr && M->fx_frame <= M->rr_asked_frame + 1 && Rr_Available();
}

bool RenderCore::Ray_Reflections_Active()
{
	return M->sh_recording && !M->current_render_target && Rt_Reflections_Wanted();
}

// --- What the draws look like ------------------------------------------------------------------------------

void RenderCore::Rr_Record(unsigned caster)
{
	if (!M->rr_surfaces) {
		M->rr_surfaces = W3DNEWARRAY RenderReflectedSurface[SH_MAX_CASTERS];
		M->rr_records = W3DNEWARRAY RenderReflectionRecord[RT_INSTANCE_MAX];
		::memset(M->rr_surfaces, 0, SH_MAX_CASTERS * sizeof(RenderReflectedSurface));
	}
	RenderReflectedSurface& s = M->rr_surfaces[caster];
	::memset(&s, 0, sizeof(s));
	s.elements = NONE | (NONE << 16);
	s.hue = -1.0f;
	for (int k = 0; k < 3; ++k) s.ambient[k] = UNKNOWN_LIGHT;
	M->rr_surface_count = caster + 1;
	if (M->rt_tiles_open) return;
	if (M->vertex_shader) {
		// Trees: the vertex color is their light already.
		const WW3DTextureHandle tree = M->textures[0];
		if (M->sh_casters[caster].vs != SH_VS_TREES || !tree || !tree->srv) return;
		s.texture = tree->srv;
		s.texture->AddRef();
		s.large = true;
		s.elements = Element_Offset(M->vertex_decl, WW3D_DECLUSAGE_TEXCOORD, 0, WW3D_DECLTYPE_FLOAT2, WW3D_DECLTYPE_FLOAT4) |
					 (Element_Offset(M->vertex_decl, WW3D_DECLUSAGE_COLOR, 0, WW3D_DECLTYPE_D3DCOLOR, WW3D_DECLTYPE_D3DCOLOR) << 16);
		for (int k = 0; k < 3; ++k) s.ambient[k] = 1.0f;
		return;
	}
	for (int k = 0; k < 3; ++k) s.ambient[k] = 0.0f;

	// The constants the draw was made with (Fill_Object_Constants)
	const FFPObjectCB& cb = M->object_cb;
	const FFPStageCB& stage = cb.stages[0];
	const WW3DTextureHandle t = M->textures[0];
	const bool textured = t && t->srv && !M->pixel_shader && stage.color_op.x != WW3D_TOP_DISABLE && stage.texgen.x == 0 &&
						  (stage.color_op.y == WW3D_TA_TEXTURE || stage.color_op.z == WW3D_TA_TEXTURE);
	unsigned uv = textured ? Element_Offset(M->vertex_decl, WW3D_DECLUSAGE_TEXCOORD, static_cast<unsigned>(stage.texgen.y), WW3D_DECLTYPE_FLOAT2, WW3D_DECLTYPE_FLOAT4) : NONE;
	unsigned color = NONE;
	if (uv != NONE) {
		s.texture = t->srv;
		s.texture->AddRef();
		s.team = (static_cast<unsigned>(cb.teamColor.z) & 1u) != 0;
		s.hue = cb.teamColor.x;
		s.saturation = cb.teamColor.y;
	}
	const bool only_texture = uv != NONE && stage.color_op.x == WW3D_TOP_SELECTARG1 && stage.color_op.y == WW3D_TA_TEXTURE;
	const float* const material = &cb.matDiffuse.x;
	if (only_texture || !cb.lightFlags.y) {
		// Not lit: the texture alone or times the vertex color.
		if (!only_texture) color = Element_Offset(M->vertex_decl, WW3D_DECLUSAGE_COLOR, 0, WW3D_DECLTYPE_D3DCOLOR, WW3D_DECLTYPE_D3DCOLOR);
		for (int k = 0; k < 3; ++k) s.ambient[k] = 1.0f;
	}
	else {
		const bool vertex_color = cb.colorSource.x == WW3D_MCS_COLOR1;
		if (vertex_color) color = Element_Offset(M->vertex_decl, WW3D_DECLUSAGE_COLOR, 0, WW3D_DECLTYPE_D3DCOLOR, WW3D_DECLTYPE_D3DCOLOR);
		const bool white = vertex_color && color != NONE;		// the vertex color takes the place of the material's
		for (int k = 0; k < 3; ++k) {
			const float diffuse = white ? 1.0f : material[k], ambient = white ? 1.0f : (&cb.matAmbient.x)[k];
			s.ambient[k] = (&cb.matEmissive.x)[k] + ambient * (&cb.globalAmbient.x)[k];
			// The first directional light is the sun; the weaker ones come from other sides and count evenly.
			bool sun = true;
			for (int i = 0; i < FFP_MAX_LIGHTS; ++i) {
				if (!(cb.lightFlags.x & (1 << i))) continue;
				const FFPLightCB& l = cb.lights[i];
				s.ambient[k] += ambient * (&l.ambient.x)[k];
				if (static_cast<int>(l.position.w) != WW3D_LIGHT_DIRECTIONAL) continue;
				if (sun) s.diffuse[k] = diffuse * (&l.diffuse.x)[k];
				else s.ambient[k] += 0.3f * diffuse * (&l.diffuse.x)[k];
				sun = false;
			}
		}
	}
	s.elements = uv | (color << 16);
}

bool RenderCore::Rr_Has_Texture(unsigned caster) const
{
	return caster < M->rr_surface_count && M->rr_surfaces[caster].texture && (M->rr_surfaces[caster].elements & 0xFFFF) != NONE;
}

void RenderCore::Rr_Release_Records()
{
	for (unsigned i = 0; i < M->rr_surface_count; ++i) Gpu_Release(M->rr_surfaces[i].texture);
	M->rr_surface_count = 0;
}

void RenderCore::Rr_Describe(unsigned instance, GpuAccelStructure* blas, const RenderShadowCaster* caster)
{
	RenderReflectionRecord& record = M->rr_records[instance];
	::memset(&record, 0, sizeof(record));
	record.elements = NONE | (NONE << 16);
	record.thumbnail = NONE;
	const unsigned index = caster ? static_cast<unsigned>(caster - M->sh_casters) : 0;
	if (!caster || index < M->sh_ground_end || index >= M->rr_surface_count) record.flags = FLAG_GROUND;
	else {
		const RenderReflectedSurface& s = M->rr_surfaces[index];
		record.elements = s.elements;
		if (s.texture) record.thumbnail = Rr_Thumbnail(s.texture, s.large);
		if (s.team) record.flags = FLAG_TEAM;
		if (record.thumbnail != NONE && Large_Cell(record.thumbnail)) record.flags |= FLAG_LARGE;
		if (caster->alpha_srv) record.flags |= (static_cast<unsigned>(caster->alpha_ref) & 0xFF) << FLAG_ALPHA_SHIFT;
		record.hue = s.hue;
		record.saturation = s.saturation;
		::memcpy(record.ambient, s.ambient, sizeof(record.ambient));
		::memcpy(record.diffuse, s.diffuse, sizeof(record.diffuse));
	}
	record.stride = caster ? caster->vb_stride : static_cast<unsigned>(3 * sizeof(float));
	UINT64 vertices = 0, indices = 0;
	M->device->Ray_Tracing()->Geometry_Address(blas, caster ? caster->vb : nullptr, caster ? caster->ib : nullptr, &vertices, &indices);
	record.vertices = vertices;
	record.indices = indices;
}

// --- Thumbnails --------------------------------------------------------------------------------------------

unsigned RenderCore::Rr_Thumbnail(GpuShaderResourceView* texture, bool large)
{
	if (!M->rr_thumbnails) {
		M->rr_thumbnails = W3DNEWARRAY RenderThumbnail[RR_CELLS];
		::memset(M->rr_thumbnails, 0, RR_CELLS * sizeof(RenderThumbnail));
		M->rr_cells = new std::unordered_map<GpuShaderResourceView*, unsigned>;
	}
	const auto known = M->rr_cells->find(texture);
	if (known != M->rr_cells->end()) {
		M->rr_thumbnails[known->second].last_frame = M->fx_frame;
		return known->second;		// a new one is drawn in Rr_Finish, before the water
	}
	if (M->rr_new >= NEW_THUMBNAILS_PER_FRAME) return NONE;
	unsigned cell = NONE;
	for (unsigned i = 0; i < RR_CELLS; ++i) {
		if (!Cell_Usable(i, large)) continue;
		if (!M->rr_thumbnails[i].texture) { cell = i; break; }
		if (cell == NONE || M->rr_thumbnails[i].last_frame < M->rr_thumbnails[cell].last_frame) cell = i;
	}
	RenderThumbnail& t = M->rr_thumbnails[cell];
	if (t.texture) {
		if (t.last_frame == M->fx_frame) return NONE;		// more textures in one frame than cells
		M->rr_cells->erase(t.texture);
		Gpu_Release(t.texture);
	}
	t.texture = texture;
	texture->AddRef();
	t.last_frame = M->fx_frame;
	t.drawn = false;
	(*M->rr_cells)[texture] = cell;
	++M->rr_new;
	return cell;
}

bool RenderCore::Rr_Ensure_Atlas()
{
	if (M->rr_atlas_srv) return true;
	if (M->rr_failed || !Fx_Ensure_Resources()) return false;
	GPU_TEXTURE2D_DESC td;
	::ZeroMemory(&td, sizeof(td));
	td.Width = td.Height = RR_ATLAS_EDGE;
	td.MipLevels = RR_ATLAS_LEVELS;  td.ArraySize = 1;
	td.Format = GPU_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = GPU_USAGE_DEFAULT;
	td.BindFlags = GPU_BIND_RENDER_TARGET | GPU_BIND_SHADER_RESOURCE;
	bool ok = SUCCEEDED(M->device->CreateTexture2D(&td, nullptr, &M->rr_atlas));
	for (unsigned size = 0; ok && size < RR_THUMBNAIL_SIZES; ++size) {
		char edge[8];
		_snprintf_s(edge, sizeof(edge), _TRUNCATE, "%u", static_cast<unsigned>(RR_CELL * RR_LARGE) >> size);
		const GPU_SHADER_MACRO macros[] = { { "THUMBNAIL_EDGE", edge }, { nullptr, nullptr } };
		M->rr_thumbnail_ps[size] = Fx_Create_Pixel_Shader(M->device, "thumbnail.ps.hlsl", macros);
		ok = M->rr_thumbnail_ps[size] != nullptr;
	}
	for (unsigned level = 0; ok && level < RR_ATLAS_LEVELS; ++level) {
		GPU_RENDER_TARGET_VIEW_DESC rd;
		::ZeroMemory(&rd, sizeof(rd));
		rd.Format = td.Format;
		rd.ViewDimension = GPU_RTV_DIMENSION_TEXTURE2D;
		rd.Texture2D.MipSlice = level;
		ok = SUCCEEDED(M->device->CreateRenderTargetView(M->rr_atlas, &rd, &M->rr_atlas_rtv[level]));
	}
	M->rr_cb = Create_Constant_Buffer(M->device, sizeof(FFPReflectionCB));
	ok = ok && M->rr_cb && SUCCEEDED(M->device->CreateShaderResourceView(M->rr_atlas, nullptr, &M->rr_atlas_srv));
	if (!ok) {
		WWDEBUG_SAY(("Reflections: the thumbnail atlas cannot be created, no ray traced reflections\n"));
		Rr_Release_Resources();
		M->rr_failed = true;
		return false;
	}
	// The ground without colors (none set, or before they are): a middle brown.
	const FLOAT ground[4] = { 0.35f, 0.32f, 0.25f, 1.0f };
	for (unsigned level = 0; level < RR_ATLAS_LEVELS; ++level) M->context->ClearRenderTargetView(M->rr_atlas_rtv[level], ground);
	return true;
}

void RenderCore::Rr_Draw_Thumbnail(unsigned cell)
{
	RenderThumbnail& t = M->rr_thumbnails[cell];
	const bool large = Large_Cell(cell);
	static_assert(RR_LARGE == 4, "a small cell is two halvings below a large one (rr_thumbnail_ps)");
	for (unsigned level = 0; level < RR_ATLAS_LEVELS; ++level) {
		const unsigned edge = static_cast<unsigned>(RR_CELL) >> level;
		WW3DViewport vp;
		vp.X = (cell % RR_CELLS_PER_ROW) * edge;  vp.Y = (cell / RR_CELLS_PER_ROW) * edge;
		vp.Width = vp.Height = large ? edge * RR_LARGE : edge;
		vp.MinZ = 0.0f;  vp.MaxZ = 1.0f;
		Fx_Full_Screen_Pass(M->rr_atlas_rtv[level], vp, M->rr_thumbnail_ps[large ? level : level + 2], t.texture, nullptr, M->fx_blend_all);
	}
	t.drawn = true;
}

void RenderCore::Rr_Finish()
{
	M->rr_ready = false;
	const unsigned added = M->rr_new;
	M->rr_new = 0;
	if (!Rr_Ensure_Atlas()) return;
	bool drawn = false;
	if (M->rr_thumbnails) {
		for (unsigned i = 0, left = added; i < RR_CELLS && left; ++i) {
			if (!M->rr_thumbnails[i].texture || M->rr_thumbnails[i].drawn) continue;
			Rr_Draw_Thumbnail(i);
			drawn = true;
			--left;
		}
		// One known cell again: its texture may have been loaded or changed since.
		for (unsigned step = 0; step < RR_CELLS; ++step) {
			M->rr_refresh = (M->rr_refresh + 1) % RR_CELLS;
			RenderThumbnail& t = M->rr_thumbnails[M->rr_refresh];
			if (!t.texture) continue;
			if (t.last_frame + IDLE_FRAMES < M->fx_frame) {
				M->rr_cells->erase(t.texture);
				Gpu_Release(t.texture);
				continue;
			}
			Rr_Draw_Thumbnail(M->rr_refresh);
			drawn = true;
			break;
		}
	}
	if (drawn) Fx_Restore_Bindings();
	if (!M->rt_top) return;
	UINT64 address = 0;
	if (!M->device->Ray_Tracing()->Frame_Data(M->rr_records, M->rt_instance_count * static_cast<unsigned>(sizeof(RenderReflectionRecord)), &address)) return;
	M->rr_table = address;
	M->rr_ready = true;
}

// --- Ground colors -----------------------------------------------------------------------------------------

void RenderCore::Set_Ground_Colors(const RenderGroundColors* colors)
{
	if (!colors || !colors->texels || colors->extent <= 0.0f || !Rr_Available()) return;
	if (M->rr_ground_version == colors->version || !Rr_Ensure_Atlas()) return;
	static_assert(static_cast<int>(RenderGroundColors::SIZE) == static_cast<int>(RR_LARGE) * RR_CELL, "the ground colors fill the first large cell");
	const GPU_BOX box = { 0, 0, 0, RenderGroundColors::SIZE, RenderGroundColors::SIZE, 1 };
	M->context->UpdateSubresource(M->rr_atlas, 0, &box, colors->texels, RenderGroundColors::SIZE * 4, 0);
	const float scale = 1.0f / colors->extent;
	Fx_Set_Float4(M->rr_ground_uv, scale, scale, -colors->origin_x * scale, -colors->origin_y * scale);
	M->rr_ground_version = colors->version;
}

// --- The water draws ---------------------------------------------------------------------------------------

void RenderCore::Set_Ray_Reflections(const RenderRayReflections* reflections)
{
	M->rr_on = false;
	if (reflections) M->rr_asked_frame = M->fx_frame;
	if (!reflections || !M->sr_mode || !M->rr_ready || !M->rt_top || !M->rr_atlas_srv) return;
	FFPReflectionCB cb;
	::memset(&cb, 0, sizeof(cb));
	if (!Mat_Inverse(M->sh_view, cb.viewToWorld)) return;
	cb.table[0] = static_cast<unsigned>(M->rr_table & 0xFFFFFFFFu);
	cb.table[1] = static_cast<unsigned>(M->rr_table >> 32);
	cb.table[2] = M->rt_instance_count;
	const float height = static_cast<float>(M->viewport.Height ? M->viewport.Height : 1);
	Fx_Set_Float4(cb.ray, RAY_LENGTH, RAY_START, WAVE_BLUR * 2.0f / (M->sh_proj.m[1][1] * height), 0.0f);
	cb.ground = M->rr_ground_uv;
	const float* const s = reflections->shroud_uv;
	Fx_Set_Float4(cb.shroud, s[0], s[1], s[2], s[3]);
	Fx_Set_Float4(cb.atlas, static_cast<float>(RR_CELL), static_cast<float>(RR_CELLS_PER_ROW), 1.0f / static_cast<float>(RR_ATLAS_EDGE),
				  static_cast<float>(RenderGroundColors::SIZE));
	cb.shadow = M->sh_apply_data.color;
	Upload_Constant_Buffer(M->context, M->rr_cb, &cb, sizeof(cb));
	if (reflections->shroud && reflections->shroud->srv) {
		// Taken out with the waves, whose slot it is (Bind_Water_Waves).
		M->context->PSSetShaderResources(RENDER_SLOT_T_RIVER_SHROUD, 1, &reflections->shroud->srv);
		number_of_API_calls++;
	}
	M->rr_on = true;
}

void RenderCore::Rr_Bind()
{
	if (!M->rr_on) return;
	M->context->PSSetConstantBuffers(RENDER_SLOT_CB_REFLECTION, 1, &M->rr_cb);
	M->context->PSSetShaderResources(RENDER_SLOT_T_REFLECTION, 1, &M->rr_atlas_srv);
	number_of_API_calls += 2;
}

void RenderCore::Rr_Release_Resources()
{
	Rr_Release_Records();
	delete[] M->rr_surfaces;
	M->rr_surfaces = nullptr;
	delete[] M->rr_records;
	M->rr_records = nullptr;
	for (unsigned i = 0; M->rr_thumbnails && i < RR_CELLS; ++i) Gpu_Release(M->rr_thumbnails[i].texture);
	delete[] M->rr_thumbnails;
	M->rr_thumbnails = nullptr;
	delete M->rr_cells;
	M->rr_cells = nullptr;
	M->rr_new = 0;
	M->rr_refresh = 0;
	for (unsigned level = 0; level < RR_ATLAS_LEVELS; ++level) {
		Gpu_Release(M->rr_atlas_rtv[level]);
	}
	for (unsigned size = 0; size < RR_THUMBNAIL_SIZES; ++size) Gpu_Release(M->rr_thumbnail_ps[size]);
	Gpu_Release(M->rr_atlas_srv);
	Gpu_Release(M->rr_atlas);
	Gpu_Release(M->rr_cb);
	M->rr_ground_version = 0;
	M->rr_failed = false;
	M->rr_ready = false;
	M->rr_on = false;
}
