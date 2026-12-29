/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
**	Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// rendercore_rtselftest.cpp -- ray tracing self-test: small scenes through GpuRayTracing, one ray per pixel of a 16x16
// target (rtselftest.ps.hlsl), read back and compared with the expected picture:
//   1  one triangle, instance transform, id and mask
//   2  as many instances as a frame can hold (RT_INSTANCE_MAX), the last ones nearest
//   3  the color of hits as on reflecting water, through the shader code of the water: a cutout, a textured surface and
//      the ground. Left out where shaders cannot read memory by address: there are no reflections either
// The result is a line for the runner log (RenderCore::Get_Device_Statistics).

#include "rendercore_internal.h"
#include "rendercb.h"
#include "renderslots.h"
#include "rtclassify.h"
#include <stdarg.h>
#include <vector>

namespace {

const unsigned TARGET_SIZE = 16;
const unsigned INSTANCE_ID = 7;
const unsigned INSTANCE_MASK = 1;

template <class T> void Release_Object(T*& object)
{
	if (object) object->Release();
	object = nullptr;
}

/// Everything a picture creates; released when it is done, whatever the result.
struct Objects
{
	GpuBuffer*				vertices = nullptr;
	GpuBuffer*				indices = nullptr;
	GpuBuffer*				constants = nullptr;
	GpuAccelStructure*		bottom = nullptr;
	GpuAccelStructure*		top = nullptr;
	GpuTexture2D*			atlas = nullptr;
	GpuShaderResourceView*	atlas_view = nullptr;
	GpuTexture2D*			target = nullptr;
	GpuRenderTargetView*	target_view = nullptr;
	GpuTexture2D*			staging = nullptr;
	GpuPixelShader*			shader = nullptr;

	~Objects()
	{
		Release_Object(shader);
		Release_Object(staging);
		Release_Object(target_view);
		Release_Object(target);
		Release_Object(atlas_view);
		Release_Object(atlas);
		Release_Object(top);
		Release_Object(bottom);
		Release_Object(constants);
		Release_Object(indices);
		Release_Object(vertices);
	}
};

/// A read back pixel is blue, green, red, alpha.
struct Picture
{
	unsigned char	bgra[TARGET_SIZE][TARGET_SIZE][4];
};

/// Writes the reason of a failure and returns false.
bool Fail(char (&reason)[120], const char* format, ...)
{
	va_list args;
	va_start(args, format);
	_vsnprintf_s(reason, sizeof(reason), _TRUNCATE, format, args);
	va_end(args);
	return false;
}

bool Is_Color(const unsigned char* bgra, int red, int green, int blue, int tolerance)
{
	const int d[3] = { bgra[2] - red, bgra[1] - green, bgra[0] - blue };
	for (int k = 0; k < 3; ++k)
		if (d[k] < -tolerance || d[k] > tolerance) return false;
	return true;
}

/// Compares a pixel; false with the reason if it differs.
bool Check(char (&reason)[120], const Picture& picture, const char* name, unsigned x, unsigned y, int red, int green, int blue, int tolerance = 1)
{
	const unsigned char* const bgra = picture.bgra[y][x];
	if (Is_Color(bgra, red, green, blue, tolerance)) return true;
	return Fail(reason, "%s: pixel (%u,%u) is %u,%u,%u, expected %d,%d,%d", name, x, y, static_cast<unsigned>(bgra[2]),
		static_cast<unsigned>(bgra[1]), static_cast<unsigned>(bgra[0]), red, green, blue);
}

/// A structure of one triangle, with 16 bit indices.
bool Create_Triangle(char (&reason)[120], GpuDevice* device, const void* vertices, unsigned stride, Objects& o)
{
	static const unsigned short triangle[4] = { 0, 1, 2, 0 };
	GPU_BUFFER_DESC bd;
	::ZeroMemory(&bd, sizeof(bd));
	bd.Usage = GPU_USAGE_DEFAULT;
	bd.ByteWidth = 3 * stride;
	bd.BindFlags = GPU_BIND_VERTEX_BUFFER;
	GPU_SUBRESOURCE_DATA data = { vertices, 0, 0 };
	if (FAILED(device->CreateBuffer(&bd, &data, &o.vertices))) return Fail(reason, "vertex buffer");
	bd.ByteWidth = sizeof(triangle);
	bd.BindFlags = GPU_BIND_INDEX_BUFFER;
	data.pSysMem = triangle;
	if (FAILED(device->CreateBuffer(&bd, &data, &o.indices))) return Fail(reason, "index buffer");

	GPU_RT_GEOMETRY_DESC geometry;
	::ZeroMemory(&geometry, sizeof(geometry));
	geometry.vb = o.vertices;
	geometry.vb_stride = stride;
	geometry.vertex_count = 3;
	geometry.ib = o.indices;
	geometry.index_format = GPU_FORMAT_R16_UINT;
	geometry.index_count = 3;
	geometry.flags = GPU_RT_GEOMETRY_OPAQUE;
	const HRESULT hr = device->Ray_Tracing()->CreateBottomLevel(&geometry, &o.bottom);
	if (FAILED(hr) || !o.bottom) return Fail(reason, "bottom level 0x%08X", static_cast<unsigned>(hr));
	return true;
}

GPU_RT_INSTANCE Instance(GpuAccelStructure* bottom, unsigned id, unsigned mask, float scale, float x, float y, float z)
{
	GPU_RT_INSTANCE instance;
	::ZeroMemory(&instance, sizeof(instance));
	instance.blas = bottom;
	instance.transform[0][0] = instance.transform[1][1] = instance.transform[2][2] = scale;
	instance.transform[0][3] = x;
	instance.transform[1][3] = y;
	instance.transform[2][3] = z;
	instance.id = id;
	instance.mask = mask;
	return instance;
}

// Triangle in the z = 0 plane
const float SMALL_TRIANGLE[9] = { 0.0f, 0.0f, 0.0f,  0.5f, 0.0f, 0.0f,  0.0f, 0.5f, 0.0f };

}  // namespace

void RenderCore::Rt_Self_Test()
{
	M->rt_self_test_done = true;
	GpuRayTracing* rt = M->device ? M->device->Ray_Tracing() : nullptr;
	if (!rt) {
		_snprintf_s(M->rt_status, sizeof(M->rt_status), _TRUNCATE, "RAYTRACING not used (%s)",
			M->device ? M->device->Ray_Tracing_Reason() : "no device");
		WWDEBUG_SAY(("Render: %s\n", M->rt_status));
		return;
	}

	char reason[120] = "";

	// Builds the scene of the instances, draws the picture with its shader variant and reads it back.
	const auto draw = [&](Objects& o, const char* variant, const GPU_RT_INSTANCE* instances, unsigned count, Picture& picture) -> bool {
		const HRESULT hr = rt->BuildTopLevel(instances, count, &o.top);
		if (FAILED(hr) || !o.top) return Fail(reason, "picture %s: top level 0x%08X", variant, static_cast<unsigned>(hr));

		GPU_TEXTURE2D_DESC td;
		::ZeroMemory(&td, sizeof(td));
		td.Width = td.Height = TARGET_SIZE;
		td.MipLevels = td.ArraySize = 1;
		td.Format = GPU_FORMAT_B8G8R8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = GPU_USAGE_DEFAULT;
		td.BindFlags = GPU_BIND_RENDER_TARGET;
		if (FAILED(M->device->CreateTexture2D(&td, nullptr, &o.target)) ||
			FAILED(M->device->CreateRenderTargetView(o.target, nullptr, &o.target_view))) {
			return Fail(reason, "target");
		}
		td.Usage = GPU_USAGE_STAGING;
		td.BindFlags = 0;
		td.CPUAccessFlags = GPU_CPU_ACCESS_READ;
		if (FAILED(M->device->CreateTexture2D(&td, nullptr, &o.staging))) return Fail(reason, "readback texture");

		const GPU_SHADER_MACRO macros[] = { { "RAYQUERY_SELFTEST", variant }, { nullptr, nullptr } };
		o.shader = Fx_Create_Pixel_Shader(M->device, "rtselftest.ps.hlsl", macros, "ps_5_0");
		if (!o.shader) return Fail(reason, "picture %s: pixel shader", variant);

		WW3DViewport vp;
		vp.X = vp.Y = 0;
		vp.Width = vp.Height = TARGET_SIZE;
		vp.MinZ = 0.0f;
		vp.MaxZ = 1.0f;
		rt->SetAccelerationStructure(o.top);
		if (o.constants) M->context->PSSetConstantBuffers(RENDER_SLOT_CB_REFLECTION, 1, &o.constants);
		if (o.atlas_view) M->context->PSSetShaderResources(RENDER_SLOT_T_REFLECTION, 1, &o.atlas_view);
		Fx_Full_Screen_Pass(o.target_view, vp, o.shader, nullptr, nullptr, M->fx_blend_all);
		GpuBuffer* const no_constants = nullptr;
		GpuShaderResourceView* const no_view = nullptr;
		if (o.constants) M->context->PSSetConstantBuffers(RENDER_SLOT_CB_REFLECTION, 1, &no_constants);
		if (o.atlas_view) M->context->PSSetShaderResources(RENDER_SLOT_T_REFLECTION, 1, &no_view);
		rt->SetAccelerationStructure(nullptr);
		Fx_Restore_Bindings();

		M->context->CopyResource(o.staging, o.target);
		GPU_MAPPED_SUBRESOURCE mapped;
		if (FAILED(M->context->Map(o.staging, 0, GPU_MAP_READ, 0, &mapped))) return Fail(reason, "readback");
		for (unsigned y = 0; y < TARGET_SIZE; ++y)
			::memcpy(picture.bgra[y], static_cast<const unsigned char*>(mapped.pData) + y * mapped.RowPitch, sizeof(picture.bgra[y]));
		M->context->Unmap(o.staging, 0);
		return true;
	};

	const auto one_triangle = [&]() -> bool {
		Objects o;
		Picture picture;
		if (!Create_Triangle(reason, M->device, SMALL_TRIANGLE, 3 * sizeof(float), o)) return false;
		const GPU_RT_INSTANCE instance = Instance(o.bottom, INSTANCE_ID, INSTANCE_MASK, 1.0f, 0.25f, 0.25f, 0.0f);
		if (!draw(o, "1", &instance, 1, picture)) return false;
		// Left half (ray mask 1): hit where the moved triangle covers the pixel centre; the diagonal edge is not judged.
		// Right half (ray mask 2): nothing, the instance mask is 1.
		for (unsigned y = 0; y < TARGET_SIZE; ++y) {
			for (unsigned x = 0; x < TARGET_SIZE; ++x) {
				if (x < TARGET_SIZE / 2 && x + y == TARGET_SIZE - 1) continue;
				const bool hit = x < TARGET_SIZE / 2 && x >= 4 && y >= 4 && x + y < TARGET_SIZE - 1;
				if (!(hit ? Check(reason, picture, "triangle", x, y, 255, INSTANCE_ID, 0) : Check(reason, picture, "triangle", x, y, 0, 0, 255)))
					return false;
			}
		}
		return true;
	};

	const auto many_instances = [&]() -> bool {
		const unsigned PIXELS = TARGET_SIZE * TARGET_SIZE;
		const unsigned LAYERS = static_cast<unsigned>(RT_INSTANCE_MAX) / PIXELS;
		static_assert(static_cast<unsigned>(RT_INSTANCE_MAX) % (TARGET_SIZE * TARGET_SIZE) == 0, "every pixel has the same number of instances");
		Objects o;
		Picture picture;
		if (!Create_Triangle(reason, M->device, SMALL_TRIANGLE, 3 * sizeof(float), o)) return false;
		// A triangle within each pixel, over its centre; each layer lies in front of the one before it.
		std::vector<GPU_RT_INSTANCE> instances;
		instances.reserve(RT_INSTANCE_MAX);
		const float cell = 1.0f / static_cast<float>(TARGET_SIZE);
		for (unsigned layer = 0; layer < LAYERS; ++layer)
			for (unsigned pixel = 0; pixel < PIXELS; ++pixel)
				instances.push_back(Instance(o.bottom, layer * PIXELS + pixel, RT_MASK_OBJECTS, 1.5f * cell,
					(static_cast<float>(pixel % TARGET_SIZE) + 0.25f) * cell, (static_cast<float>(pixel / TARGET_SIZE) + 0.25f) * cell,
					static_cast<float>(LAYERS - layer) * 0.1f));
		if (!draw(o, "2", instances.data(), static_cast<unsigned>(instances.size()), picture)) return false;
		for (unsigned y = 0; y < TARGET_SIZE; ++y)
			for (unsigned x = 0; x < TARGET_SIZE; ++x)
				if (!Check(reason, picture, "instances", x, y, static_cast<int>(LAYERS - 1), static_cast<int>(y * TARGET_SIZE + x), 0, 0)) return false;
		return true;
	};

	const auto reflected_colors = [&]() -> bool {
		struct Vertex { float x, y, z, u, v; unsigned color; };
		static const Vertex vertices[3] = {		// covers the whole target; the vertex color halves red
			{ 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0xFF80FFFFu }, { 2.0f, 0.0f, 0.0f, 2.0f, 0.0f, 0xFF80FFFFu }, { 0.0f, 2.0f, 0.0f, 0.0f, 2.0f, 0xFF80FFFFu } };
		const unsigned UV_AT = 12, COLOR_AT = 20, NO_ELEMENT = 0xFFFF, FLAG_GROUND = 1, ALPHA_REF = 128u << 8;		// as in reflection.hlsli
		Objects o;
		Picture picture;
		if (!Create_Triangle(reason, M->device, vertices, sizeof(Vertex), o)) return false;

		// An atlas of 2x2 cells: 0 ground, 1 the cutout with a transparent right half, 2 the surface behind it
		const unsigned CELL = 4, EDGE = 2 * CELL;
		unsigned texels[EDGE * EDGE];
		for (unsigned y = 0; y < EDGE; ++y)
			for (unsigned x = 0; x < EDGE; ++x)
				texels[y * EDGE + x] = (y >= CELL) ? 0xFFF0783Cu : (x < CELL) ? 0xFF0ADC5Au : (x < CELL + CELL / 2) ? 0xFFC86432u : 0x00C86432u;
		GPU_TEXTURE2D_DESC td;
		::ZeroMemory(&td, sizeof(td));
		td.Width = td.Height = EDGE;
		td.MipLevels = td.ArraySize = 1;
		td.Format = GPU_FORMAT_B8G8R8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = GPU_USAGE_DEFAULT;
		td.BindFlags = GPU_BIND_SHADER_RESOURCE;
		const GPU_SUBRESOURCE_DATA data = { texels, EDGE * sizeof(unsigned), 0 };
		if (FAILED(M->device->CreateTexture2D(&td, &data, &o.atlas)) ||
			FAILED(M->device->CreateShaderResourceView(o.atlas, nullptr, &o.atlas_view))) {
			return Fail(reason, "atlas");
		}

		// The cutout in front, the surface behind it in the lower half, the ground behind both
		GPU_RT_INSTANCE instances[3] = { Instance(o.bottom, 0, RT_MASK_CUTOUTS, 1.0f, 0.0f, 0.0f, 0.0f),
			Instance(o.bottom, 1, RT_MASK_OBJECTS, 1.0f, 0.0f, 0.5f, 1.0f), Instance(o.bottom, 2, RT_MASK_GROUND, 1.0f, 0.0f, 0.0f, 2.0f) };
		instances[0].flags = GPU_RT_INSTANCE_CUTOUT | GPU_RT_INSTANCE_TWO_SIDED;
		RenderReflectionRecord records[3];
		::ZeroMemory(records, sizeof(records));
		for (unsigned i = 0; i < 3; ++i) {
			UINT64 at = 0, indices = 0;
			if (!rt->Geometry_Address(o.bottom, o.vertices, o.indices, &at, &indices)) return Fail(reason, "address of the triangle");
			records[i].vertices = at;
			records[i].indices = indices;
			records[i].stride = sizeof(Vertex);
			records[i].thumbnail = i + 1;
			for (int k = 0; k < 3; ++k) records[i].ambient[k] = 1.0f;
		}
		records[0].elements = UV_AT | (NO_ELEMENT << 16);
		records[0].flags = ALPHA_REF;
		records[0].ambient[0] = 0.5f;
		records[1].elements = UV_AT | (COLOR_AT << 16);
		records[1].ambient[2] = 0.5f;
		records[2].flags = FLAG_GROUND;
		UINT64 table = 0;
		if (!rt->Frame_Data(records, sizeof(records), &table)) return Fail(reason, "instance records");

		FFPReflectionCB cb;
		::ZeroMemory(&cb, sizeof(cb));
		cb.table[0] = static_cast<unsigned>(table & 0xFFFFFFFFu);
		cb.table[1] = static_cast<unsigned>(table >> 32);
		cb.table[2] = 3;
		Fx_Set_Float4(cb.ray, 10.0f, 0.0f, 0.0001f, 0.0f);
		Fx_Set_Float4(cb.atlas, static_cast<float>(CELL), 2.0f, 1.0f / static_cast<float>(EDGE), static_cast<float>(CELL));
		o.constants = Create_Constant_Buffer(M->device, sizeof(cb));
		if (!o.constants) return Fail(reason, "constants");
		Upload_Constant_Buffer(M->context, o.constants, &cb, sizeof(cb));

		if (!draw(o, "3", instances, 3, picture)) return false;
		for (unsigned y = 0; y < TARGET_SIZE; ++y) {
			if (y == TARGET_SIZE / 2) continue;				// next to the edge of the surface
			for (unsigned x = 0; x < TARGET_SIZE; ++x) {
				if (x >= 6 && x <= 9) continue;				// the filter mixes the halves of the cutout
				if (x >= 10 && y > TARGET_SIZE / 2) {
					if (!Check(reason, picture, "surface", x, y, 120, 120, 30, 2)) return false;
				}
				else if (x >= 10) {
					if (!Check(reason, picture, "ground", x, y, 10, 220, 90, 2)) return false;
				}
				else if (!Check(reason, picture, "cutout", x, y, 100, 100, 50, 2)) return false;
			}
		}
		return true;
	};

	const bool addresses = rt->Shader_Addresses();
	bool ok = Fx_Ensure_Resources();
	if (!ok) Fail(reason, "effect resources");
	ok = ok && one_triangle() && many_instances() && (!addresses || reflected_colors());

	if (ok) _snprintf_s(M->rt_status, sizeof(M->rt_status), _TRUNCATE, "RAYTRACING selftest ok (triangle, %u instances, %s)",
		static_cast<unsigned>(RT_INSTANCE_MAX), addresses ? "cutout and reflection" : "no reflection: shaders cannot read by address");
	else _snprintf_s(M->rt_status, sizeof(M->rt_status), _TRUNCATE, "RAYTRACING selftest failed (%s)", reason);
	WWDEBUG_SAY(("Render: %s\n", M->rt_status));
}
