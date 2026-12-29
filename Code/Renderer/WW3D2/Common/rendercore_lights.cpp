/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// rendercore_lights.cpp -- render core: dynamic lights of explosions, fire, muzzle flashes and beams (RENDER_EFFECT_LIGHTS).
//
// Lt_Run lights the opaque scene from Scene_Opaque_Done, after the sun shadows and the ambient occlusion and before
// fog, the color copy of the water and the particles: fog lies over the light, water refracts it, bloom and the tone
// curve see it, and smoke in front of the ground does not take the light of the ground behind it. Two steps
// (lights.vs.hlsl, lights.ps.hlsl): the light sum without the surface color into a target of its own, drawn as one
// rectangle per light, then the sum times the surface color onto the scene.
//
// RenderEffectSettings::rt_lights gives that many of the strongest lights a shadow from the ray traced scene
// (rendercore_raytracing.cpp). Step one then writes the sum with and without shadows, one ray per light and pixel; step two
// averages both over a few pixels and scales the sharp sum by their ratio, so light without a shadow stays as it is.
//
// While this pass runs (Lights_In_Scene_Pass) the game leaves the lights it covers out of the terrain and object
// lighting. RenderEffectSettings::lights_in_post selects the variant on the finished image instead
// (Fx_Scene_3D_Done, post.ps.hlsl DO_LIGHTS); it is also the fallback when the pass cannot be set up.

#include "renderobjects.h"
#include "rendercore.h"
#include "renderstates.h"
#include "renderformat.h"
#include "rendercb.h"
#include "renderdevice.h"
#include "wwdebug.h"
#include "rendercore_internal.h"
#include <math.h>

// Ray traced shadows of the lights: size of the ball that emits the light (share of the radius, limits in world units), and
// how far above the surface a ray ends (fixed, plus a share of the distance to the camera for the precision of the depth).
static const float LT_SOURCE_SHARE      = 0.03f;
static const float LT_SOURCE_MIN        = 1.0f;
static const float LT_SOURCE_MAX        = 6.0f;
static const float LT_NORMAL_OFFSET     = 0.15f;
static const float LT_NORMAL_OFFSET_FAR = 0.001f;

// Water mirrors a light up to this multiple of its radius.
static const float LT_MIRROR_REACH      = 2.5f;

void RenderCore::Set_Dynamic_Lights(const RenderDynamicLight* lights, unsigned count)
{
	if (!lights) count = 0;
	if (count > RENDER_MAX_DYNAMIC_LIGHT_CANDIDATES) count = RENDER_MAX_DYNAMIC_LIGHT_CANDIDATES;
	for (unsigned i = 0; i < count; ++i) M->dl_lights[i] = lights[i];
	M->dl_count = count;
}

bool RenderCore::Lights_In_Scene_Pass()
{
	const RenderEffectSettings& fx = RenderDevice::Get_Effect_Settings();
	return (fx.flags & RENDER_EFFECT_LIGHTS) && !fx.lights_in_post && M->device && !M->lt_failed && !M->fx_failed &&
		   Fx_Depth_Readable();
}

bool RenderCore::Lt_Ensure_Buffer()
{
	if (!M->fx_light_cb && M->device) M->fx_light_cb = Create_Constant_Buffer(M->device, sizeof(FFPDynLightsCB));
	return M->fx_light_cb != nullptr;
}

/// Clip space bounds of a sphere along one axis: a = its center along the axis, w = its distance along the view axis,
/// scale and shift = the projection (clip = a * scale + w * shift). The tangents from the camera to the circle in the
/// plane of axis and view direction; the whole screen when the camera is inside or close to the sphere.
static void Lt_Sphere_Bounds(float a, float w, float radius, float scale, float shift, float& lo, float& hi)
{
	lo = -1.0f;
	hi = 1.0f;
	const float q = w * w - radius * radius;
	if (w <= radius * 1.01f || !(q > 0.0f)) return;
	const float root = radius * sqrtf(a * a + q);
	float m0 = (a * w - root) / q * scale + shift;
	float m1 = (a * w + root) / q * scale + shift;
	if (m0 > m1) { const float t = m0;  m0 = m1;  m1 = t; }
	if (m0 > lo) lo = m0;
	if (m1 < hi) hi = m1;
}

/// Strength of a light for the choice of the strongest: brightest channel times the lit area.
static float Lt_Score(const RenderDynamicLight& l, float length)
{
	const float peak = (l.r > l.g) ? ((l.r > l.b) ? l.r : l.b) : ((l.g > l.b) ? l.g : l.b);
	return peak * l.radius * (l.radius + length);
}

static float Lt_Length(const RenderDynamicLight& l)
{
	return sqrtf(l.ax * l.ax + l.ay * l.ay + l.az * l.az);
}

/// Moves the submitted lights to view space (the camera of the depth copy), drops those outside the view
/// and keeps the RENDER_MAX_DYNAMIC_LIGHTS strongest. Returns how many. mirrored: for the water, which shows a light
/// farther away than it lights the ground, and the lamps of the map as well.
unsigned RenderCore::Lt_Build(FFPDynLightsCB& out, unsigned* source, bool mirrored)
{
	const float reach = mirrored ? LT_MIRROR_REACH : 1.0f;
	static_assert(static_cast<int>(FFP_DYN_LIGHTS) == static_cast<int>(RENDER_MAX_DYNAMIC_LIGHTS), "constant buffer and interface capacity differ");
	struct Item { float x, y, z, radius, r, g, b, score, rect[4], axis[4]; unsigned index; };
	Item items[RENDER_MAX_DYNAMIC_LIGHT_CANDIDATES];
	unsigned n = 0;
	const WW3DMatrixRaw& v = M->fx_view;
	const FFPEffectsCB& fx = M->fx_cb_data;			// projection and viewport of the depth copy
	const float side_x = sqrtf(fx.projA.x * fx.projA.x + 1.0f);
	const float side_y = sqrtf(fx.projA.y * fx.projA.y + 1.0f);
	const float view_w = fx.view.z - fx.view.x, view_h = fx.view.w - fx.view.y;
	if (view_w < 1.0f || view_h < 1.0f) return 0;
	const float pad_x = 4.0f / view_w, pad_y = 4.0f / view_h;	// two pixels, also covers the jitter of the TAA
	const bool perspective = fabsf(fx.projB.y) > 0.5f && fabsf(fx.projB.w) < 1e-6f;
	for (unsigned i = 0; i < M->dl_count; ++i) {
		const RenderDynamicLight& l = M->dl_lights[i];
		if (!(l.radius > 0.0f) || (l.of_map && !mirrored)) continue;
		const float radius = l.radius * reach;
		const float length = Lt_Length(l);
		const int ends = (length > 0.0f) ? 2 : 1;			// a line light: the hull of the spheres at both ends
		float c[2][3], w[2];
		unsigned outside = 31u;								// planes that all ends are outside of
		for (int e = 0; e < ends; ++e) {
			const float wx = l.x + (e ? l.ax : 0.0f), wy = l.y + (e ? l.ay : 0.0f), wz = l.z + (e ? l.az : 0.0f);
			const float cx = c[e][0] = wx * v.m[0][0] + wy * v.m[1][0] + wz * v.m[2][0] + v.m[3][0];
			const float cy = c[e][1] = wx * v.m[0][1] + wy * v.m[1][1] + wz * v.m[2][1] + v.m[3][1];
			const float cz = c[e][2] = wx * v.m[0][2] + wy * v.m[1][2] + wz * v.m[2][2] + v.m[3][2];
			// Sphere against the frustum in clip space: w is the distance along the view axis, the side planes
			// are |clip| = w. (The sign of the view space z depends on the projection, so nothing assumes it.)
			w[e] = cz * fx.projB.y + fx.projB.w;
			const float px = cx * fx.projA.x + cz * fx.projA.z;
			const float py = cy * fx.projA.y + cz * fx.projA.w;
			const float near_extent = radius * ((fx.projB.y < 0.0f) ? -fx.projB.y : fx.projB.y);
			unsigned out_of = 0;
			if (w[e] + near_extent <= 0.0f) out_of |= 1u;			// behind the camera
			if (px - w[e] > radius * side_x) out_of |= 2u;		// outside the side planes
			if (-px - w[e] > radius * side_x) out_of |= 4u;
			if (py - w[e] > radius * side_y) out_of |= 8u;
			if (-py - w[e] > radius * side_y) out_of |= 16u;
			outside &= out_of;
		}
		if (outside) continue;
		float x0 = -1.0f, x1 = 1.0f, y0 = -1.0f, y1 = 1.0f;
		if (perspective) {
			Lt_Sphere_Bounds(c[0][0], w[0], radius, fx.projA.x, fx.projA.z / fx.projB.y, x0, x1);
			Lt_Sphere_Bounds(c[0][1], w[0], radius, fx.projA.y, fx.projA.w / fx.projB.y, y0, y1);
			if (ends == 2) {
				float u0, u1, t0, t1;
				Lt_Sphere_Bounds(c[1][0], w[1], radius, fx.projA.x, fx.projA.z / fx.projB.y, u0, u1);
				Lt_Sphere_Bounds(c[1][1], w[1], radius, fx.projA.y, fx.projA.w / fx.projB.y, t0, t1);
				if (u0 < x0) x0 = u0;
				if (u1 > x1) x1 = u1;
				if (t0 < y0) y0 = t0;
				if (t1 > y1) y1 = t1;
			}
			x0 -= pad_x;  x1 += pad_x;  y0 -= pad_y;  y1 += pad_y;
			if (x0 < -1.0f) x0 = -1.0f;
			if (y0 < -1.0f) y0 = -1.0f;
			if (x1 > 1.0f) x1 = 1.0f;
			if (y1 > 1.0f) y1 = 1.0f;
			if (x0 >= x1 || y0 >= y1) continue;
		}
		Item& it = items[n++];
		it.x = c[0][0]; it.y = c[0][1]; it.z = c[0][2]; it.radius = radius;
		for (int k = 0; k < 3; ++k) it.axis[k] = (ends == 2) ? c[1][k] - c[0][k] : 0.0f;
		it.axis[3] = (ends == 2) ? 1.0f / (length * length) : 0.0f;
		it.r = l.r; it.g = l.g; it.b = l.b;
		it.index = i;
		it.score = Lt_Score(l, length);
		it.rect[0] = x0;  it.rect[1] = y1;  it.rect[2] = x1;  it.rect[3] = y0;
	}
	// Strongest first (few items, insertion sort).
	for (unsigned i = 1; i < n; ++i) {
		const Item key = items[i];
		unsigned j = i;
		while (j > 0 && items[j - 1].score < key.score) { items[j] = items[j - 1]; --j; }
		items[j] = key;
	}
	if (n > RENDER_MAX_DYNAMIC_LIGHTS) n = RENDER_MAX_DYNAMIC_LIGHTS;
	for (unsigned i = 0; i < n; ++i) {
		const Item& it = items[i];
		Fx_Set_Float4(out.pos[i], it.x, it.y, it.z, it.radius);
		Fx_Set_Float4(out.color[i], it.r, it.g, it.b, 0.0f);
		Fx_Set_Float4(out.rect[i], it.rect[0], it.rect[1], it.rect[2], it.rect[3]);
		Fx_Set_Float4(out.axis[i], it.axis[0], it.axis[1], it.axis[2], it.axis[3]);
		if (source) source[i] = it.index;
	}
	return n;
}

bool RenderCore::Lt_Ensure_Shaders()
{
	if (M->lt_vs) return true;
	if (M->lt_failed || !M->device) return false;
	unsigned length = 0;
	char* source = Load_Shader_Source("lights.vs.hlsl", &length);
	GpuBlob* code = nullptr;
	if (source && SUCCEEDED(Compile_FFP_Shader(source, length, "lights.vs.hlsl", nullptr, "vs_4_0", &code)) && code)
		M->device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &M->lt_vs);
	if (code) code->Release();
	delete[] source;
	static const char* const passes[2] = { "0", "1" };
	bool ok = M->lt_vs != nullptr;
	for (int i = 0; i < 2 && ok; ++i) {
		const GPU_SHADER_MACRO macros[] = { { "LIGHT_PASS", passes[i] }, { nullptr, nullptr } };
		M->lt_ps[i] = Fx_Create_Pixel_Shader(M->device, "lights.ps.hlsl", macros);
		ok = M->lt_ps[i] != nullptr;
	}
	if (!ok) {
		WWDEBUG_SAY(("Dynamic lights: the light pass does not compile, lights on the finished image instead\n"));
		Lt_Release_Shaders();
		M->lt_failed = true;
	}
	return ok;
}

bool RenderCore::Lt_Ensure_Targets()
{
	if (M->lt_sum_tex && M->lt_scene_format != M->scene_format) Lt_Release_Targets();
	if (M->lt_sum_tex) return true;
	GPU_TEXTURE2D_DESC td;
	::ZeroMemory(&td, sizeof(td));
	td.Width = M->scene_width; td.Height = M->scene_height; td.MipLevels = 1; td.ArraySize = 1;
	td.Format = GPU_FORMAT_R11G11B10_FLOAT;
	td.SampleDesc.Count = 1;
	td.Usage = GPU_USAGE_DEFAULT;
	td.BindFlags = GPU_BIND_RENDER_TARGET | GPU_BIND_SHADER_RESOURCE;
	bool ok = SUCCEEDED(M->device->CreateTexture2D(&td, nullptr, &M->lt_sum_tex)) &&
		SUCCEEDED(M->device->CreateRenderTargetView(M->lt_sum_tex, nullptr, &M->lt_sum_rtv)) &&
		SUCCEEDED(M->device->CreateShaderResourceView(M->lt_sum_tex, nullptr, &M->lt_sum_srv));
	td.Format = M->scene_format;
	td.BindFlags = GPU_BIND_SHADER_RESOURCE;
	ok = ok && SUCCEEDED(M->device->CreateTexture2D(&td, nullptr, &M->lt_scene_tex)) &&
		SUCCEEDED(M->device->CreateShaderResourceView(M->lt_scene_tex, nullptr, &M->lt_scene_srv));
	if (!ok) {
		Lt_Release_Targets();
		M->lt_failed = true;
		return false;
	}
	M->lt_scene_format = M->scene_format;
	return true;
}

bool RenderCore::Lt_Ensure_Ray_Shaders()
{
	if (M->lt_ray_ps[0] && M->lt_ray_ps[1]) return true;
	if (M->lt_ray_failed || !M->device) return false;
	static const GPU_SHADER_MACRO ray_macros[] = { { "LIGHT_PASS", "0" }, { "LIGHT_RAYQUERY", "1" }, { nullptr, nullptr } };
	static const GPU_SHADER_MACRO blur_macros[] = { { "LIGHT_PASS", "1" }, { "LIGHT_BLUR", "1" }, { nullptr, nullptr } };
	M->lt_ray_ps[0] = Fx_Create_Pixel_Shader(M->device, "lights.ps.hlsl", ray_macros, "ps_5_0");
	M->lt_ray_ps[1] = M->lt_ray_ps[0] ? Fx_Create_Pixel_Shader(M->device, "lights.ps.hlsl", blur_macros) : nullptr;
	if (M->lt_ray_ps[1]) return true;
	WWDEBUG_SAY(("Dynamic lights: lights.ps.hlsl with LIGHT_RAYQUERY does not compile, lights without shadows\n"));
	Gpu_Release(M->lt_ray_ps[0]);
	M->lt_ray_failed = true;
	return false;
}

bool RenderCore::Lt_Ensure_Ray_Target()
{
	if (M->lt_shadowed_tex) return true;
	GPU_TEXTURE2D_DESC td;
	::ZeroMemory(&td, sizeof(td));
	td.Width = M->scene_width; td.Height = M->scene_height; td.MipLevels = 1; td.ArraySize = 1;
	td.Format = GPU_FORMAT_R11G11B10_FLOAT;
	td.SampleDesc.Count = 1;
	td.Usage = GPU_USAGE_DEFAULT;
	td.BindFlags = GPU_BIND_RENDER_TARGET | GPU_BIND_SHADER_RESOURCE;
	if (SUCCEEDED(M->device->CreateTexture2D(&td, nullptr, &M->lt_shadowed_tex)) &&
		SUCCEEDED(M->device->CreateRenderTargetView(M->lt_shadowed_tex, nullptr, &M->lt_shadowed_rtv)) &&
		SUCCEEDED(M->device->CreateShaderResourceView(M->lt_shadowed_tex, nullptr, &M->lt_shadowed_srv))) return true;
	Gpu_Release(M->lt_shadowed_srv);
	Gpu_Release(M->lt_shadowed_rtv);
	Gpu_Release(M->lt_shadowed_tex);
	M->lt_ray_failed = true;
	return false;
}

bool RenderCore::Lt_Prepare_Rays(FFPDynLightsCB& cb, const unsigned* source, unsigned count)
{
	WW3DMatrixRaw inverse;
	if (!M->rt_top || !Rt_Lights_Wanted() || !Lt_Ensure_Ray_Shaders() || !Lt_Ensure_Ray_Target() || !Mat_Inverse(M->fx_view, inverse)) {
		M->lt_chosen_count = 0;
		return false;
	}
	const RenderEffectSettings& fx = RenderDevice::Get_Effect_Settings();
	RtLightRank ranks[FFP_DYN_LIGHTS];
	bool chosen[FFP_DYN_LIGHTS];
	for (unsigned i = 0; i < count; ++i) {
		const RenderDynamicLight& l = M->dl_lights[source[i]];
		const RtLightRank rank = { l.x + 0.5f * l.ax, l.y + 0.5f * l.ay, l.z + 0.5f * l.az, l.radius, Lt_Score(l, Lt_Length(l)) };
		ranks[i] = rank;
	}
	const unsigned taken = Rt_Choose_Lights(ranks, count, fx.rt_lights, M->lt_chosen, M->lt_chosen_count, chosen);
	M->lt_chosen_count = 0;
	for (unsigned i = 0; i < count; ++i) {
		if (!chosen[i]) continue;
		float ball = ranks[i].radius * LT_SOURCE_SHARE;
		if (ball < LT_SOURCE_MIN) ball = LT_SOURCE_MIN;
		if (ball > LT_SOURCE_MAX) ball = LT_SOURCE_MAX;
		const RenderDynamicLight& l = M->dl_lights[source[i]];
		Fx_Set_Float4(cb.source[i], l.x, l.y, l.z, ball);
		M->lt_chosen[M->lt_chosen_count++] = ranks[i];
	}
	cb.viewToWorld = inverse;
	// The rendered tessellated terrain lies up to its largest displacement off the triangles in the scene.
	const float lift = M->tt_drawn ? Tt_Max_Displacement(fx, M->tt_rock_amp) : 0.0f;
	Fx_Set_Float4(cb.ray, LT_NORMAL_OFFSET, LT_NORMAL_OFFSET_FAR, lift, (M->rt_ground_instances > 0) ? 1.0f : 0.0f);
	M->lt_stat_shadowed += taken;
	M->lt_stat_passes += 1.0;
	return taken > 0;
}

void RenderCore::Lt_Release_Targets()
{
	Gpu_Release(M->lt_shadowed_srv);
	Gpu_Release(M->lt_shadowed_rtv);
	Gpu_Release(M->lt_shadowed_tex);
	Gpu_Release(M->lt_sum_srv);
	Gpu_Release(M->lt_sum_rtv);
	Gpu_Release(M->lt_sum_tex);
	Gpu_Release(M->lt_scene_srv);
	Gpu_Release(M->lt_scene_tex);
}

void RenderCore::Lt_Release_Shaders()
{
	Gpu_Release(M->lt_vs);
	for (int i = 0; i < 2; ++i) Gpu_Release(M->lt_ps[i]);
	for (int i = 0; i < 2; ++i) Gpu_Release(M->lt_ray_ps[i]);
}

void RenderCore::Lt_Run()
{
	if (!M->dl_count || !Lights_In_Scene_Pass() || !M->fx_depth_valid || !M->fx_depth_handle) return;
	FFPDynLightsCB cb;
	::ZeroMemory(&cb, sizeof(cb));
	unsigned source[FFP_DYN_LIGHTS];
	const unsigned count = Lt_Build(cb, source);
	Pa_Take_Lights(source, count);
	if (!count || !Lt_Ensure_Shaders() || !Lt_Ensure_Targets() || !Lt_Ensure_Buffer()) return;
	Fx_Set_Float4(cb.info, (float)count, RenderDevice::Get_Effect_Settings().lights, 0.0f, 0.0f);

	// Pixels the lights can reach: only these are copied and lit.
	float x0 = 1.0f, y0 = 1.0f, x1 = -1.0f, y1 = -1.0f;
	for (unsigned i = 0; i < count; ++i) {
		const FFPFloat4& r = cb.rect[i];
		if (r.x < x0) x0 = r.x;
		if (r.w < y0) y0 = r.w;
		if (r.z > x1) x1 = r.z;
		if (r.y > y1) y1 = r.y;
	}
	const WW3DViewport& view = M->viewport;
	const float half_w = 0.5f * (float)view.Width, half_h = 0.5f * (float)view.Height;
	const unsigned left = view.X + (unsigned)((x0 + 1.0f) * half_w);
	const unsigned top = view.Y + (unsigned)((1.0f - y1) * half_h);
	unsigned right = view.X + (unsigned)ceilf((x1 + 1.0f) * half_w);
	unsigned bottom = view.Y + (unsigned)ceilf((1.0f - y0) * half_h);
	if (right > view.X + view.Width) right = view.X + view.Width;
	if (bottom > view.Y + view.Height) bottom = view.Y + view.Height;
	if (right > M->scene_width) right = M->scene_width;
	if (bottom > M->scene_height) bottom = M->scene_height;
	if (left >= right || top >= bottom) return;

	const bool rays = Lt_Prepare_Rays(cb, source, count);
	GpuContext* c = M->context;
	Fx_Timestamp(Fx_Ts_Begin(FX_RANGE_LIGHTS));
	Upload_Constant_Buffer(c, M->fx_light_cb, &cb, sizeof(cb));
	if (M->fx_cb_dirty) Fx_Upload_Constants();
	if (M->sample_count > 1)
		c->ResolveSubresource(M->lt_scene_tex, 0, M->scene_color, 0, M->scene_format);
	else {
		GPU_BOX box;
		box.left = left;  box.top = top;  box.front = 0;
		box.right = right;  box.bottom = bottom;  box.back = 1;
		c->CopySubresourceRegion(M->lt_scene_tex, 0, left, top, 0, M->scene_color, 0, &box);
	}

	// Light sum: one rectangle per light over the 3D viewport.
	const FLOAT black[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	GpuShaderResourceView* depth[2] = { nullptr, M->fx_depth_handle->srv };
	GpuShaderResourceView* nulls[2] = { nullptr, nullptr };
	GpuRenderTargetView* sums[2] = { M->lt_sum_rtv, M->lt_shadowed_rtv };
	c->PSSetShaderResources(0, 2, nulls);
	c->ClearRenderTargetView(M->lt_sum_rtv, black);
	if (rays) c->ClearRenderTargetView(M->lt_shadowed_rtv, black);
	c->OMSetRenderTargets(rays ? 2 : 1, sums, nullptr);
	if (rays) M->device->Ray_Tracing()->SetAccelerationStructure(M->rt_top);
	GPU_VIEWPORT v;
	v.TopLeftX = (FLOAT)view.X;  v.TopLeftY = (FLOAT)view.Y;
	v.Width = (FLOAT)view.Width;  v.Height = (FLOAT)view.Height;
	v.MinDepth = 0.0f;  v.MaxDepth = 1.0f;
	c->RSSetViewports(1, &v);
	c->IASetInputLayout(nullptr);
	c->IASetPrimitiveTopology(GPU_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	c->VSSetShader(M->lt_vs, nullptr, 0);
	c->VSSetConstantBuffers(RENDER_SLOT_CB_DYN_LIGHTS, 1, &M->fx_light_cb);
	c->PSSetShader(rays ? M->lt_ray_ps[0] : M->lt_ps[0], nullptr, 0);
	c->PSSetConstantBuffers(RENDER_SLOT_CB_EFFECTS, 1, &M->fx_cb);
	c->PSSetConstantBuffers(RENDER_SLOT_CB_DYN_LIGHTS, 1, &M->fx_light_cb);
	c->PSSetShaderResources(0, 2, depth);
	c->OMSetBlendState(M->fx_blend_add, nullptr, 0xFFFFFFFF);
	c->OMSetDepthStencilState(M->fx_depth_off, 0);
	c->RSSetState(M->fx_raster);
	c->Draw(6 * count, 0);
	number_of_API_calls += 18;

	WW3DViewport lit;
	lit.X = left;  lit.Y = top;  lit.Width = right - left;  lit.Height = bottom - top;  lit.MinZ = 0.0f;  lit.MaxZ = 1.0f;
	if (rays) {
		M->device->Ray_Tracing()->SetAccelerationStructure(nullptr);
		c->OMSetRenderTargets(0, nullptr, nullptr);		// the sums turn from targets into sources
		GpuShaderResourceView* extra[2] = { M->lt_shadowed_srv, M->fx_depth_handle->srv };
		c->PSSetShaderResources(2, 2, extra);
		number_of_API_calls += 5;
	}
	Fx_Full_Screen_Pass(M->scene_rtv, lit, rays ? M->lt_ray_ps[1] : M->lt_ps[1], M->lt_sum_srv, M->lt_scene_srv, M->fx_blend_add);
	if (rays) c->PSSetShaderResources(2, 2, nulls);
	Fx_Restore_Bindings();
	Fx_Timestamp(Fx_Ts_End(FX_RANGE_LIGHTS));
}
