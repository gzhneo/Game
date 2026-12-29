/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// RenderUnitTests.cpp ----------------------------------------------------------------------------
//
// Unit tests for the device-independent parts of the render backend. No Direct3D device, no
// window -- only the three translation units with pure conversions are linked:
//
//   renderformat.cpp  format mapping WW3DFormat/WW3D_FMT_* <-> DXGI and conversion of the
//                    formats that feature level 11.0 lacks
//   renderstates.cpp  state shadow -> D3D11 descriptions, declaration types, semantics,
//                    primitive topologies
//   renderfvf.cpp    FVF -> WW3DVertexElement[]
//   lightsources.cpp visible part of a beam, small lights as one, a wide cloud as several lights
//   rtclassify.cpp   which shadow casters go into the ray traced scene, the cache of their structures, the matrix layout
//   vulkanrequirements.cpp  what the Vulkan backend needs from a device and which device it takes
//   TerrainTileImage.cpp  terrain tile files (TGA, DDS) to BGRA; the DDS test files are encoded
//                    with DirectXTex
//
// Same structure as UnitTests: no framework, each test function returns true/false, main()
// collects the failures and returns them to ctest.
// ------------------------------------------------------------------------------------------------

#include "WW3D2/Common/renderformat.h"
#include "WW3D2/Material/ddsfile.h"
#include "WW3D2/Common/renderstates.h"
#include "WW3D2/Common/renderfvf.h"
#include "WW3D2/Common/lightsources.h"
#include "WW3D2/Common/rtclassify.h"
#include "WW3D2/Common/cloudfield.h"
#include "WW3D2/Common/snowfield.h"
#include "WW3D2/Common/skylight.h"
#include "WW3D2/Common/smokerecord.h"
#include "presentlayout.h"
#include "WW3D2/Buffers/drawpieces.h"
#include "WW3D2/Common/gpuadapter.h"
#include "WW3D2/Vulkan/vulkanrequirements.h"
#include "WW3D2/Vulkan/vulkanspirv.h"
#include "W3DDevice/GameClient/TerrainTileImage.h"

#include <DirectXTex.h>

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static int g_checks = 0;

#define CHECK(cond, ...) \
	do { \
		++g_checks; \
		if (!(cond)) { printf("    FAIL: "); printf(__VA_ARGS__); printf("\n"); return false; } \
	} while (0)

// ==================================================================================================
// Format mapping
// ==================================================================================================

static bool test_Format_Mapping(void)
{
	// The formats feature level 11.0 supports directly.
	CHECK(WW3DFormat_To_Gpu_Format(WW3D_FORMAT_A8R8G8B8) == GPU_FORMAT_B8G8R8A8_UNORM, "A8R8G8B8");
	CHECK(WW3DFormat_To_Gpu_Format(WW3D_FORMAT_X8R8G8B8) == GPU_FORMAT_B8G8R8X8_UNORM, "X8R8G8B8");
	CHECK(WW3DFormat_To_Gpu_Format(WW3D_FORMAT_R5G6B5)   == GPU_FORMAT_B5G6R5_UNORM,   "R5G6B5");
	CHECK(WW3DFormat_To_Gpu_Format(WW3D_FORMAT_A1R5G5B5) == GPU_FORMAT_B5G5R5A1_UNORM, "A1R5G5B5");
	CHECK(WW3DFormat_To_Gpu_Format(WW3D_FORMAT_A8)       == GPU_FORMAT_A8_UNORM,       "A8");
	CHECK(WW3DFormat_To_Gpu_Format(WW3D_FORMAT_U8V8)     == GPU_FORMAT_R8G8_SNORM,     "U8V8");
	CHECK(WW3DFormat_To_Gpu_Format(WW3D_FORMAT_DXT1)     == GPU_FORMAT_BC1_UNORM,      "DXT1");
	CHECK(WW3DFormat_To_Gpu_Format(WW3D_FORMAT_DXT3)     == GPU_FORMAT_BC2_UNORM,      "DXT3");
	CHECK(WW3DFormat_To_Gpu_Format(WW3D_FORMAT_DXT5)     == GPU_FORMAT_BC3_UNORM,      "DXT5");
	// DXT2/DXT4 are DXT3/DXT5 with premultiplied alpha; DXGI does not distinguish them.
	CHECK(WW3DFormat_To_Gpu_Format(WW3D_FORMAT_DXT2)     == GPU_FORMAT_BC2_UNORM,      "DXT2 as DXT3");
	CHECK(WW3DFormat_To_Gpu_Format(WW3D_FORMAT_DXT4)     == GPU_FORMAT_BC3_UNORM,      "DXT4 as DXT5");
	// BC7 as UNORM like the DXT formats (no sRGB, otherwise brightness changes)
	CHECK(WW3DFormat_To_Gpu_Format(WW3D_FORMAT_BC7)      == GPU_FORMAT_BC7_UNORM,      "BC7");

	// Formats without an equivalent report B8G8R8A8 AND require conversion -- both must agree,
	// otherwise the load path loads wrongly.
	const WW3DFormat converted[] = { WW3D_FORMAT_A4R4G4B4, WW3D_FORMAT_X1R5G5B5,
									 WW3D_FORMAT_L8, WW3D_FORMAT_A8L8, WW3D_FORMAT_R8G8B8 };
	for (unsigned i = 0; i < sizeof(converted) / sizeof(converted[0]); ++i) {
		CHECK(WW3DFormat_To_Gpu_Format(converted[i]) == GPU_FORMAT_B8G8R8A8_UNORM,
			  "converted format %u does not report B8G8R8A8", (unsigned)converted[i]);
		CHECK(Render_Format_Needs_Conversion(converted[i]),
			  "format %u should be reported as converted", (unsigned)converted[i]);
	}

	// Conversely: native formats must not be flagged for conversion.
	const WW3DFormat native[] = { WW3D_FORMAT_A8R8G8B8, WW3D_FORMAT_X8R8G8B8, WW3D_FORMAT_R5G6B5,
								  WW3D_FORMAT_A1R5G5B5, WW3D_FORMAT_A8, WW3D_FORMAT_U8V8,
								  WW3D_FORMAT_DXT1, WW3D_FORMAT_DXT3, WW3D_FORMAT_DXT5, WW3D_FORMAT_BC7 };
	for (unsigned i = 0; i < sizeof(native) / sizeof(native[0]); ++i) {
		CHECK(!Render_Format_Needs_Conversion(native[i]),
			  "format %u wrongly reported as converted", (unsigned)native[i]);
	}

	CHECK(WW3DFormat_To_Gpu_Format(WW3D_FORMAT_UNKNOWN) == GPU_FORMAT_UNKNOWN, "UNKNOWN");
	return true;
}

static bool test_Device_Format_Mapping(void)
{
	CHECK(Device_Format_To_Gpu_Format(WW3D_FMT_A8R8G8B8) == GPU_FORMAT_B8G8R8A8_UNORM, "FMT_A8R8G8B8");
	CHECK(Device_Format_To_Gpu_Format(WW3D_FMT_D24S8)    == GPU_FORMAT_D24_UNORM_S8_UINT, "FMT_D24S8");
	CHECK(Device_Format_To_Gpu_Format(WW3D_FMT_D16)      == GPU_FORMAT_D16_UNORM, "FMT_D16");

	// The reverse mapping must match the forward one, otherwise Get_Surface_Desc reports a wrong
	// format and the caller creates a texture with the wrong layout.
	const unsigned roundtrip[] = { WW3D_FMT_A8R8G8B8, WW3D_FMT_X8R8G8B8, WW3D_FMT_R5G6B5,
								   WW3D_FMT_A1R5G5B5, WW3D_FMT_A8, WW3D_FMT_V8U8,
								   WW3D_FMT_DXT1, WW3D_FMT_BC7, WW3D_FMT_D24S8, WW3D_FMT_D32, WW3D_FMT_D16 };
	for (unsigned i = 0; i < sizeof(roundtrip) / sizeof(roundtrip[0]); ++i) {
		const GPU_FORMAT dxgi = Device_Format_To_Gpu_Format(roundtrip[i]);
		CHECK(Gpu_Format_To_Device_Format(dxgi) == roundtrip[i],
			  "round trip of WW3D_FMT %u gave %u", roundtrip[i], Gpu_Format_To_Device_Format(dxgi));
	}
	return true;
}

// ==================================================================================================
// Format conversion -- the bit math that text rendering depends on
// ==================================================================================================

static bool test_Convert_A4R4G4B4(void)
{
	// Destination order is B,G,R,A (GPU_FORMAT_B8G8R8A8_UNORM).
	const unsigned short src[4] = { 0xFFFF, 0xF000, 0x0F00, 0x000F };
	unsigned char dst[16];
	CHECK(Render_Convert_Row_To_BGRA(WW3D_FORMAT_A4R4G4B4, (const unsigned char*)src, dst, 4), "conversion rejected");

	const unsigned char expect[16] = {
		255, 255, 255, 255,		// 0xFFFF: all full
		  0,   0,   0, 255,		// 0xF000: alpha only
		  0,   0, 255,   0,		// 0x0F00: red only
		255,   0,   0,   0 };	// 0x000F: blue only
	for (unsigned i = 0; i < 16; ++i) {
		CHECK(dst[i] == expect[i], "byte %u is %u, expected %u", i, dst[i], expect[i]);
	}
	return true;
}

static bool test_Convert_X1R5G5B5(void)
{
	const unsigned short src[2] = { 0x7FFF, 0x7C00 };
	unsigned char dst[8];
	CHECK(Render_Convert_Row_To_BGRA(WW3D_FORMAT_X1R5G5B5, (const unsigned char*)src, dst, 2), "conversion rejected");
	// 5 bits -> 8 bits via (x << 3) | (x >> 2): 31 -> 255, 0 -> 0. Alpha is always full.
	const unsigned char expect[8] = { 255, 255, 255, 255,   0, 0, 255, 255 };
	for (unsigned i = 0; i < 8; ++i) {
		CHECK(dst[i] == expect[i], "byte %u is %u, expected %u", i, dst[i], expect[i]);
	}
	return true;
}

static bool test_Convert_L8_A8L8(void)
{
	const unsigned char l8[2] = { 0x00, 0x80 };
	unsigned char dst[8];
	CHECK(Render_Convert_Row_To_BGRA(WW3D_FORMAT_L8, l8, dst, 2), "L8 rejected");
	CHECK(dst[0] == 0 && dst[1] == 0 && dst[2] == 0 && dst[3] == 255, "L8 Pixel 0");
	CHECK(dst[4] == 0x80 && dst[5] == 0x80 && dst[6] == 0x80 && dst[7] == 255, "L8 Pixel 1");

	// A8L8: luminance in the low byte, alpha in the high byte.
	const unsigned char a8l8[4] = { 0x40, 0x80,  0xFF, 0x00 };
	CHECK(Render_Convert_Row_To_BGRA(WW3D_FORMAT_A8L8, a8l8, dst, 2), "A8L8 rejected");
	CHECK(dst[0] == 0x40 && dst[1] == 0x40 && dst[2] == 0x40 && dst[3] == 0x80, "A8L8 Pixel 0");
	CHECK(dst[4] == 0xFF && dst[5] == 0xFF && dst[6] == 0xFF && dst[7] == 0x00, "A8L8 Pixel 1");
	return true;
}

static bool test_Convert_Rejects_Unsupported(void)
{
	unsigned char dst[8];
	const unsigned char src[8] = { 0 };
	// Native formats must not be converted here -- otherwise the load path would mangle data
	// that is already correct.
	CHECK(!Render_Convert_Row_To_BGRA(WW3D_FORMAT_A8R8G8B8, src, dst, 2), "A8R8G8B8 was converted");
	CHECK(!Render_Convert_Row_To_BGRA(WW3D_FORMAT_DXT1, src, dst, 2), "DXT1 was converted");
	return true;
}

static bool test_Convert_Image_Uses_Pitch(void)
{
	// Two L8 rows with padding (pitch 4 instead of 2): the padding must not be copied.
	const unsigned char src[8] = { 0x10, 0x20, 0xEE, 0xEE,
								   0x30, 0x40, 0xEE, 0xEE };
	unsigned char dst[16];
	::memset(dst, 0xCD, sizeof(dst));
	CHECK(Render_Convert_Image_To_BGRA(WW3D_FORMAT_L8, src, 4, dst, 8, 2, 2), "conversion rejected");
	CHECK(dst[0] == 0x10 && dst[4] == 0x20, "row 0 wrong");
	CHECK(dst[8] == 0x30 && dst[12] == 0x40, "row 1 wrong (pitch ignored)");
	return true;
}

// ==================================================================================================
// State mapping
// ==================================================================================================

static bool test_Cull_And_Fill(void)
{
	unsigned rs[RENDER_STATE_COUNT];
	::memset(rs, 0, sizeof(rs));
	GPU_RASTERIZER_DESC desc;

	// The WW3D cull mode (D3D9 semantics) names the side to discard. With
	// FrontCounterClockwise = FALSE "front" is clockwise, so WW3D_CULL_CW = CULL_FRONT. Swapping
	// this turns every model inside out -- the test pins the mapping.
	rs[WW3D_RS_CULLMODE] = WW3D_CULL_CW;
	rs[WW3D_RS_FILLMODE] = WW3D_FILL_SOLID;
	Render_Build_Rasterizer_Desc(rs, desc, false);
	CHECK(desc.CullMode == GPU_CULL_FRONT, "CULL_CW must be CULL_FRONT");
	CHECK(desc.FrontCounterClockwise == FALSE, "FrontCounterClockwise must stay FALSE");
	CHECK(desc.FillMode == GPU_FILL_SOLID, "FILL_SOLID");

	rs[WW3D_RS_CULLMODE] = WW3D_CULL_CCW;
	Render_Build_Rasterizer_Desc(rs, desc, false);
	CHECK(desc.CullMode == GPU_CULL_BACK, "CULL_CCW must be CULL_BACK");

	rs[WW3D_RS_CULLMODE] = WW3D_CULL_NONE;
	rs[WW3D_RS_FILLMODE] = WW3D_FILL_WIREFRAME;
	Render_Build_Rasterizer_Desc(rs, desc, false);
	CHECK(desc.CullMode == GPU_CULL_NONE, "CULL_NONE");
	CHECK(desc.FillMode == GPU_FILL_WIREFRAME, "FILL_WIREFRAME");

	// Multisampling only if the target supports it AND the state requests it.
	rs[WW3D_RS_MULTISAMPLEANTIALIAS] = 1;
	Render_Build_Rasterizer_Desc(rs, desc, false);
	CHECK(desc.MultisampleEnable == FALSE, "must stay off without a multisampled target");
	Render_Build_Rasterizer_Desc(rs, desc, true);
	CHECK(desc.MultisampleEnable == TRUE, "must be on with a multisampled target");
	return true;
}

static bool test_Blend_Alpha_Channel(void)
{
	unsigned rs[RENDER_STATE_COUNT];
	::memset(rs, 0, sizeof(rs));
	GPU_BLEND_DESC desc;

	// D3D11 allows only alpha factors for the alpha channel; the WW3D states (D3D9 semantics)
	// use color factors there, meaning their alpha part. Without this mapping CreateBlendState
	// rejects the state and nothing blends at all.
	rs[WW3D_RS_ALPHABLENDENABLE] = 1;
	rs[WW3D_RS_SRCBLEND]         = WW3D_BLEND_SRCCOLOR;
	rs[WW3D_RS_DESTBLEND]        = WW3D_BLEND_INVDESTCOLOR;
	rs[WW3D_RS_BLENDOP]          = WW3D_BLENDOP_ADD;
	rs[WW3D_RS_COLORWRITEENABLE] = 0x0F;
	Render_Build_Blend_Desc(rs, desc);

	CHECK(desc.RenderTarget[0].BlendEnable == TRUE, "BlendEnable");
	CHECK(desc.RenderTarget[0].SrcBlend  == GPU_BLEND_SRC_COLOR, "SrcBlend");
	CHECK(desc.RenderTarget[0].DestBlend == GPU_BLEND_INV_DEST_COLOR, "DestBlend");
	CHECK(desc.RenderTarget[0].SrcBlendAlpha  == GPU_BLEND_SRC_ALPHA, "SrcBlendAlpha must be alpha");
	CHECK(desc.RenderTarget[0].DestBlendAlpha == GPU_BLEND_INV_DEST_ALPHA, "DestBlendAlpha must be alpha");
	CHECK(desc.RenderTarget[0].RenderTargetWriteMask == 0x0F, "write mask");
	return true;
}

static bool test_Stencil_Masks_Are_Eight_Bit(void)
{
	unsigned rs[RENDER_STATE_COUNT];
	::memset(rs, 0, sizeof(rs));
	GPU_DEPTH_STENCIL_DESC desc;

	// The shadow paths pass 32-bit masks (0x80808080) and mean the low 8 bits -- the scene
	// target's stencil is 8 bits wide.
	rs[WW3D_RS_STENCILENABLE]    = 1;
	rs[WW3D_RS_STENCILMASK]      = 0x80808080;
	rs[WW3D_RS_STENCILWRITEMASK] = 0xFFFFFFFF;
	rs[WW3D_RS_STENCILFUNC]      = WW3D_CMP_GREATEREQUAL;
	rs[WW3D_RS_STENCILPASS]      = WW3D_STENCILOP_INCR;
	rs[WW3D_RS_STENCILFAIL]      = WW3D_STENCILOP_KEEP;
	rs[WW3D_RS_STENCILZFAIL]     = WW3D_STENCILOP_KEEP;
	Render_Build_Depth_Stencil_Desc(rs, desc);

	CHECK(desc.StencilReadMask  == 0x80, "read mask truncated to 8 bits");
	CHECK(desc.StencilWriteMask == 0xFF, "write mask truncated to 8 bits");
	CHECK(desc.FrontFace.StencilFunc == GPU_COMPARISON_GREATER_EQUAL, "comparison function");
	CHECK(desc.FrontFace.StencilPassOp == GPU_STENCIL_OP_INCR, "pass operation");
	// No two-sided stencil: both faces get the same ops (the shadow paths draw two passes with
	// different CULLMODE).
	CHECK(desc.BackFace.StencilFunc == desc.FrontFace.StencilFunc, "back face equals front face");
	CHECK(desc.BackFace.StencilPassOp == desc.FrontFace.StencilPassOp, "back face equals front face");
	return true;
}

static bool test_Sampler_Filter_And_LOD(void)
{
	unsigned ss[RENDER_SAMPLER_STATE_COUNT];
	::memset(ss, 0, sizeof(ss));
	GPU_SAMPLER_DESC desc;

	ss[WW3D_SAMP_MINFILTER] = WW3D_TEXF_LINEAR;
	ss[WW3D_SAMP_MAGFILTER] = WW3D_TEXF_LINEAR;
	ss[WW3D_SAMP_MIPFILTER] = WW3D_TEXF_LINEAR;
	ss[WW3D_SAMP_ADDRESSU]  = WW3D_TADDRESS_CLAMP;
	ss[WW3D_SAMP_ADDRESSV]  = WW3D_TADDRESS_WRAP;
	Render_Build_Sampler_Desc(ss, desc);
	CHECK(desc.Filter == GPU_FILTER_MIN_MAG_MIP_LINEAR, "trilinear");
	CHECK(desc.AddressU == GPU_TEXTURE_ADDRESS_CLAMP, "AddressU");
	CHECK(desc.AddressV == GPU_TEXTURE_ADDRESS_WRAP, "AddressV");

	ss[WW3D_SAMP_MIPFILTER] = WW3D_TEXF_POINT;
	Render_Build_Sampler_Desc(ss, desc);
	CHECK(desc.Filter == GPU_FILTER_MIN_MAG_LINEAR_MIP_POINT, "linear with point mip");

	ss[WW3D_SAMP_MINFILTER] = WW3D_TEXF_POINT;
	ss[WW3D_SAMP_MAGFILTER] = WW3D_TEXF_POINT;
	Render_Build_Sampler_Desc(ss, desc);
	CHECK(desc.Filter == GPU_FILTER_MIN_MAG_MIP_POINT, "point");

	ss[WW3D_SAMP_MINFILTER]     = WW3D_TEXF_ANISOTROPIC;
	ss[WW3D_SAMP_MAXANISOTROPY] = 16;
	Render_Build_Sampler_Desc(ss, desc);
	CHECK(desc.Filter == GPU_FILTER_ANISOTROPIC, "anisotropic");
	CHECK(desc.MaxAnisotropy == 16, "anisotropy level");

	// MIPFILTER_NONE means base level only. In D3D11 this becomes an upper LOD bound --
	// otherwise mip levels would be used that should not exist.
	::memset(ss, 0, sizeof(ss));
	ss[WW3D_SAMP_MINFILTER]   = WW3D_TEXF_LINEAR;
	ss[WW3D_SAMP_MAGFILTER]   = WW3D_TEXF_LINEAR;
	ss[WW3D_SAMP_MIPFILTER]   = WW3D_TEXF_NONE;
	ss[WW3D_SAMP_MAXMIPLEVEL] = 0;
	Render_Build_Sampler_Desc(ss, desc);
	CHECK(desc.MinLOD == 0.0f && desc.MaxLOD == 0.0f, "MIPFILTER_NONE must clamp to the base level");
	return true;
}

static bool test_Primitive_Topology_And_Counts(void)
{
	CHECK(Render_Primitive_Topology(WW3D_PT_TRIANGLELIST)  == GPU_PRIMITIVE_TOPOLOGY_TRIANGLELIST, "TRIANGLELIST");
	CHECK(Render_Primitive_Topology(WW3D_PT_TRIANGLESTRIP) == GPU_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP, "TRIANGLESTRIP");
	CHECK(Render_Primitive_Topology(WW3D_PT_LINELIST)      == GPU_PRIMITIVE_TOPOLOGY_LINELIST, "LINELIST");
	// TRIANGLEFAN has no D3D11 counterpart and must map to UNDEFINED so the draw path detects
	// it instead of drawing something wrong.
	CHECK(Render_Primitive_Topology(WW3D_PT_TRIANGLEFAN)   == GPU_PRIMITIVE_TOPOLOGY_UNDEFINED, "TRIANGLEFAN");

	CHECK(Render_Vertex_Count_For_Primitives(WW3D_PT_TRIANGLELIST, 4)  == 12, "4 triangles = 12 indices");
	CHECK(Render_Vertex_Count_For_Primitives(WW3D_PT_TRIANGLESTRIP, 4) == 6,  "4 strip triangles = 6 indices");
	CHECK(Render_Vertex_Count_For_Primitives(WW3D_PT_LINELIST, 3)      == 6,  "3 lines = 6 indices");
	CHECK(Render_Vertex_Count_For_Primitives(WW3D_PT_LINESTRIP, 3)     == 4,  "3 strip lines = 4 indices");
	CHECK(Render_Vertex_Count_For_Primitives(WW3D_PT_POINTLIST, 7)     == 7,  "7 points");
	// Zero primitives must never yield a positive count, or the caller draws garbage.
	CHECK(Render_Vertex_Count_For_Primitives(WW3D_PT_TRIANGLESTRIP, 0) == 0, "0 strip triangles");
	CHECK(Render_Vertex_Count_For_Primitives(WW3D_PT_LINESTRIP, 0)     == 0, "0 strip lines");
	return true;
}

static bool test_Decl_Types_And_Semantics(void)
{
	CHECK(Render_Decl_Type_To_Gpu_Format(WW3D_DECLTYPE_FLOAT3) == GPU_FORMAT_R32G32B32_FLOAT, "FLOAT3");
	CHECK(Render_Decl_Type_To_Gpu_Format(WW3D_DECLTYPE_FLOAT2) == GPU_FORMAT_R32G32_FLOAT, "FLOAT2");
	// D3DCOLOR is BGRA in memory. It is declared as R8G8B8A8_UNORM and the shader swizzles
	// .bgra -- an easy combination to get wrong.
	CHECK(Render_Decl_Type_To_Gpu_Format(WW3D_DECLTYPE_D3DCOLOR) == GPU_FORMAT_R8G8B8A8_UNORM, "D3DCOLOR");
	CHECK(Render_Decl_Type_To_Gpu_Format(WW3D_DECLTYPE_UNUSED) == GPU_FORMAT_UNKNOWN, "UNUSED");

	CHECK(::strcmp(Render_Decl_Usage_To_Semantic(WW3D_DECLUSAGE_POSITION), "POSITION") == 0, "POSITION");
	CHECK(::strcmp(Render_Decl_Usage_To_Semantic(WW3D_DECLUSAGE_NORMAL), "NORMAL") == 0, "NORMAL");
	CHECK(::strcmp(Render_Decl_Usage_To_Semantic(WW3D_DECLUSAGE_COLOR), "COLOR") == 0, "COLOR");
	CHECK(::strcmp(Render_Decl_Usage_To_Semantic(WW3D_DECLUSAGE_TEXCOORD), "TEXCOORD") == 0, "TEXCOORD");
	CHECK(Render_Decl_Usage_To_Semantic(99) == nullptr, "unknown usage");
	return true;
}

static bool test_Color_To_Float4(void)
{
	float c[4];
	Render_Color_To_Float4(0xFF804020, c);	// AARRGGBB
	CHECK(c[0] > 0.501f && c[0] < 0.503f, "red (0x80) is %f", c[0]);
	CHECK(c[1] > 0.250f && c[1] < 0.252f, "green (0x40) is %f", c[1]);
	CHECK(c[2] > 0.125f && c[2] < 0.127f, "blue (0x20) is %f", c[2]);
	CHECK(c[3] == 1.0f, "alpha (0xFF) is %f", c[3]);
	return true;
}

// ==================================================================================================
// FVF -> vertex declaration
// ==================================================================================================

static bool test_FVF_To_Vertex_Elements(void)
{
	WW3DVertexElement e[WW3D_MAX_DECL_LENGTH + 1];

	// XYZ|NORMAL|DIFFUSE|TEX1 -- the engine's most common format.
	const unsigned n = FVF_To_Vertex_Elements(
		WW3D_FVF_XYZ | WW3D_FVF_NORMAL | WW3D_FVF_DIFFUSE | WW3D_FVF_TEX1,
		e, WW3D_MAX_DECL_LENGTH + 1);
	CHECK(n == 4, "expected four elements, got %u", n);

	CHECK(e[0].Usage == WW3D_DECLUSAGE_POSITION && e[0].Offset == 0 && e[0].Type == WW3D_DECLTYPE_FLOAT3, "Position");
	CHECK(e[1].Usage == WW3D_DECLUSAGE_NORMAL   && e[1].Offset == 12 && e[1].Type == WW3D_DECLTYPE_FLOAT3, "normal at 12");
	CHECK(e[2].Usage == WW3D_DECLUSAGE_COLOR    && e[2].Offset == 24 && e[2].Type == WW3D_DECLTYPE_D3DCOLOR, "diffuse at 24");
	CHECK(e[2].UsageIndex == 0, "diffuse is COLOR0");
	CHECK(e[3].Usage == WW3D_DECLUSAGE_TEXCOORD && e[3].Offset == 28 && e[3].Type == WW3D_DECLTYPE_FLOAT2, "texcoord at 28");
	// The terminator must be set, or the caller runs past the end.
	CHECK(e[n].Type == WW3D_DECLTYPE_UNUSED, "Abschlusselement");

	// The offsets must match the vertex size the rest of the engine uses
	// (FVFInfoClass::Get_FVF_Size) -- otherwise the input layout reads at wrong positions.
	const FVFInfoClass info(WW3D_FVF_XYZ | WW3D_FVF_NORMAL | WW3D_FVF_DIFFUSE | WW3D_FVF_TEX1);
	CHECK(info.Get_FVF_Size() == 36, "vertex size is %u, expected 36", info.Get_FVF_Size());
	CHECK(unsigned(e[3].Offset) + 8 == info.Get_FVF_Size(), "last element does not end at the vertex end");

	// Specular is COLOR1, not COLOR0.
	const unsigned n2 = FVF_To_Vertex_Elements(
		WW3D_FVF_XYZ | WW3D_FVF_DIFFUSE | WW3D_FVF_SPECULAR, e, WW3D_MAX_DECL_LENGTH + 1);
	CHECK(n2 == 3, "expected three elements, got %u", n2);
	CHECK(e[1].Usage == WW3D_DECLUSAGE_COLOR && e[1].UsageIndex == 0, "Diffuse COLOR0");
	CHECK(e[2].Usage == WW3D_DECLUSAGE_COLOR && e[2].UsageIndex == 1, "Specular COLOR1");

	// Multiple texture coordinate sets are indexed consecutively.
	const unsigned n3 = FVF_To_Vertex_Elements(WW3D_FVF_XYZ | WW3D_FVF_TEX2, e, WW3D_MAX_DECL_LENGTH + 1);
	CHECK(n3 == 3, "expected three elements, got %u", n3);
	CHECK(e[1].Usage == WW3D_DECLUSAGE_TEXCOORD && e[1].UsageIndex == 0, "TEXCOORD0");
	CHECK(e[2].Usage == WW3D_DECLUSAGE_TEXCOORD && e[2].UsageIndex == 1, "TEXCOORD1");
	CHECK(e[2].Offset == 20, "TEXCOORD1 at 20, is %u", e[2].Offset);
	return true;
}

// ==================================================================================================
// Present layout (scene in a window of another size)
// ==================================================================================================

static bool test_Present_Layout(void)
{
	// Same size (windowed mode): buffer is the scene, points stay unchanged.
	PresentLayout l = Compute_Present_Layout(800, 600, 800, 600);
	CHECK(l.bufferWidth == 800 && l.bufferHeight == 600 && l.offsetX == 0 && l.offsetY == 0, "same size");
	int x = 799, y = 0;
	Present_Window_To_Render(l, 800, 600, x, y);
	CHECK(x == 799 && y == 0, "window equals image: point unchanged (%d,%d)", x, y);

	// Same aspect ratio, larger window: no bars, uniform scale.
	l = Compute_Present_Layout(1280, 720, 2560, 1440);
	CHECK(l.bufferWidth == 1280 && l.bufferHeight == 720 && l.offsetX == 0, "16:9 in 16:9");
	x = 2559; y = 1439;
	Present_Window_To_Render(l, 2560, 1440, x, y);
	CHECK(x == 1279 && y == 719, "bottom right corner (%d,%d)", x, y);
	x = 1280; y = 720;
	Present_Window_To_Render(l, 2560, 1440, x, y);
	CHECK(x == 640 && y == 360, "centre (%d,%d)", x, y);

	// 800x600 on a 21:9 monitor: bars left and right.
	l = Compute_Present_Layout(800, 600, 3440, 1440);
	CHECK(l.bufferHeight == 600 && l.bufferWidth == 1433 && l.offsetX == 316 && l.offsetY == 0,
		  "4:3 in 21:9: buffer %dx%d at %d", l.bufferWidth, l.bufferHeight, l.offsetX);
	x = 1720; y = 720;
	Present_Window_To_Render(l, 3440, 1440, x, y);
	CHECK(x >= 399 && x <= 400 && y == 300, "centre 4:3 in 21:9 (%d,%d)", x, y);
	x = 0; y = 0;
	Present_Window_To_Render(l, 3440, 1440, x, y);
	CHECK(x == 0 && y == 0, "left edge clamped (%d,%d)", x, y);
	x = 3439;
	Present_Window_To_Render(l, 3440, 1440, x, y);
	CHECK(x == 799, "right edge clamped (%d)", x);

	// 21:9 on a 16:9 monitor: bars top and bottom.
	l = Compute_Present_Layout(2560, 1080, 1920, 1080);
	CHECK(l.bufferWidth == 2560 && l.bufferHeight == 1440 && l.offsetY == 180 && l.offsetX == 0,
		  "21:9 in 16:9: buffer %dx%d at %d", l.bufferWidth, l.bufferHeight, l.offsetY);
	x = 960; y = 540;
	Present_Window_To_Render(l, 1920, 1080, x, y);
	CHECK(x == 1280 && y == 540, "centre 21:9 in 16:9 (%d,%d)", x, y);

	// Nearly equal aspect ratio (2560x1080 on 3440x1440): thin bars.
	l = Compute_Present_Layout(2560, 1080, 3440, 1440);
	CHECK(l.bufferWidth == 2580 && l.offsetX == 10, "2560x1080 on 3440x1440: %d at %d", l.bufferWidth, l.offsetX);

	// Invalid input leaves everything unchanged.
	l = Compute_Present_Layout(1024, 768, 0, 0);
	CHECK(l.bufferWidth == 1024 && l.bufferHeight == 768 && l.offsetX == 0 && l.offsetY == 0, "window 0x0");
	return true;
}

// ==================================================================================================
// Terrain tile files (TerrainTileImage): TGA and DDS of the same picture must decode alike
// ==================================================================================================

// Test picture, row 0 = top. Smooth gradients (BC1 friendly) with a dark top band and a bright
// bottom band, so a flipped picture fails clearly.
static void tilePicture(int width, int height, std::vector<unsigned char> &rgba, bool withAlpha)
{
	rgba.resize(static_cast<size_t>(width) * height * 4);
	for (int y = 0; y < height; ++y) {
		for (int x = 0; x < width; ++x) {
			unsigned char *p = &rgba[(static_cast<size_t>(y) * width + x) * 4];
			p[0] = static_cast<unsigned char>(40 + (x * 160) / width);			// R
			p[1] = static_cast<unsigned char>(y < height / 8 ? 20 : (y >= height - height / 8 ? 230 : 120));	// G
			p[2] = static_cast<unsigned char>(60 + (y * 120) / height);			// B
			p[3] = withAlpha ? static_cast<unsigned char>((x * 255) / (width - 1)) : 255;
		}
	}
}

// TGA as EA and boden_frei.py write it: lower left origin, rows bottom-up; 24 bit (BGR) or 32 bit
// (BGRA), raw (type 2) or RLE (type 10, raw packets only), optional ID field.
static std::vector<unsigned char> tgaFile(int width, int height, const std::vector<unsigned char> &rgba, int bits,
	bool rle, const char *id)
{
	std::vector<unsigned char> f(18, 0);
	const size_t idLength = id ? strlen(id) : 0;
	f[0] = static_cast<unsigned char>(idLength);
	f[2] = rle ? 10 : 2;
	f[12] = static_cast<unsigned char>(width & 0xff);
	f[13] = static_cast<unsigned char>(width >> 8);
	f[14] = static_cast<unsigned char>(height & 0xff);
	f[15] = static_cast<unsigned char>(height >> 8);
	f[16] = static_cast<unsigned char>(bits);
	f[17] = bits == 32 ? 8 : 0;
	for (size_t i = 0; i < idLength; ++i)
		f.push_back(static_cast<unsigned char>(id[i]));
	for (int y = height - 1; y >= 0; --y) {
		for (int x = 0; x < width; ++x) {
			if (rle && x % 128 == 0) {
				const int run = width - x < 128 ? width - x : 128;
				f.push_back(static_cast<unsigned char>(run - 1));	// raw packet
			}
			const unsigned char *p = &rgba[(static_cast<size_t>(y) * width + x) * 4];
			f.push_back(p[2]);
			f.push_back(p[1]);
			f.push_back(p[0]);
			if (bits == 32)
				f.push_back(p[3]);
		}
	}
	return f;
}

// DDS of the picture (top-down as DDS stores it) in the given format, encoded with DirectXTex.
static bool ddsFile(int width, int height, const std::vector<unsigned char> &rgba, DXGI_FORMAT format,
	std::vector<unsigned char> &out)
{
	// BGRA is swizzled here; DirectX::Convert would need COM for WIC.
	const bool bgra = format == DXGI_FORMAT_B8G8R8A8_UNORM;
	DirectX::ScratchImage source;
	if (FAILED(source.Initialize2D(bgra ? format : DXGI_FORMAT_R8G8B8A8_UNORM, width, height, 1, 1)))
		return false;
	const DirectX::Image *img = source.GetImage(0, 0, 0);
	for (int y = 0; y < height; ++y) {
		unsigned char *row = img->pixels + y * img->rowPitch;
		memcpy(row, &rgba[static_cast<size_t>(y) * width * 4], static_cast<size_t>(width) * 4);
		for (int x = 0; bgra && x < width; ++x) {
			const unsigned char r = row[x * 4];
			row[x * 4] = row[x * 4 + 2];
			row[x * 4 + 2] = r;
		}
	}
	DirectX::ScratchImage converted;
	const DirectX::ScratchImage *save = &source;
	if (DirectX::IsCompressed(format)) {
		if (FAILED(DirectX::Compress(*img, format, DirectX::TEX_COMPRESS_DEFAULT, DirectX::TEX_THRESHOLD_DEFAULT, converted)))
			return false;
		save = &converted;
	} else if (!bgra && format != DXGI_FORMAT_R8G8B8A8_UNORM) {
		return false;
	}
	DirectX::Blob blob;
	if (FAILED(DirectX::SaveToDDSMemory(save->GetImages(), save->GetImageCount(), save->GetMetadata(), DirectX::DDS_FLAGS_NONE, blob)))
		return false;
	const unsigned char *b = static_cast<const unsigned char *>(blob.GetBufferPointer());
	out.assign(b, b + blob.GetBufferSize());
	return true;
}

// Largest and mean difference per channel between two decoded pictures of equal size.
static void tileDifference(const TerrainTileImage::Image &a, const TerrainTileImage::Image &b, int &maxDiff, double &meanDiff)
{
	maxDiff = 0;
	double sum = 0.0;
	for (size_t i = 0; i < a.bgra.size(); ++i) {
		const int d = abs(static_cast<int>(a.bgra[i]) - static_cast<int>(b.bgra[i]));
		sum += d;
		if (d > maxDiff)
			maxDiff = d;
	}
	meanDiff = a.bgra.empty() ? 0.0 : sum / static_cast<double>(a.bgra.size());
}

// Mip level sizes of block-compressed DDS files: exact from the edges, also for non-square textures
static bool test_Dds_Block_Level_Size(void)
{
	// 256x64 DXT5 (16 bytes per block): 64x16 blocks, ..., level 5 is 8x2 = 2 blocks, level 6 is 4x1 = 1 block
	CHECK(DDSFileClass::Block_Level_Size(256, 64, 0, 16) == 64 * 16 * 16, "256x64 level 0");
	CHECK(DDSFileClass::Block_Level_Size(256, 64, 4, 16) == 4 * 1 * 16, "256x64 level 4 (16x4)");
	CHECK(DDSFileClass::Block_Level_Size(256, 64, 5, 16) == 2 * 1 * 16, "256x64 level 5 (8x2) is two blocks");
	CHECK(DDSFileClass::Block_Level_Size(256, 64, 6, 16) == 16, "256x64 level 6 (4x1)");
	CHECK(DDSFileClass::Block_Level_Size(256, 64, 8, 16) == 16, "256x64 level 8 (1x1)");
	// DXT1 uses 8 bytes per block
	CHECK(DDSFileClass::Block_Level_Size(256, 64, 5, 8) == 2 * 8, "DXT1 256x64 level 5");
	// square textures: same as repeatedly dividing by 4 down to one block
	CHECK(DDSFileClass::Block_Level_Size(64, 64, 0, 16) == 16 * 16 * 16, "64x64 level 0");
	CHECK(DDSFileClass::Block_Level_Size(64, 64, 3, 16) == 4 * 16, "64x64 level 3 (8x8)");
	CHECK(DDSFileClass::Block_Level_Size(64, 64, 5, 16) == 16, "64x64 level 5 (2x2)");
	CHECK(DDSFileClass::Block_Level_Size(64, 64, 6, 16) == 16, "64x64 level 6 (1x1)");
	// a very narrow texture
	CHECK(DDSFileClass::Block_Level_Size(512, 4, 0, 8) == 128 * 8, "512x4 level 0");
	CHECK(DDSFileClass::Block_Level_Size(512, 4, 3, 8) == 16 * 8, "512x4 level 3 (64x1)");
	return true;
}

static bool test_TerrainTile_Dds_Extent(void)
{
	CHECK(TerrainTileImage::ddsTileExtent(256, 4) == 64, "4 x 4 tiles of 64");
	CHECK(TerrainTileImage::ddsTileExtent(256, 2) == 128, "2 x 2 tiles of 128");
	CHECK(TerrainTileImage::ddsTileExtent(256, 1) == 256, "1 tile of 256");
	CHECK(TerrainTileImage::ddsTileExtent(2560, 10) == 256, "10 x 10 tiles of 256");
	CHECK(TerrainTileImage::ddsTileExtent(512, 1) == 64, "512 per tile is no tile size");
	CHECK(TerrainTileImage::ddsTileExtent(256, 3) == 64, "not divisible");
	CHECK(TerrainTileImage::ddsTileExtent(96, 1) == 64, "96 is no tile size");
	CHECK(TerrainTileImage::ddsTileExtent(256, 0) == 64, "unknown tiles per row");
	return true;
}

static bool test_TerrainTile_Tga_Variants(void)
{
	const int w = 128, h = 64;
	std::vector<unsigned char> rgba;
	tilePicture(w, h, rgba, true);
	TerrainTileImage::Image raw, rle, rgb;
	const char *error = nullptr;
	std::vector<unsigned char> f = tgaFile(w, h, rgba, 32, false, nullptr);
	CHECK(TerrainTileImage::decode(f.data(), f.size(), 0, raw, &error), "raw 32 bit TGA: %s", error);
	CHECK(raw.info.format == TerrainTileImage::Format::TGA && raw.info.width == w && raw.info.height == h, "TGA size");
	CHECK(raw.info.tileExtent == 64, "TGA without ID: tile 64, got %d", raw.info.tileExtent);
	// First decoded row is the bottom row of the picture (BGRA).
	const unsigned char *bottom = &rgba[static_cast<size_t>(h - 1) * w * 4];
	CHECK(raw.bgra[0] == bottom[2] && raw.bgra[1] == bottom[1] && raw.bgra[2] == bottom[0] && raw.bgra[3] == bottom[3],
		"bottom row first, BGRA");
	f = tgaFile(w, h, rgba, 32, true, "ZHTS2");
	CHECK(TerrainTileImage::decode(f.data(), f.size(), 0, rle, &error), "RLE TGA: %s", error);
	CHECK(rle.info.tileExtent == 128, "ZHTS2: tile 128, got %d", rle.info.tileExtent);
	CHECK(rle.bgra == raw.bgra, "RLE and raw TGA differ");
	f = tgaFile(w, h, rgba, 24, false, "ZHTS4");
	CHECK(TerrainTileImage::decode(f.data(), f.size(), 0, rgb, &error), "24 bit TGA: %s", error);
	CHECK(rgb.info.tileExtent == 256, "ZHTS4: tile 256");
	for (size_t i = 0; i < rgb.bgra.size(); i += 4) {
		CHECK(rgb.bgra[i] == raw.bgra[i] && rgb.bgra[i + 1] == raw.bgra[i + 1] && rgb.bgra[i + 2] == raw.bgra[i + 2]
			&& rgb.bgra[i + 3] == 255, "24 bit TGA pixel %d", static_cast<int>(i / 4));
	}
	// Colour-mapped and 16-bit files are refused.
	f = tgaFile(w, h, rgba, 24, false, nullptr);
	f[1] = 1;
	CHECK(!TerrainTileImage::decode(f.data(), f.size(), 0, rgb, &error) && rgb.bgra.empty(), "colour map accepted");
	f[1] = 0;
	f[16] = 16;
	CHECK(!TerrainTileImage::decode(f.data(), f.size(), 0, rgb, &error), "16 bit accepted");
	return true;
}

static bool test_TerrainTile_Dds_Rgba8_Equals_Tga(void)
{
	const int w = 128, h = 128;
	std::vector<unsigned char> rgba;
	tilePicture(w, h, rgba, true);
	const std::vector<unsigned char> tga = tgaFile(w, h, rgba, 32, false, nullptr);
	TerrainTileImage::Image fromTga;
	const char *error = nullptr;
	CHECK(TerrainTileImage::decode(tga.data(), tga.size(), 0, fromTga, &error), "TGA: %s", error);
	const DXGI_FORMAT formats[] = { DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM };
	for (DXGI_FORMAT format : formats) {
		std::vector<unsigned char> dds;
		CHECK(ddsFile(w, h, rgba, format, dds), "DDS encode %d", static_cast<int>(format));
		CHECK(TerrainTileImage::isDds(dds.data(), dds.size()), "DDS magic");
		TerrainTileImage::Image fromDds;
		CHECK(TerrainTileImage::decode(dds.data(), dds.size(), 2, fromDds, &error), "DDS %d: %s", static_cast<int>(format), error);
		CHECK(fromDds.info.format == TerrainTileImage::Format::DDS && fromDds.info.width == w && fromDds.info.height == h, "DDS size");
		CHECK(fromDds.info.tileExtent == 64, "128 / 2 tiles per row = 64, got %d", fromDds.info.tileExtent);
		CHECK(fromDds.bgra == fromTga.bgra, "uncompressed DDS (format %d) differs from TGA", static_cast<int>(format));

		// The header alone gives the size, as countTiles reads it.
		TerrainTileImage::Info info;
		CHECK(TerrainTileImage::readDdsInfo(dds.data(), TerrainTileImage::MAX_HEADER_BYTES, 1, info, &error), "header: %s", error);
		CHECK(info.width == w && info.height == h && info.tileExtent == 128, "header size %dx%d tile %d", info.width, info.height, info.tileExtent);
	}
	return true;
}

static bool test_TerrainTile_Dds_BC1_BC7_Near_Tga(void)
{
	const int w = 256, h = 256;
	std::vector<unsigned char> rgba;
	tilePicture(w, h, rgba, false);
	const std::vector<unsigned char> tga = tgaFile(w, h, rgba, 24, false, "ZHTS4");
	TerrainTileImage::Image fromTga;
	const char *error = nullptr;
	CHECK(TerrainTileImage::decode(tga.data(), tga.size(), 0, fromTga, &error), "TGA: %s", error);
	struct Case { DXGI_FORMAT format; int maxDiff; double meanDiff; };
	const Case cases[] = { { DXGI_FORMAT_BC1_UNORM, 24, 3.0 }, { DXGI_FORMAT_BC7_UNORM, 8, 1.0 } };
	for (const Case &c : cases) {
		std::vector<unsigned char> dds;
		CHECK(ddsFile(w, h, rgba, c.format, dds), "DDS encode %d", static_cast<int>(c.format));
		TerrainTileImage::Image fromDds;
		CHECK(TerrainTileImage::decode(dds.data(), dds.size(), 1, fromDds, &error), "DDS %d: %s", static_cast<int>(c.format), error);
		CHECK(fromDds.info.tileExtent == fromTga.info.tileExtent, "tile size DDS %d, TGA %d", fromDds.info.tileExtent, fromTga.info.tileExtent);
		CHECK(fromDds.bgra.size() == fromTga.bgra.size(), "size");
		int maxDiff = 0;
		double meanDiff = 0.0;
		tileDifference(fromDds, fromTga, maxDiff, meanDiff);
		printf("    format %d: max %d, mean %.2f\n", static_cast<int>(c.format), maxDiff, meanDiff);
		CHECK(maxDiff <= c.maxDiff && meanDiff <= c.meanDiff, "format %d: max %d mean %.2f", static_cast<int>(c.format), maxDiff, meanDiff);
	}
	return true;
}

// Height tiles of the terrain tessellation: BC4 (one channel) decodes to R; the other channels are not used.
static bool test_TerrainTile_Dds_BC4_Height(void)
{
	const int w = 256, h = 256;
	std::vector<unsigned char> rgba;
	tilePicture(w, h, rgba, false);
	const std::vector<unsigned char> tga = tgaFile(w, h, rgba, 24, false, nullptr);
	TerrainTileImage::Image fromTga;
	const char *error = nullptr;
	CHECK(TerrainTileImage::decode(tga.data(), tga.size(), 0, fromTga, &error), "TGA: %s", error);
	std::vector<unsigned char> dds;
	CHECK(ddsFile(w, h, rgba, DXGI_FORMAT_BC4_UNORM, dds), "BC4 encode");
	TerrainTileImage::Image fromDds;
	CHECK(TerrainTileImage::decode(dds.data(), dds.size(), 4, fromDds, &error), "BC4: %s", error);
	CHECK(fromDds.info.tileExtent == 64 && fromDds.bgra.size() == fromTga.bgra.size(), "BC4 size, tile %d", fromDds.info.tileExtent);
	int maxDiff = 0;
	double sum = 0.0;
	for (size_t i = 0; i < fromDds.bgra.size(); i += 4) {
		const int d = abs(static_cast<int>(fromDds.bgra[i + 2]) - static_cast<int>(fromTga.bgra[i + 2]));
		maxDiff = d > maxDiff ? d : maxDiff;
		sum += d;
	}
	const double meanDiff = sum / (fromDds.bgra.size() / 4);
	printf("    BC4 red: max %d, mean %.2f\n", maxDiff, meanDiff);
	CHECK(maxDiff <= 4 && meanDiff <= 1.0, "BC4 red: max %d mean %.2f", maxDiff, meanDiff);
	return true;
}

// Texture package: a tile file holds the highest tier with its mip chain; the loader takes the level of the
// chosen tier. DDS: the level from the file; TGA (scaled, ID ZHTS<s>): halved with a box filter.
static bool test_TerrainTile_Package_MipLevel(void)
{
	const int w = 256, h = 256;
	std::vector<unsigned char> rgba;
	tilePicture(w, h, rgba, true);
	DirectX::ScratchImage source;
	CHECK(SUCCEEDED(source.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, w, h, 1, 1)), "image");
	const DirectX::Image *img = source.GetImage(0, 0, 0);
	for (int y = 0; y < h; ++y)
		memcpy(img->pixels + y * img->rowPitch, &rgba[static_cast<size_t>(y) * w * 4], static_cast<size_t>(w) * 4);
	DirectX::ScratchImage chain;
	CHECK(SUCCEEDED(DirectX::GenerateMipMaps(*img, DirectX::TEX_FILTER_BOX | DirectX::TEX_FILTER_FORCE_NON_WIC, 0, chain)), "mip chain");
	DirectX::Blob blob;
	CHECK(SUCCEEDED(DirectX::SaveToDDSMemory(chain.GetImages(), chain.GetImageCount(), chain.GetMetadata(), DirectX::DDS_FLAGS_NONE, blob)), "save");
	const unsigned char *dds = static_cast<const unsigned char *>(blob.GetBufferPointer());
	const size_t ddsSize = blob.GetBufferSize();
	const char *error = nullptr;

	TerrainTileImage::Info info;
	CHECK(TerrainTileImage::readDdsInfo(dds, TerrainTileImage::MAX_HEADER_BYTES, 1, info, &error), "header: %s", error);
	CHECK(info.mipLevels == 9 && info.mipLevel == 0 && info.width == 256 && info.tileExtent == 256, "level 0: %d levels, %dx%d tile %d",
		info.mipLevels, info.width, info.height, info.tileExtent);
	CHECK(TerrainTileImage::readDdsInfo(dds, TerrainTileImage::MAX_HEADER_BYTES, 1, info, &error, 2), "header level 2: %s", error);
	CHECK(info.mipLevel == 2 && info.width == 64 && info.height == 64 && info.tileExtent == 64, "level 2: %dx%d tile %d",
		info.width, info.height, info.tileExtent);
	CHECK(TerrainTileImage::readDdsInfo(dds, TerrainTileImage::MAX_HEADER_BYTES, 1, info, &error, 20), "header level 20: %s", error);
	CHECK(info.mipLevel == 8 && info.width == 1, "level clamped to the last one: %d", info.mipLevel);

	TerrainTileImage::Image fromDds;
	CHECK(TerrainTileImage::decode(dds, ddsSize, 1, fromDds, &error, 2), "DDS level 2: %s", error);
	CHECK(fromDds.info.width == 64 && fromDds.info.height == 64 && fromDds.info.tileExtent == 64 && fromDds.info.mipLevel == 2,
		"DDS level 2: %dx%d tile %d", fromDds.info.width, fromDds.info.height, fromDds.info.tileExtent);

	// The same picture as a TGA of the highest tier, halved twice
	const std::vector<unsigned char> tga = tgaFile(w, h, rgba, 32, false, "ZHTS4");
	TerrainTileImage::Image fromTga;
	CHECK(TerrainTileImage::decode(tga.data(), tga.size(), 0, fromTga, &error, 2), "TGA level 2: %s", error);
	CHECK(fromTga.info.width == 64 && fromTga.info.height == 64 && fromTga.info.tileExtent == 64 && fromTga.info.mipLevel == 2,
		"TGA level 2: %dx%d tile %d", fromTga.info.width, fromTga.info.height, fromTga.info.tileExtent);
	int maxDiff = 0;
	double meanDiff = 0.0;
	tileDifference(fromDds, fromTga, maxDiff, meanDiff);
	printf("    level 2 DDS against halved TGA: max %d, mean %.2f\n", maxDiff, meanDiff);
	CHECK(maxDiff <= 2 && meanDiff <= 0.5, "level 2: max %d mean %.2f", maxDiff, meanDiff);

	// Never below tiles of 64 pixels: an original TGA (tile 64) stays as it is
	const std::vector<unsigned char> original = tgaFile(128, 64, std::vector<unsigned char>(rgba.begin(), rgba.begin() + 128 * 64 * 4), 32, false, nullptr);
	CHECK(TerrainTileImage::decode(original.data(), original.size(), 0, fromTga, &error, 3), "original TGA: %s", error);
	CHECK(fromTga.info.width == 128 && fromTga.info.tileExtent == 64 && fromTga.info.mipLevel == 0, "original TGA halved");
	return true;
}

static bool test_TerrainTile_Dds_Rejected(void)
{
	const int w = 64, h = 64;
	std::vector<unsigned char> rgba;
	tilePicture(w, h, rgba, false);
	TerrainTileImage::Image image;
	TerrainTileImage::Info info;
	const char *error = nullptr;

	std::vector<unsigned char> dds;
	CHECK(ddsFile(w, h, rgba, DXGI_FORMAT_BC3_UNORM, dds), "BC3 encode");
	CHECK(!TerrainTileImage::decode(dds.data(), dds.size(), 1, image, &error) && error != nullptr, "BC3 accepted");
	CHECK(!TerrainTileImage::readDdsInfo(dds.data(), dds.size(), 1, info, &error), "BC3 header accepted");

	CHECK(ddsFile(w, h, rgba, DXGI_FORMAT_BC1_UNORM, dds), "BC1 encode");
	const std::vector<unsigned char> truncated(dds.begin(), dds.begin() + static_cast<std::ptrdiff_t>(dds.size() / 2));
	CHECK(!TerrainTileImage::decode(truncated.data(), truncated.size(), 1, image, &error) && image.bgra.empty(), "truncated DDS accepted");
	CHECK(!TerrainTileImage::decode(dds.data(), 64, 1, image, &error), "DDS header only accepted");

	const unsigned char garbage[] = { 'D', 'D', 'S', ' ', 1, 2, 3 };
	CHECK(!TerrainTileImage::decode(garbage, sizeof(garbage), 1, image, &error), "garbage DDS accepted");
	CHECK(!TerrainTileImage::readDdsInfo(garbage, sizeof(garbage), 1, info, &error), "garbage DDS header accepted");
	CHECK(!TerrainTileImage::decode(garbage, 3, 1, image, &error), "three bytes accepted");
	CHECK(!TerrainTileImage::decode(nullptr, 0, 1, image, &error), "no data accepted");

	// A cube map is not a tile file.
	DirectX::ScratchImage cube;
	CHECK(SUCCEEDED(cube.InitializeCube(DXGI_FORMAT_R8G8B8A8_UNORM, w, h, 1, 1)), "cube init");
	DirectX::Blob blob;
	CHECK(SUCCEEDED(DirectX::SaveToDDSMemory(cube.GetImages(), cube.GetImageCount(), cube.GetMetadata(), DirectX::DDS_FLAGS_NONE, blob)), "cube save");
	CHECK(!TerrainTileImage::decode(blob.GetBufferPointer(), blob.GetBufferSize(), 1, image, &error), "cube map accepted");
	return true;
}

// ==================================================================================================
// Vulkan device requirements and choice (vulkanrequirements.cpp)
// ==================================================================================================

static unsigned Vk_Version(unsigned major, unsigned minor, unsigned patch)
{
	return (major << 22) | (minor << 12) | patch;
}

// A device that meets every requirement.
static VulkanDeviceInfo Vk_Usable_Device(const char* name, int type, unsigned long long memory)
{
	VulkanDeviceInfo d;
	memset(&d, 0, sizeof(d));
	snprintf(d.name, sizeof(d.name), "%s", name);
	d.api_version = Vk_Version(1, 3, 275);
	d.type = type;
	d.local_memory = memory;
	d.swapchain = d.present = d.dynamic_rendering = d.synchronization2 = true;
	d.tessellation = d.anisotropy = d.bc_textures = d.depth_clamp = d.depth_bias_clamp = d.bgra_target = true;
	d.depth_d24s8 = true;
	return d;
}

static bool test_Vulkan_Requirements(void)
{
	VulkanDeviceInfo d = Vk_Usable_Device("ok", VULKAN_DEVICE_DISCRETE, 1ull << 33);
	CHECK(Vulkan_Missing_Requirements(d) == 0, "usable device reports 0x%X", Vulkan_Missing_Requirements(d));

	// Vulkan 1.2 is too old, 1.4 and 2.0 are fine.
	d.api_version = Vk_Version(1, 2, 999);
	CHECK(Vulkan_Missing_Requirements(d) == VULKAN_MISSING_API_1_3, "1.2 accepted");
	d.api_version = Vk_Version(1, 4, 0);
	CHECK(Vulkan_Missing_Requirements(d) == 0, "1.4 rejected");
	d.api_version = Vk_Version(2, 0, 0);
	CHECK(Vulkan_Missing_Requirements(d) == 0, "2.0 rejected");

	// Each flag maps to its own bit.
	struct { bool VulkanDeviceInfo::*field; unsigned bit; } flags[] = {
		{ &VulkanDeviceInfo::swapchain,         VULKAN_MISSING_SWAPCHAIN },
		{ &VulkanDeviceInfo::present,           VULKAN_MISSING_PRESENT },
		{ &VulkanDeviceInfo::dynamic_rendering, VULKAN_MISSING_DYNAMIC_RENDERING },
		{ &VulkanDeviceInfo::synchronization2,  VULKAN_MISSING_SYNCHRONIZATION2 },
		{ &VulkanDeviceInfo::tessellation,      VULKAN_MISSING_TESSELLATION },
		{ &VulkanDeviceInfo::anisotropy,        VULKAN_MISSING_ANISOTROPY },
		{ &VulkanDeviceInfo::bc_textures,       VULKAN_MISSING_BC_TEXTURES },
		{ &VulkanDeviceInfo::depth_clamp,       VULKAN_MISSING_DEPTH_CLAMP },
		{ &VulkanDeviceInfo::depth_bias_clamp,  VULKAN_MISSING_DEPTH_BIAS_CLAMP },
		{ &VulkanDeviceInfo::bgra_target,       VULKAN_MISSING_BGRA_TARGET },
	};
	for (const auto& f : flags) {
		VulkanDeviceInfo m = Vk_Usable_Device("m", VULKAN_DEVICE_DISCRETE, 0);
		m.*f.field = false;
		CHECK(Vulkan_Missing_Requirements(m) == f.bit, "bit 0x%X, got 0x%X", f.bit, Vulkan_Missing_Requirements(m));
	}

	// One of the two depth/stencil formats is enough (AMD has no D24S8).
	d = Vk_Usable_Device("amd", VULKAN_DEVICE_DISCRETE, 0);
	d.depth_d24s8 = false;
	d.depth_d32s8 = true;
	CHECK(Vulkan_Missing_Requirements(d) == 0, "D32S8 alone rejected");
	d.depth_d32s8 = false;
	CHECK(Vulkan_Missing_Requirements(d) == VULKAN_MISSING_DEPTH_STENCIL, "no depth format accepted");
	return true;
}

// Ray tracing is optional: a device without it stays usable, and what it lacks is named.
static bool test_Vulkan_Ray_Tracing(void)
{
	VulkanDeviceInfo d = Vk_Usable_Device("rt", VULKAN_DEVICE_DISCRETE, 1ull << 33);
	CHECK(Vulkan_Missing_Ray_Tracing(d) == ((1u << VULKAN_RT_MISSING_COUNT) - 1),
		  "a device without the ray tracing fields reports 0x%X", Vulkan_Missing_Ray_Tracing(d));
	CHECK(Vulkan_Missing_Requirements(d) == 0, "the mandatory part depends on ray tracing");

	d.rt_acceleration_structure_ext = d.rt_ray_query_ext = d.rt_deferred_host_ext = true;
	d.rt_buffer_device_address = d.rt_acceleration_structure = d.rt_ray_query = true;
	CHECK(Vulkan_Missing_Ray_Tracing(d) == 0, "complete device reports 0x%X", Vulkan_Missing_Ray_Tracing(d));

	struct { bool VulkanDeviceInfo::*field; unsigned bit; } parts[] = {
		{ &VulkanDeviceInfo::rt_acceleration_structure_ext, VULKAN_RT_MISSING_ACCELERATION_STRUCTURE_EXT },
		{ &VulkanDeviceInfo::rt_ray_query_ext,              VULKAN_RT_MISSING_RAY_QUERY_EXT },
		{ &VulkanDeviceInfo::rt_deferred_host_ext,          VULKAN_RT_MISSING_DEFERRED_HOST_EXT },
		{ &VulkanDeviceInfo::rt_buffer_device_address,      VULKAN_RT_MISSING_BUFFER_DEVICE_ADDRESS },
		{ &VulkanDeviceInfo::rt_acceleration_structure,     VULKAN_RT_MISSING_ACCELERATION_STRUCTURE },
		{ &VulkanDeviceInfo::rt_ray_query,                  VULKAN_RT_MISSING_RAY_QUERY },
	};
	for (const auto& p : parts) {
		VulkanDeviceInfo m = d;
		m.*(p.field) = false;
		CHECK(Vulkan_Missing_Ray_Tracing(m) == p.bit, "bit 0x%X, got 0x%X", p.bit, Vulkan_Missing_Ray_Tracing(m));
		CHECK(Vulkan_Missing_Requirements(m) == 0, "a missing ray tracing part makes the device unusable");
	}

	char text[256];
	Vulkan_Describe_Ray_Tracing(0, text, sizeof(text));
	CHECK(text[0] == 0, "nothing missing gives '%s'", text);
	Vulkan_Describe_Ray_Tracing(VULKAN_RT_MISSING_RAY_QUERY_EXT | VULKAN_RT_MISSING_RAY_QUERY, text, sizeof(text));
	CHECK(strcmp(text, "ray tracing: missing VK_KHR_ray_query, rayQuery") == 0, "got '%s'", text);
	for (unsigned bit = 0; bit < VULKAN_RT_MISSING_COUNT; ++bit) {
		Vulkan_Describe_Ray_Tracing(1u << bit, text, sizeof(text));
		CHECK(strncmp(text, "ray tracing: missing ", 21) == 0 && strlen(text) > 21 && strchr(text, ',') == nullptr, "bit %u gives '%s'", bit, text);
	}
	char short_text[24];
	Vulkan_Describe_Ray_Tracing(0xFFFFFFFFu, short_text, sizeof(short_text));
	CHECK(strlen(short_text) < sizeof(short_text), "not terminated");
	return true;
}

// Which shader macros turn a variant into a ray query shader (ps_6_5 with the SPIR-V extension).
static bool test_Vulkan_Ray_Query_Macro(void)
{
	CHECK(Vulkan_Is_Ray_Query_Macro("RAYQUERY"), "RAYQUERY");
	CHECK(Vulkan_Is_Ray_Query_Macro("RAYQUERY_SELFTEST"), "prefix");
	CHECK(Vulkan_Is_Ray_Query_Macro("RAYQUERY_SHADOWS"), "prefix 2");
	CHECK(Vulkan_Is_Ray_Query_Macro("SHADOWS_RAYQUERY"), "suffix");
	CHECK(Vulkan_Is_Ray_Query_Macro("_RAYQUERY"), "suffix alone");
	CHECK(Vulkan_Is_Ray_Query_Macro("SHADOW_RAYQUERY"), "the shadow mask variant");
	CHECK(!Vulkan_Is_Ray_Query_Macro("RAYQUER"), "too short");
	CHECK(!Vulkan_Is_Ray_Query_Macro("MY_RAYQUERY_X"), "in the middle");
	CHECK(!Vulkan_Is_Ray_Query_Macro("rayquery"), "lower case");
	CHECK(!Vulkan_Is_Ray_Query_Macro("XRAYQUERY"), "suffix without the underscore");
	CHECK(!Vulkan_Is_Ray_Query_Macro("HAS_NORMAL"), "game macro");
	CHECK(!Vulkan_Is_Ray_Query_Macro(""), "empty");
	CHECK(!Vulkan_Is_Ray_Query_Macro(nullptr), "null");
	return true;
}

// ==================================================================================================
// Ray traced shadows: classification, cache, matrix
// ==================================================================================================

static RtCasterTraits Rt_Rigid_Traits(void)
{
	RtCasterTraits t = {};
	t.indexed = true;
	t.triangle_list = true;
	t.position_ok = true;
	t.count = 300;
	t.vb_stride = 32;
	t.vb_bytes = 32 * 1000;
	t.vb_offset = 0;
	t.base_vertex = 0;
	return t;
}

static bool test_Rt_Classify(void)
{
	RtCasterTraits t = Rt_Rigid_Traits();
	CHECK(Rt_Classify(t) == RT_REASON_RIGID, "a rigid indexed triangle list is traced");

	// Each property names its class: terrain and buffers that change from frame to frame are traced as well, the rest
	// keeps its reason for the shadow map; the first in the order of the plan wins.
	struct { void (*apply)(RtCasterTraits&); RtReason reason; } cases[] = {
		{ [](RtCasterTraits& c) { c.ground = true; },          RT_REASON_GROUND },
		{ [](RtCasterTraits& c) { c.indexed = false; },        RT_REASON_DYNAMIC },
		{ [](RtCasterTraits& c) { c.trees = true; },           RT_REASON_TREES },
		{ [](RtCasterTraits& c) { c.skin_count = 20; },        RT_REASON_SKIN },
		{ [](RtCasterTraits& c) { c.alpha_test = true; },      RT_REASON_ALPHA },
		{ [](RtCasterTraits& c) { c.triangle_list = false; },  RT_REASON_TOPOLOGY },
		{ [](RtCasterTraits& c) { c.dynamic_buffers = true; }, RT_REASON_DYNAMIC },
		{ [](RtCasterTraits& c) { c.preserved = true; },       RT_REASON_DYNAMIC },
		{ [](RtCasterTraits& c) { c.position_ok = false; },    RT_REASON_LAYOUT },
		{ [](RtCasterTraits& c) { c.count = 2; },              RT_REASON_LAYOUT },
		{ [](RtCasterTraits& c) { c.base_vertex = -1; },       RT_REASON_LAYOUT },
		{ [](RtCasterTraits& c) { c.vb_stride = 8; },          RT_REASON_LAYOUT },
	};
	for (const auto& c : cases) {
		RtCasterTraits m = Rt_Rigid_Traits();
		c.apply(m);
		CHECK(Rt_Classify(m) == c.reason, "reason %d expected, got %d", static_cast<int>(c.reason), static_cast<int>(Rt_Classify(m)));
	}

	// Several properties: trees and skins before the alpha test, those before the topology, all before the buffer kind.
	t = Rt_Rigid_Traits();
	t.alpha_test = true; t.skin_count = 4;
	CHECK(Rt_Classify(t) == RT_REASON_SKIN, "skin before alpha");
	t = Rt_Rigid_Traits();
	t.triangle_list = false; t.dynamic_buffers = true; t.indexed = false;
	CHECK(Rt_Classify(t) == RT_REASON_TOPOLOGY, "strips stay in the map whatever the buffer");
	// Terrain is traced like an object: unchanging buffers keep their cache entry, rewritten ones go dynamic, and
	// terrain with alpha test or a skin stays in the map.
	t = Rt_Rigid_Traits();
	t.ground = true; t.dynamic_buffers = true;
	CHECK(Rt_Classify(t) == RT_REASON_DYNAMIC, "terrain in a rewritten buffer is a dynamic structure");
	t = Rt_Rigid_Traits();
	t.ground = true; t.alpha_test = true;
	CHECK(Rt_Classify(t) == RT_REASON_ALPHA, "terrain with alpha test");
	// Draws without index buffer count their own vertices; a stride below 12 or fewer than three vertices is no layout.
	t = Rt_Rigid_Traits();
	t.indexed = false; t.count = 11; t.vb_bytes = 0; t.base_vertex = 0;
	CHECK(Rt_Classify(t) == RT_REASON_DYNAMIC && Rt_Vertex_Count(t) == 9, "non-indexed: %u vertices", Rt_Vertex_Count(t));
	t.count = 2;
	CHECK(Rt_Classify(t) == RT_REASON_LAYOUT && Rt_Vertex_Count(t) == 0, "fewer than three vertices");

	for (unsigned r = 0; r < RT_REASON_COUNT; ++r)
		CHECK(Rt_Reason_Name(static_cast<RtReason>(r))[0] != 0 && strcmp(Rt_Reason_Name(static_cast<RtReason>(r)), "?") != 0, "reason %u has no name", r);
	CHECK(strcmp(Rt_Reason_Name(RT_REASON_COUNT), "?") == 0, "out of range reason");
	return true;
}

// Reflections take trees and alpha tested objects as cutouts; nothing else may change its class there.
static bool test_Rt_Classify_Cutout(void)
{
	RtCasterTraits t = Rt_Rigid_Traits();
	CHECK(Rt_Classify_Cutout(t) == RT_REASON_RIGID, "a solid caster keeps its class");
	t.alpha_test = true;
	CHECK(Rt_Classify_Cutout(t) == RT_REASON_RIGID && Rt_Classify(t) == RT_REASON_ALPHA, "a fence");
	t.dynamic_buffers = true;
	CHECK(Rt_Classify_Cutout(t) == RT_REASON_DYNAMIC, "a fence in a rewritten buffer");
	t.triangle_list = false;
	CHECK(Rt_Classify_Cutout(t) == RT_REASON_TOPOLOGY, "strips are not traced");
	t = Rt_Rigid_Traits();
	t.trees = true; t.alpha_test = true;
	CHECK(Rt_Classify_Cutout(t) == RT_REASON_RIGID && Rt_Classify(t) == RT_REASON_TREES, "trees");
	t.preserved = true;
	CHECK(Rt_Classify_Cutout(t) == RT_REASON_DYNAMIC, "trees whose buffer was written after the draw");
	t = Rt_Rigid_Traits();
	t.skin_count = 4; t.alpha_test = true;
	CHECK(Rt_Classify_Cutout(t) == RT_REASON_SKIN, "GPU skins stay out");
	t = Rt_Rigid_Traits();
	t.ground = true; t.alpha_test = true;
	CHECK(Rt_Classify_Cutout(t) == RT_REASON_ALPHA, "alpha tested ground stays out");
	CHECK((RT_MASK_CUTOUTS & (RT_MASK_OBJECTS | RT_MASK_GROUND | RT_MASK_ROCK)) == 0 && RT_MASK_CUTOUTS <= 0xFF, "shadow rays do not see cutouts");
	return true;
}

// The mask shader asks for objects and terrain separately: a wrong mask would give terrain the object rules.
static bool test_Rt_Instance_Mask(void)
{
	RtCasterTraits t = Rt_Rigid_Traits();
	CHECK(Rt_Instance_Mask(t) == RT_MASK_OBJECTS && RT_MASK_OBJECTS == 1, "objects");
	t.ground = true;
	CHECK(Rt_Instance_Mask(t) == RT_MASK_GROUND && RT_MASK_GROUND == 2, "terrain");
	t.rock = true;
	CHECK(Rt_Instance_Mask(t) == RT_MASK_ROCK && RT_MASK_ROCK == 8, "rock mantle");
	t.rock = false;
	// The mask follows the terrain flag in every class, also in a dynamic structure.
	t.dynamic_buffers = true;
	CHECK(Rt_Classify(t) == RT_REASON_DYNAMIC && Rt_Instance_Mask(t) == RT_MASK_GROUND, "dynamic terrain");
	CHECK((RT_MASK_OBJECTS & RT_MASK_GROUND) == 0 && ((RT_MASK_OBJECTS | RT_MASK_GROUND) & RT_MASK_ROCK) == 0 && (RT_MASK_OBJECTS | RT_MASK_GROUND | RT_MASK_ROCK) <= 0xFF, "disjoint bits of the 8-bit mask");
	return true;
}

// Triangles of the structures built anew in a frame: what does not fit stays in the map and takes nothing.
static bool test_Rt_Budget(void)
{
	unsigned used = 0;
	CHECK(Rt_Budget_Take(used, 100, 60) && used == 60, "fits");
	CHECK(!Rt_Budget_Take(used, 100, 41) && used == 60, "does not fit, nothing taken");
	CHECK(Rt_Budget_Take(used, 100, 40) && used == 100, "exactly full");
	CHECK(!Rt_Budget_Take(used, 100, 1) && used == 100, "full");
	CHECK(Rt_Budget_Take(used, 100, 0) && used == 100, "nothing to take");
	used = 0xFFFFFFF0u;
	CHECK(!Rt_Budget_Take(used, 100, 5) && used == 0xFFFFFFF0u, "above the limit already");
	used = 0;
	CHECK(!Rt_Budget_Take(used, RT_FRAME_TRIANGLES, 0xFFFFFFFFu) && used == 0, "no overflow");
	return true;
}

// The cone of the sun for several rays per pixel: the count is limited, the directions the mask shader builds from the
// axes and the points (normalize(axis + x * u + y * v), the points turned in the disk) stay inside the cone.
static bool test_Cloud_Noise(void)
{
	const int n = CLOUD_NOISE_SIZE;
	std::vector<unsigned char> a(static_cast<size_t>(n) * n), b(a.size());
	Cloud_Noise(a.data());
	Cloud_Noise(b.data());
	CHECK(a == b, "same bytes on every call");
	unsigned count[256] = {}, hash = 2166136261u;
	for (unsigned char v : a) { ++count[v]; hash = (hash ^ v) * 16777619u; }
	bool even = true;
	for (unsigned c : count) even = even && c == a.size() / 256;
	CHECK(even, "every value equally often");
	CHECK(hash == 0x46B0452Du, "the same bytes with every compiler (0x%08X)", hash);
	// Tiling and smooth: the step across the border is no larger than the steps inside.
	int inside = 0, border = 0;
	for (int y = 0; y < n; ++y) {
		for (int x = 0; x < n; ++x) {
			const int here = a[static_cast<size_t>(y * n + x)];
			const int dx = abs(here - a[static_cast<size_t>(y * n + (x + 1) % n)]);
			const int dy = abs(here - a[static_cast<size_t>(((y + 1) % n) * n + x)]);
			int &mx = (x == n - 1) ? border : inside, &my = (y == n - 1) ? border : inside;
			if (dx > mx) mx = dx;
			if (dy > my) my = dy;
		}
	}
	CHECK(border <= inside && inside < 40, "tiles without a seam (inside %d, border %d)", inside, border);
	return true;
}

static bool test_Cloud_Field_Constants(void)
{
	const float sun[3] = { 0.6f, 0.0f, 0.8f }, color[3] = { 0.5f, 0.6f, 0.7f };
	CloudFieldConstants c;
	Cloud_Field_Constants(sun, 1.0f, 0, color, c);
	CHECK(fabsf(c.sun[0] - 0.75f) < 1e-6f && c.sun[1] == 0.0f, "way toward the sun per unit of height");
	CHECK(c.sun[3] > 0.0f && c.sun[3] < 1.0f && c.color[1] == 0.6f, "strength and color");
	CHECK(c.drift[0] == 0.0f && c.drift[3] == 0.0f, "no drift at time 0");
	Cloud_Field_Constants(sun, 0.0f, 0, color, c);
	CHECK(c.sun[3] == 0.0f, "off");
	Cloud_Field_Constants(sun, 2.0f, 4000000000u, color, c);
	CHECK(c.sun[3] == 1.0f, "never more than a full shadow");
	for (float d : c.drift) CHECK(d >= 0.0f && d <= 1.0f, "offsets stay small after weeks");
	const float low[3] = { 0.0f, 1.0f, 0.01f };
	Cloud_Field_Constants(low, 1.0f, 0, color, c);
	CHECK(fabsf(c.sun[1]) <= 4.001f, "a low sun does not throw the shadow away");
	CHECK(Cloud_Cover(c, 0.0f, 0.0f) == 0.0f && Cloud_Cover(c, 1.0f, 1.0f) == 1.0f, "gaps and full cloud");
	// Share of the map under clouds: neither overcast nor clear, about even over the drift.
	std::vector<unsigned char> noise(static_cast<size_t>(CLOUD_NOISE_SIZE) * CLOUD_NOISE_SIZE);
	Cloud_Noise(noise.data());
	double sum = 0.0;
	for (int y = 0; y < 128; ++y)
		for (int x = 0; x < 128; ++x)
			sum += Cloud_Cover(c, noise[static_cast<size_t>(y * 2 * CLOUD_NOISE_SIZE + x * 2)] / 255.0f,
				noise[static_cast<size_t>(((y * 5 + 31) & 255) * CLOUD_NOISE_SIZE + ((x * 5 + 77) & 255))] / 255.0f);
	sum /= 128.0 * 128.0;
	CHECK(sum > 0.25 && sum < 0.5, "cover %.3f", sum);
	return true;
}

static bool test_Sky_Directions(void)
{
	float d[SKY_DIRECTIONS][4];
	Sky_Directions(d);
	float sum[3] = {}, low = 1.0f, quadrant[4] = {};
	for (int i = 0; i < SKY_DIRECTIONS; ++i) {
		const float (&v)[4] = d[i];
		CHECK(fabsf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2] - 1.0f) < 1e-4f && v[2] > 0.0f && v[3] == 0.0f, "direction %d", i);
		for (int k = 0; k < 3; ++k) sum[k] += v[k] / static_cast<float>(SKY_DIRECTIONS);
		if (v[2] < low) low = v[2];
		quadrant[(v[0] < 0.0f ? 1 : 0) + (v[1] < 0.0f ? 2 : 0)] += 1.0f;
		for (int j = 0; j < i; ++j) CHECK(v[0] * d[j][0] + v[1] * d[j][1] + v[2] * d[j][2] < 0.999f, "directions %d and %d are the same", j, i);
	}
	// As dense as the cosine: the mean is 2/3 up and leans to no side.
	CHECK(fabsf(sum[2] - 2.0f / 3.0f) < 0.01f && fabsf(sum[0]) < 0.05f && fabsf(sum[1]) < 0.05f, "mean %f %f %f",
		static_cast<double>(sum[0]), static_cast<double>(sum[1]), static_cast<double>(sum[2]));
	CHECK(low < 0.2f, "directions close to the surface");
	for (const float q : quadrant) CHECK(q >= 6.0f && q <= 10.0f, "%f directions in a quarter", static_cast<double>(q));
	// The rays of one pixel differ in height.
	for (int k = 0; k < 16; ++k) CHECK(fabsf(d[k * SKY_RAYS][2] - d[k * SKY_RAYS + 1][2]) > 0.1f, "rays of pattern %d", k);
	return true;
}

static bool test_Smoke_Record(void)
{
	static SmokeRecord record;
	static RenderParticleInstance in[SMOKE_MAX_PARTICLES], out[SMOKE_MAX_PARTICLES];
	for (int i = 0; i < SMOKE_MAX_PARTICLES; ++i) in[i].x = static_cast<float>(i);
	int texture[SMOKE_MAX_GROUPS + 1] = {};
	const float whole[4][2] = { { 1, 0 }, { 1, 1 }, { 0, 1 }, { 0, 0 } }, half[4][2] = { { 0.5f, 0 }, { 0.5f, 1 }, { 0, 1 }, { 0, 0 } };
	// Runs in sorted drawing order: a texture comes back, the same one with another frame is a group of its own.
	CHECK(Smoke_Add(record, &texture[0], whole, in, 3), "first texture");
	CHECK(Smoke_Add(record, &texture[1], whole, in + 3, 2), "second texture");
	CHECK(!Smoke_Add(record, &texture[0], whole, in + 5, 4), "first texture again");
	CHECK(Smoke_Add(record, &texture[0], half, in + 9, 1), "another frame");
	CHECK(!Smoke_Add(record, nullptr, whole, in, 5) && !Smoke_Add(record, &texture[2], whole, in, 0), "nothing to add");
	CHECK(record.groups == 3 && record.count == 10, "%u groups, %u particles", record.groups, record.count);
	Smoke_Sort(record, out);
	const float order[10] = { 0, 1, 2, 5, 6, 7, 8, 3, 4, 9 };
	for (int i = 0; i < 10; ++i) CHECK(out[i].x == order[i], "place %d holds %f", i, static_cast<double>(out[i].x));
	CHECK(record.group[0].first == 0 && record.group[0].count == 7 && record.group[1].first == 7 && record.group[1].count == 2 &&
		record.group[2].first == 9 && record.group[2].count == 1, "ranges of the groups");
	// Too many textures, then too many particles: the rest is left out.
	for (int i = 1; i <= SMOKE_MAX_GROUPS; ++i) Smoke_Add(record, &texture[i], whole, in, 1);
	CHECK(record.groups == SMOKE_MAX_GROUPS && record.count == 10 + SMOKE_MAX_GROUPS - 2, "%u groups, %u particles", record.groups, record.count);
	Smoke_Add(record, &texture[0], whole, in, SMOKE_MAX_PARTICLES);
	CHECK(record.count == SMOKE_MAX_PARTICLES, "%u particles", record.count);
	CHECK(!Smoke_Add(record, &texture[0], whole, in, 1) && record.count == SMOKE_MAX_PARTICLES, "full");
	Smoke_Sort(record, out);
	const SmokeGroup& last = record.group[record.groups - 1];
	CHECK(last.first + last.count == SMOKE_MAX_PARTICLES, "groups cover everything");
	return true;
}

static bool test_Snow_Field(void)
{
	SnowFieldInput in = { { 1000.0f, 2000.0f, 400.0f }, { 0.6f, 0.0f, -0.8f }, 0, 1.0f, 1.0f, 4.0f, 5.0f };
	SnowFieldConstants a, b;
	Snow_Field_Constants(in, a);
	CHECK(a.flakes > 0 && a.layer[SNOW_LAYERS - 1][0] == static_cast<float>(a.flakes), "the last layer ends with the last flake");
	CHECK(a.layer[0][0] < a.layer[1][0] && a.layer[1][0] < a.layer[2][0], "layers in order");
	for (const float (&p)[4] : a.phase) CHECK(p[0] == 0.0f && p[1] == 0.0f && p[2] == 0.0f, "no way at time 0");
	CHECK(fabsf(a.center[0][2] + 0.5f * a.layer[0][2] - 408.0f) < 0.01f, "the wide layer ends just above the camera");
	// Later the same way in every layer: phase times box, whatever the box.
	in.milliseconds = 10000;
	Snow_Field_Constants(in, b);
	for (int l = 0; l < SNOW_LAYERS; ++l) {
		for (int c = 0; c < SNOW_CLASSES; ++c) {
			const float* p = b.phase[l * SNOW_CLASSES + c];
			const float* q = b.phase[c];
			CHECK(fabsf((1.0f - p[2]) * b.layer[l][2] - (1.0f - q[2]) * b.layer[0][2]) < 0.05f, "same fall in layer %d class %d", l, c);
			CHECK(fabsf(p[0] * b.layer[l][1] - q[0] * b.layer[0][1]) < 0.05f, "same drift in layer %d class %d", l, c);
		}
	}
	// Weeks later everything is still in range, the most snow is limited and none is none.
	in.milliseconds = 4000000000u;
	in.strength = 100.0f;
	in.density = 100.0f;
	Snow_Field_Constants(in, b);
	for (const float (&p)[4] : b.phase)
		for (int k = 0; k < 3; ++k) CHECK(p[k] >= 0.0f && p[k] < 1.0f, "phase %f", static_cast<double>(p[k]));
	for (float s : b.swirl) CHECK(s >= 0.0f && s <= 6.2832f, "angle");
	CHECK(b.flakes <= a.flakes * 3, "limit");
	in.strength = 0.0f;
	Snow_Field_Constants(in, b);
	CHECK(b.flakes == 0, "off");
	// The wind has gusts but never turns back.
	double last = Snow_Wind_Way(0.0), slow = 1e9, fast = 0.0;
	CHECK(last == 0.0, "starts at 0");
	for (int i = 1; i <= 1000; ++i) {
		const double way = Snow_Wind_Way(i * 0.1), step = (way - last) * 10.0;
		if (step < slow) slow = step;
		if (step > fast) fast = step;
		last = way;
	}
	CHECK(slow > 0.0 && fast > 2.0 * slow, "wind %.2f to %.2f", slow, fast);
	return true;
}

static bool test_Ground_Smooth(void)
{
	CHECK(Ground_Blocks(0) == 0 && Ground_Blocks(1) == 1 && Ground_Blocks(4) == 1 && Ground_Blocks(5) == 2, "blocks");
	std::vector<unsigned char> h(static_cast<size_t>(41 * 23), static_cast<unsigned char>(40));
	std::vector<float> out(static_cast<size_t>(Ground_Blocks(41) * Ground_Blocks(23)));
	Ground_Smooth(h.data(), 41, 23, 0.625f, out.data());
	bool flat = true;
	for (float v : out) flat = flat && fabsf(v - 25.0f) < 1e-4f;
	CHECK(flat, "a plain stays a plain, also at the border");
	h[static_cast<size_t>(8 * 41 + 20)] = 255;		// a single peak hardly lifts the ground
	Ground_Smooth(h.data(), 41, 23, 0.625f, out.data());
	float top = 0.0f;
	for (float v : out) top = (v > top) ? v : top;
	CHECK(top > 25.0f && top < 28.0f, "peak smoothed (%.2f)", top);
	return true;
}

static bool test_Rt_Choose_Lights(void)
{
	// Strength decides; at most limit lights, and no more than there are.
	const RtLightRank lights[4] = { { 0.0f, 0.0f, 0.0f, 100.0f, 10.0f }, { 500.0f, 0.0f, 0.0f, 100.0f, 8.0f },
									{ 0.0f, 500.0f, 0.0f, 100.0f, 6.0f }, { 900.0f, 0.0f, 0.0f, 100.0f, 30.0f } };
	bool chosen[4];
	CHECK(Rt_Choose_Lights(lights, 4, 2, nullptr, 0, chosen) == 2, "as many as the limit");
	CHECK(chosen[0] && !chosen[1] && !chosen[2] && chosen[3], "the strongest two");
	CHECK(Rt_Choose_Lights(lights, 4, 9, nullptr, 0, chosen) == 4 && chosen[0] && chosen[1] && chosen[2] && chosen[3], "fewer than the limit: all");
	CHECK(Rt_Choose_Lights(lights, 4, 0, nullptr, 0, chosen) == 0 && !chosen[0] && !chosen[3], "limit 0: none");
	CHECK(Rt_Choose_Lights(lights, 0, 2, nullptr, 0, chosen) == 0, "no lights");

	// A light that had a shadow keeps it against a slightly stronger one, not against a much stronger one.
	const RtLightRank previous[1] = { { 510.0f, 0.0f, 0.0f, 100.0f, 8.0f } };
	CHECK(Rt_Choose_Lights(lights, 3, 1, previous, 1, chosen) == 1 && chosen[1] && !chosen[0], "keeps its shadow");
	CHECK(Rt_Choose_Lights(lights, 4, 1, previous, 1, chosen) == 1 && chosen[3] && !chosen[1], "a much stronger light takes it");
	const RtLightRank elsewhere[1] = { { 530.0f, 0.0f, 0.0f, 100.0f, 8.0f } };
	CHECK(Rt_Choose_Lights(lights, 3, 1, elsewhere, 1, chosen) == 1 && chosen[0], "another place is another light");
	return true;
}

static bool test_Light_Longest_Run(void)
{
	unsigned first = 99, last = 99;
	const bool none[3] = { false, false, false };
	CHECK(!Light_Longest_Run(none, 3, first, last) && !Light_Longest_Run(none, 0, first, last), "nothing in sight");
	const bool all[3] = { true, true, true };
	CHECK(Light_Longest_Run(all, 3, first, last) && first == 0 && last == 2, "all in sight");
	const bool gaps[8] = { true, false, true, true, true, false, true, true };
	CHECK(Light_Longest_Run(gaps, 8, first, last) && first == 2 && last == 4, "the longest part");
	const bool end[4] = { true, false, true, true };
	CHECK(Light_Longest_Run(end, 4, first, last) && first == 2 && last == 3, "up to the end");
	const bool equal[5] = { true, true, false, true, true };
	CHECK(Light_Longest_Run(equal, 5, first, last) && first == 0 && last == 1, "the first of equal ones");
	return true;
}

static bool test_Light_Merge_Spots(void)
{
	CHECK(Light_Merge_Spots(nullptr, 0, 40.0f, 2.0f) == 0, "no spots");
	LightSpot spots[5] = { { 0.0f, 0.0f, 10.0f, 0.2f, 0.1f, 0.0f, 1 }, { 300.0f, 0.0f, 0.0f, 0.4f, 0.4f, 0.4f, 1 },
						   { 20.0f, 0.0f, 10.0f, 0.2f, 0.1f, 0.0f, 1 }, { 10.0f, 30.0f, 10.0f, 0.2f, 0.1f, 0.0f, 1 },
						   { 10.0f, 10.0f, 10.0f, 0.2f, 0.1f, 0.0f, 1 } };
	CHECK(Light_Merge_Spots(spots, 5, 40.0f, 1.5f) == 2, "one group and one alone");
	CHECK(spots[0].count == 4 && spots[1].count == 1, "sizes");
	CHECK(fabsf(spots[0].x - 10.0f) < 1e-4f && fabsf(spots[0].y - 10.0f) < 1e-4f && fabsf(spots[0].z - 10.0f) < 1e-4f, "mean position");
	CHECK(fabsf(spots[0].r - 0.3f) < 1e-6f && fabsf(spots[0].g - 0.15f) < 1e-6f, "four are at most 1.5 times as bright");
	CHECK(spots[1].x == 300.0f && spots[1].r == 0.4f, "the one alone is unchanged");
	LightSpot two[2] = { { 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1 }, { 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1 } };
	CHECK(Light_Merge_Spots(two, 2, 40.0f, 9.0f) == 1 && fabsf(two[0].r - sqrtf(2.0f)) < 1e-6f, "square root of the count");
	return true;
}

static bool test_Light_Split_Cloud(void)
{
	unsigned char part[8];
	const LightPoint dark[2] = { { 0.0f, 0.0f, 0.0f, 0.0f }, { 9.0f, 0.0f, 0.0f, 0.0f } };
	CHECK(Light_Split_Cloud(dark, 2, part) == 0.0f && part[0] == 0 && part[1] == 0, "no weight");

	// A ring on the ground: cut across x and y, one part per quarter.
	const LightPoint ring[4] = { { 110.0f, 60.0f, 5.0f, 1.0f }, { 90.0f, 60.0f, 5.0f, 1.0f }, { 110.0f, 40.0f, 5.0f, 1.0f }, { 90.0f, 40.0f, 5.0f, 1.0f } };
	CHECK(fabsf(Light_Split_Cloud(ring, 4, part) - sqrtf(200.0f)) < 1e-3f, "distance from the center");
	CHECK(part[0] == 3 && part[1] == 2 && part[2] == 1 && part[3] == 0, "quarters of the ring");

	// A column: cut across its height and the wider ground axis.
	const LightPoint column[4] = { { 0.0f, 4.0f, 0.0f, 1.0f }, { 0.0f, -4.0f, 0.0f, 1.0f }, { 1.0f, 4.0f, 200.0f, 1.0f }, { 1.0f, -4.0f, 200.0f, 1.0f } };
	Light_Split_Cloud(column, 4, part);
	CHECK(part[0] == 1 && part[1] == 0 && part[2] == 3 && part[3] == 2, "bottom and top of the column");

	// The weight moves the center.
	const LightPoint heavy[2] = { { 0.0f, 0.0f, 0.0f, 3.0f }, { 40.0f, 0.0f, 0.0f, 1.0f } };
	CHECK(fabsf(Light_Split_Cloud(heavy, 2, part) - sqrtf(300.0f)) < 1e-3f, "weighted");
	return true;
}

static bool test_Rt_Cone(void)
{
	CHECK(RT_MAX_RAYS == 8, "the shader array holds eight points");
	CHECK(Rt_Ray_Count(0) == 0 && Rt_Ray_Count(1) == 1 && Rt_Ray_Count(4) == 4 && Rt_Ray_Count(8) == 8, "within the limit");
	CHECK(Rt_Ray_Count(9) == 8 && Rt_Ray_Count(0xFFFFFFFFu) == 8, "above the limit");

	CHECK(fabsf(Rt_Cone_Radius(0.04f, 1.0f) - 0.02f) < 1e-7f, "half the penumbra width per distance");
	CHECK(fabsf(Rt_Cone_Radius(0.04f, 2.0f) - 0.04f) < 1e-7f, "scales with softshadows");
	CHECK(Rt_Cone_Radius(0.0f, 1.0f) == 0.0f && Rt_Cone_Radius(0.04f, 0.0f) == 0.0f && Rt_Cone_Radius(-1.0f, 1.0f) == 0.0f, "no width, no cone");

	// One ray is the sun's direction itself, whatever the axes.
	float points[RT_MAX_RAYS][2];
	Rt_Cone_Points(1, points);
	CHECK(points[0][0] == 0.0f && points[0][1] == 0.0f, "one ray in the center");
	Rt_Cone_Points(0, points);
	CHECK(points[0][0] == 0.0f && points[0][1] == 0.0f, "none: zero points");
	Rt_Cone_Points(100, points);
	CHECK(points[7][0] != 0.0f || points[7][1] != 0.0f, "more than the limit: the limit");

	const float radius = 0.02f;
	const float cos_limit = 1.0f / sqrtf(1.0f + radius * radius);
	const float axes[4][3] = { { 0.0f, 0.0f, 1.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, { 0.3f, -0.5f, 0.8124038f } };
	for (int a = 0; a < 4; ++a) {
		const float (&axis)[3] = axes[a];
		float u[3], v[3];
		Rt_Cone_Basis(axis, radius, u, v);
		const float uv = u[0] * v[0] + u[1] * v[1] + u[2] * v[2];
		const float ua = u[0] * axis[0] + u[1] * axis[1] + u[2] * axis[2];
		const float va = v[0] * axis[0] + v[1] * axis[1] + v[2] * axis[2];
		const float ul = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
		const float vl = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
		CHECK(fabsf(uv) < 1e-6f && fabsf(ua) < 1e-6f && fabsf(va) < 1e-6f, "axes %d perpendicular", a);
		CHECK(fabsf(ul - radius) < 1e-6f && fabsf(vl - radius) < 1e-6f, "axes %d as long as the radius", a);

		for (unsigned n = 1; n <= RT_MAX_RAYS; ++n) {
			Rt_Cone_Points(n, points);
			float widest = 0.0f;
			for (unsigned i = 0; i < n; ++i) {
				const float r2 = points[i][0] * points[i][0] + points[i][1] * points[i][1];
				CHECK(r2 < 1.0f, "n %u point %u inside the unit disk", n, i);
				if (n > 1) CHECK(fabsf(r2 - (static_cast<float>(i) + 0.5f) / static_cast<float>(n)) < 1e-5f, "n %u point %u: equal area", n, i);
				for (unsigned j = 0; j < i; ++j)
					CHECK(fabsf(points[i][0] - points[j][0]) + fabsf(points[i][1] - points[j][1]) > 0.05f || n == 1, "n %u points %u and %u apart", n, i, j);
				// The turn per pixel (the shader's 4x4 pattern) must keep the direction inside the cone.
				for (int k = 0; k < 16; ++k) {
					const float turn = static_cast<float>(k) * (6.2831853f / 16.0f);
					const float c = cosf(turn), s = sinf(turn);
					const float x = c * points[i][0] - s * points[i][1], y = s * points[i][0] + c * points[i][1];
					float d[3];
					for (int m = 0; m < 3; ++m) d[m] = axis[m] + u[m] * x + v[m] * y;
					const float len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
					for (int m = 0; m < 3; ++m) d[m] /= len;
					const float cosine = d[0] * axis[0] + d[1] * axis[1] + d[2] * axis[2];
					CHECK(fabsf(sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) - 1.0f) < 1e-6f, "unit length");
					CHECK(cosine >= cos_limit - 1e-6f, "n %u point %u turn %d inside the cone (cos %.6f)", n, i, k, cosine);
					if (n == 1) CHECK(cosine > 1.0f - 1e-6f, "one ray goes to the sun");
				}
				if (r2 > widest) widest = r2;
			}
			// The points fill the disk: the outermost lies near its edge.
			if (n >= 4) CHECK(widest > 0.7f, "n %u fills the disk (outermost r^2 %.3f)", n, widest);
		}
	}
	return true;
}

static bool test_Rt_Vertex_Count(void)
{
	RtCasterTraits t = Rt_Rigid_Traits();
	CHECK(Rt_Vertex_Count(t) == 1000, "whole buffer: %u", Rt_Vertex_Count(t));
	t.base_vertex = 100;
	CHECK(Rt_Vertex_Count(t) == 900, "from the base vertex: %u", Rt_Vertex_Count(t));
	t.vb_offset = 64;
	CHECK(Rt_Vertex_Count(t) == 898, "after the stream offset: %u", Rt_Vertex_Count(t));
	t.base_vertex = 998;
	CHECK(Rt_Vertex_Count(t) == 0, "fewer than three vertices left: %u", Rt_Vertex_Count(t));
	t.base_vertex = 0; t.vb_stride = 0;
	CHECK(Rt_Vertex_Count(t) == 0, "no stride");
	t.vb_stride = 32; t.vb_offset = t.vb_bytes + 1;
	CHECK(Rt_Vertex_Count(t) == 0, "offset behind the buffer");
	// The vertices the structure reads never reach past the buffer.
	t = Rt_Rigid_Traits(); t.vb_bytes = 32 * 10 + 20; t.base_vertex = 3;
	const unsigned n = Rt_Vertex_Count(t);
	CHECK(n == 7 && (3 + n) * 32 <= t.vb_bytes, "partial last vertex: %u", n);
	return true;
}

// The engine multiplies row vectors (v * M); the acceleration structure multiplies columns (T * v).
static bool test_Rt_Transform(void)
{
	// Rotation about z by 90 degrees, a scale and a translation: row 0 maps x to (0, sx, 0).
	const float m[4][4] = {
		{  0.0f, 2.0f, 0.0f, 0.0f },
		{ -3.0f, 0.0f, 0.0f, 0.0f },
		{  0.0f, 0.0f, 4.0f, 0.0f },
		{ 10.0f, 20.0f, 30.0f, 1.0f },
	};
	float t[3][4];
	Rt_Transform_From_Row_Matrix(m, t);
	const float points[][3] = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, { 5.0f, -7.0f, 11.0f } };
	for (const auto& p : points) {
		float expected[3], got[3];
		for (int j = 0; j < 3; ++j) expected[j] = p[0] * m[0][j] + p[1] * m[1][j] + p[2] * m[2][j] + m[3][j];
		for (int j = 0; j < 3; ++j) got[j] = t[j][0] * p[0] + t[j][1] * p[1] + t[j][2] * p[2] + t[j][3];
		for (int j = 0; j < 3; ++j)
			CHECK(fabsf(expected[j] - got[j]) < 1e-5f, "point (%g,%g,%g) component %d: %g, expected %g", p[0], p[1], p[2], j, got[j], expected[j]);
	}
	CHECK(t[0][3] == 10.0f && t[1][3] == 20.0f && t[2][3] == 30.0f, "translation in the last column");
	CHECK(t[0][1] == -3.0f && t[1][0] == 2.0f, "not transposed twice");

	const float identity[4][4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } };
	Rt_Transform_From_Row_Matrix(identity, t);
	for (int r = 0; r < 3; ++r)
		for (int c = 0; c < 4; ++c) CHECK(t[r][c] == (r == c ? 1.0f : 0.0f), "identity (%d,%d)", r, c);
	return true;
}

static bool test_Rt_Key(void)
{
	int a = 0, b = 0;
	const RtKey k = { &a, &b, 16, 32, 6, 300, 4 };
	RtKey o = k;
	CHECK(Rt_Key_Equal(k, o), "equal keys");
	o = k; o.vb = &b; CHECK(!Rt_Key_Equal(k, o), "vertex buffer");
	o = k; o.ib = &a; CHECK(!Rt_Key_Equal(k, o), "index buffer");
	o = k; o.vb_offset = 0; CHECK(!Rt_Key_Equal(k, o), "vertex offset");
	o = k; o.vb_stride = 36; CHECK(!Rt_Key_Equal(k, o), "stride");
	o = k; o.start = 0; CHECK(!Rt_Key_Equal(k, o), "first index");
	o = k; o.count = 3; CHECK(!Rt_Key_Equal(k, o), "index count");
	o = k; o.base_vertex = -4; CHECK(!Rt_Key_Equal(k, o), "base vertex");
	return true;
}

struct RtCacheCounter
{
	unsigned released;
	void*	 last;
};

static void Rt_Count_Release(void* user, void* handle)
{
	RtCacheCounter* c = static_cast<RtCacheCounter*>(user);
	++c->released;
	c->last = handle;
}

static bool test_Rt_Blas_Cache(void)
{
	RtCacheCounter counter = {};
	char buffers[6];
	int handles[8];
	RtKey k0 = { &buffers[0], &buffers[1], 0, 32, 0, 30, 0 };
	RtKey k1 = { &buffers[0], &buffers[1], 0, 32, 30, 30, 0 };		// same buffers, another range
	RtKey k2 = { &buffers[2], &buffers[3], 0, 32, 0, 30, 0 };
	{
		RtBlasCache cache(3, 600, Rt_Count_Release, &counter);
		CHECK(cache.Find(k0, 1) == nullptr && cache.Size() == 0, "empty cache");
		CHECK(cache.Add(k0, &handles[0], 1) && cache.Add(k1, &handles[1], 1) && cache.Add(k2, &handles[2], 1), "adding");
		CHECK(cache.Size() == 3 && cache.Find(k1, 2) == &handles[1], "find");
		CHECK(cache.Uses_Buffer(&buffers[0]) && cache.Uses_Buffer(&buffers[3]) && !cache.Uses_Buffer(&buffers[4]), "buffers in use");

		// Full: everything was used in frame 2 or 1; frame 2 touched only k1, so in frame 2 the older ones can go.
		RtKey k3 = { &buffers[4], &buffers[5], 0, 32, 0, 30, 0 };
		CHECK(cache.Add(k3, &handles[3], 2), "the unused entry makes room");
		CHECK(counter.released == 1 && (counter.last == &handles[0] || counter.last == &handles[2]), "oldest unused entry released");
		CHECK(cache.Size() == 3 && cache.Find(k1, 2) == &handles[1], "the entry used in this frame stays");
		// Entries all used in this frame: no room, the handle is not taken (and not released by the cache).
		RtKey k4 = { &buffers[4], &buffers[0], 0, 32, 3, 30, 0 };
		cache.Find(k3, 3);
		unsigned survivors = 0;
		for (RtKey* k : { &k0, &k2 }) if (cache.Find(*k, 3)) ++survivors;
		CHECK(survivors == 1 && cache.Find(k1, 3) == &handles[1], "one of the two old entries was replaced");
		CHECK(!cache.Add(k4, &handles[4], 3), "full of entries used in this frame");
		CHECK(counter.released == 1, "a refused handle stays with the caller");

		// A written buffer takes every entry built from it.
		counter = RtCacheCounter();
		cache.Buffer_Written(&buffers[1]);			// index buffer of k0 and k1
		CHECK(cache.Find(k1, 4) == nullptr && cache.Find(k0, 4) == nullptr, "entries of the written buffer gone");
		CHECK(counter.released >= 1 && !cache.Uses_Buffer(&buffers[1]), "released");
		const unsigned before = counter.released;
		cache.Buffer_Written(&buffers[1]);
		cache.Buffer_Written(nullptr);
		CHECK(counter.released == before, "a buffer without entries releases nothing");

		counter = RtCacheCounter();
		const unsigned left = cache.Size();
		cache.Clear();
		CHECK(cache.Size() == 0 && counter.released == left, "clear releases what is left: %u of %u", counter.released, left);
	}

	// Expiry: not used for more than the idle limit.
	counter = RtCacheCounter();
	{
		RtBlasCache cache(8, 10, Rt_Count_Release, &counter);
		CHECK(cache.Add(k0, &handles[0], 100) && cache.Add(k2, &handles[2], 100), "adding");
		cache.Find(k2, 105);
		cache.Expire(110);
		CHECK(counter.released == 0 && cache.Size() == 2, "idle for exactly the limit stays");
		cache.Expire(111);
		CHECK(counter.released == 1 && counter.last == &handles[0] && cache.Size() == 1, "idle for more than the limit goes");
		cache.Find(k2, 4000000000u);
		cache.Expire(4000000005u);
		CHECK(cache.Size() == 1, "recently used");
		cache.Expire(5u);				// frame counter wrapped around: 11 frames idle
		CHECK(cache.Size() == 0 && counter.released == 2, "wrap-around of the frame counter");
	}
	// The destructor releases what is left.
	counter = RtCacheCounter();
	{
		RtBlasCache cache(8, 10, Rt_Count_Release, &counter);
		cache.Add(k0, &handles[0], 1);
		cache.Add(k1, &handles[1], 1);
	}
	CHECK(counter.released == 2, "destructor released %u", counter.released);
	return true;
}

// Structures of one scene pass (RenderCore::rt_frame_cache, no idle frames): equal draws share one, nothing is released
// before the owner clears the cache at the end of the pass, and every structure is released exactly once.
struct RtOrderLog
{
	int		order[16];
	unsigned count;
};

static void Rt_Log_Release(void* user, void* handle)
{
	RtOrderLog* log = static_cast<RtOrderLog*>(user);
	if (log->count < 16) log->order[log->count++] = *static_cast<int*>(handle);
}

static bool test_Rt_Frame_Lifetime(void)
{
	RtOrderLog log = {};
	char buffers[4];
	int blas[3] = { 1, 2, 3 };
	const RtKey a = { &buffers[0], &buffers[1], 0, 32, 0, 30, 0 };
	const RtKey b = { &buffers[0], &buffers[1], 0, 32, 30, 30, 0 };		// the same buffers, the next range
	const RtKey c = { &buffers[2], nullptr, 256, 32, 0, 9, 0 };			// a draw without index buffer
	RtBlasCache frame(64, 0, Rt_Log_Release, &log);
	for (unsigned pass = 0; pass < 3; ++pass) {
		const unsigned f = 10 + pass;
		log = RtOrderLog();
		CHECK(frame.Find(a, f) == nullptr && frame.Size() == 0, "pass %u starts empty", pass);
		CHECK(frame.Add(a, &blas[0], f) && frame.Add(b, &blas[1], f) && frame.Add(c, &blas[2], f), "adding");
		CHECK(frame.Find(a, f) == &blas[0] && frame.Find(c, f) == &blas[2], "equal draws share a structure");
		CHECK(frame.Uses_Buffer(&buffers[0]) && frame.Uses_Buffer(&buffers[2]) && !frame.Uses_Buffer(&buffers[3]), "buffers in use");
		frame.Expire(f);			// the same pass: used in this frame, nothing is idle
		CHECK(log.count == 0 && frame.Size() == 3, "nothing is released during the pass");
		frame.Clear();
		CHECK(log.count == 3 && frame.Size() == 0, "all released once: %u", log.count);
		CHECK(!frame.Uses_Buffer(&buffers[0]) && !frame.Uses_Buffer(&buffers[2]), "no buffer in use after the pass");
		frame.Clear();
		CHECK(log.count == 3, "a second clear releases nothing");
	}
	return true;
}

// The index buffer of a terrain tile: the pattern HeightMapRenderObjClass fills its index buffer with, four vertices per cell.
static bool test_Rt_Take_Instance(void)
{
	// The fullest scene: every tile, then every caster the recording holds. Each gets its own entry inside the list.
	unsigned count = 0;
	for (unsigned i = 0; i < RT_TILE_MAX + 8192u; ++i) {
		const unsigned id = Rt_Take_Instance(count);
		CHECK(id == i && id < RT_INSTANCE_MAX && count == i + 1, "entry %u: id %u, count %u", i, id, count);
	}
	// Beyond that there is none, and the count stays the number of valid entries.
	for (unsigned i = 0; i < 3; ++i) {
		CHECK(Rt_Take_Instance(count) == RT_INSTANCE_MAX && count == RT_INSTANCE_MAX, "full list, count %u", count);
	}
	return true;
}

static bool test_Rt_Tile_Indices(void)
{
	static unsigned short ib[RT_TILE_INDICES];
	Rt_Tile_Indices(ib);
	// Every vertex of the tile (4 per cell) lies in the cell's own four.
	for (unsigned i = 0; i < RT_TILE_INDICES; ++i)
		CHECK(ib[i] / 4u == i / 6, "index %u points into cell %u instead of %u", i, ib[i] / 4u, i / 6);
	const unsigned short first[6] = { 0, 2, 3, 0, 1, 2 };
	const unsigned short second[6] = { 4, 6, 7, 4, 5, 6 };
	CHECK(memcmp(ib, first, sizeof(first)) == 0 && memcmp(ib + 6, second, sizeof(second)) == 0, "the pattern of the first cells");
	CHECK(ib[RT_TILE_INDICES - 1] == RT_TILE_VERTICES - 2 && ib[RT_TILE_INDICES - 6] == RT_TILE_VERTICES - 4, "the last cell");
	CHECK(RT_TILE_VERTICES == RT_TILE_CELLS * RT_TILE_CELLS * 4 && RT_TILE_INDICES == RT_TILE_CELLS * RT_TILE_CELLS * 6, "sizes");
	return true;
}

// Tiles by position: a version change drops the old buffer, idle tiles expire, everything is released once.
static bool test_Rt_Tile_Table(void)
{
	int handles[4] = { 1, 2, 3, 4 };
	RtCacheCounter counter = {};
	{
		RtTileTable table(10, Rt_Count_Release, &counter);
		CHECK(table.Find(0, 0, 1, 100) == nullptr && table.Size() == 0, "empty");
		table.Add(0, 0, 1, &handles[0], 100);
		table.Add(32, 0, 1, &handles[1], 100);
		table.Add(0, 32, 5, &handles[2], 100);
		CHECK(table.Size() == 3, "three tiles");
		CHECK(table.Find(0, 0, 1, 101) == &handles[0] && table.Find(32, 0, 1, 101) == &handles[1], "same version found");
		CHECK(table.Find(0, 32, 5, 101) == &handles[2] && counter.released == 0, "the position and the version both count");
		CHECK(table.Find(-32, 0, 1, 101) == nullptr && table.Find(0, -32, 1, 101) == nullptr, "negative positions are other tiles");
		// Another version: the buffer goes, the tile is gone until it is stored again.
		CHECK(table.Find(0, 0, 2, 102) == nullptr, "new version");
		CHECK(counter.released == 1 && counter.last == &handles[0] && table.Size() == 2, "old buffer released");
		CHECK(table.Find(0, 0, 1, 102) == nullptr, "the old version does not come back");
		table.Add(0, 0, 2, &handles[3], 102);
		CHECK(table.Find(0, 0, 2, 103) == &handles[3], "stored with the new version");
		// Storing over a tile releases what was there.
		counter = RtCacheCounter();
		table.Add(32, 0, 9, &handles[0], 103);
		CHECK(counter.released == 1 && counter.last == &handles[1], "replaced buffer released");
		// Expiry: the tile at (0, 32) was used last in frame 101, the other two in 103.
		counter = RtCacheCounter();
		table.Expire(112);
		CHECK(counter.released == 1 && counter.last == &handles[2] && table.Size() == 2, "idle for more than the limit goes");
		table.Expire(113);
		CHECK(counter.released == 1 && table.Size() == 2, "idle for exactly the limit stays");
		table.Expire(114);
		CHECK(counter.released == 3 && table.Size() == 0, "everything idle goes");
		table.Add(64, 64, 1, &handles[1], 200);
		table.Add(64, 64, 1, &handles[1], 201);
		counter = RtCacheCounter();
		table.Add(0, 0, 1, nullptr, 201);
		CHECK(table.Size() == 1 && counter.released == 0, "no handle, no entry; the same handle twice is not released");
	}
	CHECK(counter.released == 1, "the destructor released what was left");
	return true;
}

static bool test_Vulkan_Describe_Missing(void)
{
	char text[256];
	Vulkan_Describe_Missing(0, text, sizeof(text));
	CHECK(text[0] == 0, "nothing missing gives '%s'", text);
	Vulkan_Describe_Missing(VULKAN_MISSING_API_1_3 | VULKAN_MISSING_SWAPCHAIN, text, sizeof(text));
	CHECK(strcmp(text, "Vulkan 1.3, VK_KHR_swapchain") == 0, "got '%s'", text);
	// Every bit has a name.
	for (unsigned bit = 0; bit < VULKAN_MISSING_COUNT; ++bit) {
		Vulkan_Describe_Missing(1u << bit, text, sizeof(text));
		CHECK(text[0] != 0 && strchr(text, ',') == nullptr, "bit %u gives '%s'", bit, text);
	}
	// A short buffer is cut, but terminated.
	char short_text[12];
	Vulkan_Describe_Missing(0xFFFFFFFFu, short_text, sizeof(short_text));
	CHECK(strlen(short_text) < sizeof(short_text), "not terminated");

	char version[32];
	Vulkan_Version_Text(Vk_Version(1, 3, 275), version, sizeof(version));
	CHECK(strcmp(version, "1.3.275") == 0, "version '%s'", version);
	return true;
}

static bool test_Gpu_Adapter_Choose(void)
{
	const GpuAdapter::Candidate cards[3] = {
		{ 0x10DE, 0x2204, "NVIDIA GeForce RTX 3090" },
		{ 0x8086, 0x9BC5, "Intel(R) UHD Graphics 630" },
		{ 0x1002, 0x73BF, "AMD Radeon RX 6800 XT" },
	};
	CHECK(GpuAdapter::Choose(nullptr, cards, 3) == -1, "no choice");
	CHECK(GpuAdapter::Choose("", cards, 3) == -1, "empty choice is automatic");
	CHECK(GpuAdapter::Choose("   ", cards, 3) == -1, "blanks are automatic");
	CHECK(GpuAdapter::Choose("8086:9BC5", cards, 3) == 1, "identifiers");
	CHECK(GpuAdapter::Choose("8086:9bc5", cards, 3) == 1, "identifiers in lower case");
	CHECK(GpuAdapter::Choose("1002:73BF AMD Radeon RX 6800 XT", cards, 3) == 2, "identifiers with the stored name");
	// the identifiers decide: a renamed driver entry still matches, another card with that name does not
	CHECK(GpuAdapter::Choose("10DE:2204 old driver name", cards, 3) == 0, "name after the identifiers is only for the reader");
	CHECK(GpuAdapter::Choose("10DE:9999 NVIDIA GeForce RTX 3090", cards, 3) == -1, "card gone: automatic, not the name");
	CHECK(GpuAdapter::Choose("1", cards, 3) == 1, "number");
	CHECK(GpuAdapter::Choose("3", cards, 3) == -1, "number past the list");
	CHECK(GpuAdapter::Choose("radeon", cards, 3) == 2, "part of the name");
	CHECK(GpuAdapter::Choose("uhd graphics", cards, 3) == 1, "part of the name, any case");
	CHECK(GpuAdapter::Choose("voodoo", cards, 3) == -1, "unknown name");
	CHECK(GpuAdapter::Choose("8086:9BC5", cards, 0) == -1, "empty list");
	CHECK(GpuAdapter::Spec(0x10DE, 0x2204, "NVIDIA GeForce RTX 3090") == "10DE:2204 NVIDIA GeForce RTX 3090", "stored form");
	CHECK(GpuAdapter::Choose(GpuAdapter::Spec(0x8086, 0x9BC5, "Intel(R) UHD Graphics 630").c_str(), cards, 3) == 1, "the stored form finds its card");
	return true;
}

static bool test_Vulkan_Choose_Device_Preferred(void)
{
	VulkanDeviceInfo two[2] = {
		Vk_Usable_Device("igpu", VULKAN_DEVICE_INTEGRATED, 1ull << 31),
		Vk_Usable_Device("dgpu", VULKAN_DEVICE_DISCRETE, 1ull << 30),
	};
	two[0].vendor_id = 0x8086; two[0].device_id = 0x9BC5;
	two[1].vendor_id = 0x10DE; two[1].device_id = 0x2204;
	CHECK(Vulkan_Choose_Device_Preferred(two, 2, "") == 1, "automatic: the discrete card");
	CHECK(Vulkan_Choose_Device_Preferred(two, 2, nullptr) == 1, "no choice: the discrete card");
	CHECK(Vulkan_Choose_Device_Preferred(two, 2, "8086:9BC5") == 0, "the player's card");
	CHECK(Vulkan_Choose_Device_Preferred(two, 2, "dead:beef") == 1, "card gone: automatic");
	two[0].swapchain = false;
	CHECK(Vulkan_Choose_Device_Preferred(two, 2, "8086:9BC5") == 1, "chosen card unusable: automatic");
	return true;
}

static bool test_Vulkan_Choose_Device(void)
{
	CHECK(Vulkan_Choose_Device(nullptr, 0) == -1, "no devices");

	// Discrete before integrated, whatever the order.
	VulkanDeviceInfo two[2] = {
		Vk_Usable_Device("igpu", VULKAN_DEVICE_INTEGRATED, 1ull << 31),
		Vk_Usable_Device("dgpu", VULKAN_DEVICE_DISCRETE, 1ull << 30),
	};
	CHECK(Vulkan_Choose_Device(two, 2) == 1, "integrated preferred");

	// An unusable discrete device does not win.
	two[1].swapchain = false;
	CHECK(Vulkan_Choose_Device(two, 2) == 0, "unusable device chosen");
	two[0].bc_textures = false;
	CHECK(Vulkan_Choose_Device(two, 2) == -1, "nothing usable but chosen");

	// A software renderer only when nothing else is there.
	VulkanDeviceInfo soft[2] = {
		Vk_Usable_Device("llvmpipe", VULKAN_DEVICE_CPU, 1ull << 34),
		Vk_Usable_Device("other", VULKAN_DEVICE_OTHER, 1ull << 20),
	};
	CHECK(Vulkan_Choose_Device(soft, 2) == 1, "CPU device before another device");
	CHECK(Vulkan_Choose_Device(soft, 1) == 0, "CPU device alone not taken");

	// Same type: more memory wins, a tie keeps the lower index.
	VulkanDeviceInfo same[3] = {
		Vk_Usable_Device("a", VULKAN_DEVICE_DISCRETE, 4ull << 30),
		Vk_Usable_Device("b", VULKAN_DEVICE_DISCRETE, 8ull << 30),
		Vk_Usable_Device("c", VULKAN_DEVICE_DISCRETE, 8ull << 30),
	};
	CHECK(Vulkan_Choose_Device(same, 3) == 1, "memory or tie rule broken");

	CHECK(strcmp(Vulkan_Device_Type_Name(VULKAN_DEVICE_CPU), "cpu") == 0, "type name");
	CHECK(strcmp(Vulkan_Device_Type_Name(99), "other") == 0, "unknown type name");
	return true;
}

// ==================================================================================================
// SPIR-V reflection and linking (vulkanspirv.cpp) on hand-written modules
// ==================================================================================================

namespace {

struct SpirvBuilder
{
	std::vector<uint32_t> words;

	SpirvBuilder() { words = { 0x07230203u, 0x00010600u, 0u, 100u, 0u }; }
	void Op(uint32_t op, std::initializer_list<uint32_t> operands)
	{
		words.push_back((static_cast<uint32_t>(operands.size() + 1) << 16) | op);
		words.insert(words.end(), operands.begin(), operands.end());
	}
	void Op_String(uint32_t op, std::initializer_list<uint32_t> operands, const char* text)
	{
		std::vector<uint32_t> literal((strlen(text) + 4) / 4, 0u);
		memcpy(literal.data(), text, strlen(text));
		words.push_back((static_cast<uint32_t>(operands.size() + literal.size() + 1) << 16) | op);
		words.insert(words.end(), operands.begin(), operands.end());
		words.insert(words.end(), literal.begin(), literal.end());
	}
};

// Opcodes and decorations of the SPIR-V specification used below.
enum : uint32_t { OP_EXTENSION = 10, OP_VARIABLE = 59, OP_DECORATE = 71, OP_DECORATE_STRING = 5632,
				  DEC_BUILTIN = 11, DEC_LOCATION = 30, DEC_BINDING = 33, DEC_SET = 34, DEC_SEMANTIC = 5635 };

/// A pixel shader as DXC writes it with -fspv-reflect: b3, t2, s1, two inputs, SV_Target0.
SpirvBuilder Spirv_Pixel_Shader(uint32_t cb_binding, uint32_t cb_set)
{
	SpirvBuilder b;
	b.Op_String(OP_EXTENSION, {}, "SPV_GOOGLE_hlsl_functionality1");
	b.Op_String(OP_EXTENSION, {}, "SPV_GOOGLE_user_type");
	b.Op(OP_DECORATE, { 10, DEC_SET, cb_set });
	b.Op(OP_DECORATE, { 10, DEC_BINDING, cb_binding });
	b.Op(OP_DECORATE, { 11, DEC_SET, 0 });
	b.Op(OP_DECORATE, { 11, DEC_BINDING, 16 + 2 });
	b.Op(OP_DECORATE, { 12, DEC_SET, 0 });
	b.Op(OP_DECORATE, { 12, DEC_BINDING, 32 + 1 });
	b.Op(OP_DECORATE, { 20, DEC_LOCATION, 0 });
	b.Op_String(OP_DECORATE_STRING, { 20, DEC_SEMANTIC }, "texcoord1");
	b.Op(OP_DECORATE, { 21, DEC_LOCATION, 1 });
	b.Op_String(OP_DECORATE_STRING, { 21, DEC_SEMANTIC }, "COLOR");
	b.Op(OP_DECORATE, { 22, DEC_BUILTIN, 15 });
	b.Op_String(OP_DECORATE_STRING, { 22, DEC_SEMANTIC }, "SV_Position");
	b.Op(OP_DECORATE, { 30, DEC_LOCATION, 0 });
	b.Op_String(OP_DECORATE_STRING, { 30, DEC_SEMANTIC }, "SV_Target0");
	b.Op(OP_VARIABLE, { 1, 10, 2 });	// Uniform
	b.Op(OP_VARIABLE, { 2, 11, 0 });	// UniformConstant
	b.Op(OP_VARIABLE, { 3, 12, 0 });
	b.Op(OP_VARIABLE, { 4, 20, 1 });	// Input
	b.Op(OP_VARIABLE, { 4, 21, 1 });
	b.Op(OP_VARIABLE, { 4, 22, 1 });
	b.Op(OP_VARIABLE, { 5, 30, 3 });	// Output
	return b;
}

/// The literal of decoration `dec` on `id`, ~0u if there is none.
uint32_t Spirv_Decoration(const std::vector<uint32_t>& w, uint32_t id, uint32_t dec)
{
	for (size_t i = 5; i < w.size(); i += w[i] >> 16) {
		if ((w[i] >> 16) == 0) break;
		if ((w[i] & 0xFFFFu) == OP_DECORATE && w[i + 1] == id && w[i + 2] == dec && (w[i] >> 16) >= 4) return w[i + 3];
	}
	return ~0u;
}

bool Spirv_Has_Op(const std::vector<uint32_t>& w, uint32_t op)
{
	for (size_t i = 5; i < w.size(); i += w[i] >> 16) {
		if ((w[i] >> 16) == 0) break;
		if ((w[i] & 0xFFFFu) == op) return true;
	}
	return false;
}

}  // namespace

static bool test_Spirv_Prepare(void)
{
	SpirvBuilder ps = Spirv_Pixel_Shader(3, 0);
	SpirvReflection r;
	char error[128];
	CHECK(Spirv_Prepare(ps.words, 1, r, error, sizeof(error)), "prepare failed: %s", error);
	CHECK(r.cb_mask == (1u << 3) && r.srv_mask == (1u << 2) && r.sampler_mask == (1u << 1),
		  "masks %x %x %x", r.cb_mask, r.srv_mask, r.sampler_mask);
	CHECK(r.input_count == 3 && r.output_count == 1, "io %u/%u", r.input_count, r.output_count);
	CHECK(strcmp(r.inputs[0].semantic, "TEXCOORD") == 0 && r.inputs[0].index == 1 && r.inputs[0].location == 0, "input 0");
	CHECK(strcmp(r.inputs[1].semantic, "COLOR") == 0 && r.inputs[1].index == 0 && r.inputs[1].location == 1, "input 1");
	CHECK(r.inputs[2].location == ~0u, "built-in input got a location");
	CHECK(strcmp(r.outputs[0].semantic, "SV_TARGET") == 0 && r.outputs[0].location == 0, "output");
	// Every resource now in set 1; reflection instructions removed.
	CHECK(Spirv_Decoration(ps.words, 10, DEC_SET) == 1 && Spirv_Decoration(ps.words, 11, DEC_SET) == 1 &&
		  Spirv_Decoration(ps.words, 12, DEC_SET) == 1, "set not moved");
	CHECK(Spirv_Decoration(ps.words, 11, DEC_BINDING) == 18, "binding changed");
	CHECK(!Spirv_Has_Op(ps.words, OP_EXTENSION) && !Spirv_Has_Op(ps.words, OP_DECORATE_STRING), "reflection left in");

	SpirvBuilder beyond = Spirv_Pixel_Shader(50, 0);
	CHECK(!Spirv_Prepare(beyond.words, 1, r, error, sizeof(error)), "binding beyond the s range accepted");
	SpirvBuilder space = Spirv_Pixel_Shader(3, 2);
	CHECK(!Spirv_Prepare(space.words, 1, r, error, sizeof(error)), "register space accepted");
	std::vector<uint32_t> junk = { 1, 2, 3, 4, 5, 6 };
	CHECK(!Spirv_Prepare(junk, 0, r, error, sizeof(error)), "no SPIR-V accepted");
	return true;
}

// The acceleration structure of ray queries sits at binding 48: it is reported, keeps its number and only moves to the
// set of the stage; the other register classes stay as before. t16 follows at 49, nothing past it is accepted.
static bool test_Spirv_Acceleration_Structure(void)
{
	SpirvReflection r;
	char error[160];
	SpirvBuilder plain = Spirv_Pixel_Shader(3, 0);
	CHECK(Spirv_Prepare(plain.words, 1, r, error, sizeof(error)) && !r.accel, "a shader without ray queries reports the structure");

	SpirvBuilder ps = Spirv_Pixel_Shader(3, 0);
	ps.Op(OP_DECORATE, { 40, DEC_SET, 0 });
	ps.Op(OP_DECORATE, { 40, DEC_BINDING, SPIRV_BINDING_ACCEL });
	ps.Op(OP_VARIABLE, { 6, 40, 0 });	// UniformConstant
	CHECK(Spirv_Prepare(ps.words, 1, r, error, sizeof(error)), "binding 48 rejected: %s", error);
	CHECK(r.accel, "structure not reported");
	CHECK(r.cb_mask == (1u << 3) && r.srv_mask == (1u << 2) && r.sampler_mask == (1u << 1),
		  "masks %x %x %x", r.cb_mask, r.srv_mask, r.sampler_mask);
	CHECK(Spirv_Decoration(ps.words, 40, DEC_SET) == 1, "set not moved");
	CHECK(Spirv_Decoration(ps.words, 40, DEC_BINDING) == 48, "binding changed");

	SpirvBuilder beyond = Spirv_Pixel_Shader(3, 0);
	beyond.Op(OP_DECORATE, { 40, DEC_SET, 0 });
	beyond.Op(OP_DECORATE, { 40, DEC_BINDING, SPIRV_BINDING_SRV_HIGH + 1 });
	beyond.Op(OP_VARIABLE, { 6, 40, 0 });
	CHECK(!Spirv_Prepare(beyond.words, 1, r, error, sizeof(error)), "binding 50 accepted");
	SpirvBuilder high = Spirv_Pixel_Shader(3, 0);
	high.Op(OP_DECORATE, { 40, DEC_SET, 0 });
	high.Op(OP_DECORATE, { 40, DEC_BINDING, SPIRV_BINDING_SRV_HIGH });
	high.Op(OP_VARIABLE, { 6, 40, 0 });
	CHECK(Spirv_Prepare(high.words, 1, r, error, sizeof(error)), "binding 49 rejected: %s", error);
	CHECK(!r.accel && r.srv_mask == ((1u << 2) | (1u << 16)) && r.sampler_mask == (1u << 1), "t16: masks %x %x", r.srv_mask, r.sampler_mask);
	CHECK(Spirv_Srv_Binding(15) == 31 && Spirv_Srv_Binding(16) == 49, "bindings of t15 and t16");
	SpirvBuilder space = Spirv_Pixel_Shader(3, 0);
	space.Op(OP_DECORATE, { 40, DEC_SET, 1 });
	space.Op(OP_DECORATE, { 40, DEC_BINDING, SPIRV_BINDING_ACCEL });
	space.Op(OP_VARIABLE, { 6, 40, 0 });
	CHECK(!Spirv_Prepare(space.words, 1, r, error, sizeof(error)), "structure in another set accepted");
	return true;
}

static bool test_Spirv_Link_Inputs(void)
{
	SpirvBuilder ps = Spirv_Pixel_Shader(3, 0);
	SpirvReflection self;
	CHECK(Spirv_Prepare(ps.words, 1, self, nullptr, 0), "prepare failed");

	// The vertex shader writes COLOR0 to 0 and TEXCOORD1 to 2: the inputs follow by semantic.
	SpirvReflection vs;
	memset(&vs, 0, sizeof(vs));
	vs.output_count = 3;
	snprintf(vs.outputs[0].semantic, sizeof(vs.outputs[0].semantic), "%s", "COLOR");    vs.outputs[0].index = 0; vs.outputs[0].location = 0;
	snprintf(vs.outputs[1].semantic, sizeof(vs.outputs[1].semantic), "%s", "TEXCOORD"); vs.outputs[1].index = 0; vs.outputs[1].location = 1;
	snprintf(vs.outputs[2].semantic, sizeof(vs.outputs[2].semantic), "%s", "TEXCOORD"); vs.outputs[2].index = 1; vs.outputs[2].location = 2;
	std::vector<uint32_t> linked = ps.words;
	CHECK(Spirv_Link_Inputs(linked, self, vs), "nothing linked");
	CHECK(Spirv_Decoration(linked, 20, DEC_LOCATION) == 2, "TEXCOORD1 not at 2");
	CHECK(Spirv_Decoration(linked, 21, DEC_LOCATION) == 0, "COLOR0 not at 0");
	CHECK(Spirv_Decoration(linked, 30, DEC_LOCATION) == 0, "output moved");

	// Same order as the shader's own: unchanged.
	vs.outputs[0].location = 1; vs.outputs[2].location = 0; vs.outputs[1].location = 5;
	linked = ps.words;
	CHECK(!Spirv_Link_Inputs(linked, self, vs), "identical locations reported as change");
	CHECK(linked == ps.words, "words changed");

	char name[16];
	unsigned index = 0;
	Spirv_Split_Semantic("texcoord12", name, sizeof(name), &index);
	CHECK(strcmp(name, "TEXCOORD") == 0 && index == 12, "split '%s' %u", name, index);
	Spirv_Split_Semantic("POSITION", name, sizeof(name), &index);
	CHECK(strcmp(name, "POSITION") == 0 && index == 0, "split without index");
	return true;
}

// ==================================================================================================

// More triangles and vertices than 16 bit counts hold: the pieces cover the run without gaps, in order, and
// none is larger than one pass takes.
static bool test_Triangle_Pieces_Over_16_Bit()
{
	const unsigned kMax = 65535u / 3u;
	const unsigned runs[][2] = { { 0u, 10u }, { 3u, kMax }, { 0u, kMax + 1u }, { 6u, 100000u }, { 70000u, 250000u } };
	for (const auto& run : runs) {
		unsigned expectedStart = run[0];
		unsigned total = 0;
		unsigned pieces = 0;
		bool ok = true;
		For_Each_Triangle_Piece(run[0], run[1], kMax, [&](unsigned start, unsigned count) {
			if (start != expectedStart || count == 0 || count > kMax) ok = false;
			expectedStart = start + count * 3u;
			total += count;
			++pieces;
		});
		CHECK(ok, "pieces of %u triangles from %u are not contiguous or too large", run[1], run[0]);
		CHECK(total == run[1], "pieces cover %u of %u triangles", total, run[1]);
		CHECK(pieces == (run[1] + kMax - 1u) / kMax, "piece count %u for %u triangles", pieces, run[1]);
		CHECK(expectedStart == run[0] + run[1] * 3u, "run ends at index %u", expectedStart);
	}
	unsigned calls = 0;
	For_Each_Triangle_Piece(0u, 0u, kMax, [&](unsigned, unsigned) { ++calls; });
	CHECK(calls == 0, "empty run made %u calls", calls);
	return true;
}

int main(void)
{
	struct TestCase { const char* name; bool (*fn)(void); };
	const TestCase tests[] = {
		{ "Format_Mapping",               test_Format_Mapping },
		{ "Device_Format_Mapping",        test_Device_Format_Mapping },
		{ "Convert_A4R4G4B4",             test_Convert_A4R4G4B4 },
		{ "Convert_X1R5G5B5",             test_Convert_X1R5G5B5 },
		{ "Convert_L8_A8L8",              test_Convert_L8_A8L8 },
		{ "Convert_Rejects_Unsupported",  test_Convert_Rejects_Unsupported },
		{ "Convert_Image_Uses_Pitch",     test_Convert_Image_Uses_Pitch },
		{ "Cull_And_Fill",                test_Cull_And_Fill },
		{ "Blend_Alpha_Channel",          test_Blend_Alpha_Channel },
		{ "Stencil_Masks_Are_Eight_Bit",  test_Stencil_Masks_Are_Eight_Bit },
		{ "Sampler_Filter_And_LOD",       test_Sampler_Filter_And_LOD },
		{ "Primitive_Topology_And_Counts",test_Primitive_Topology_And_Counts },
		{ "Decl_Types_And_Semantics",     test_Decl_Types_And_Semantics },
		{ "Color_To_Float4",              test_Color_To_Float4 },
		{ "FVF_To_Vertex_Elements",       test_FVF_To_Vertex_Elements },
		{ "Present_Layout",               test_Present_Layout },
		{ "Dds_Block_Level_Size",         test_Dds_Block_Level_Size },
		{ "TerrainTile_Dds_Extent",       test_TerrainTile_Dds_Extent },
		{ "TerrainTile_Tga_Variants",     test_TerrainTile_Tga_Variants },
		{ "TerrainTile_Dds_Rgba8_Equals_Tga", test_TerrainTile_Dds_Rgba8_Equals_Tga },
		{ "TerrainTile_Dds_BC1_BC7_Near_Tga", test_TerrainTile_Dds_BC1_BC7_Near_Tga },
		{ "TerrainTile_Dds_BC4_Height",   test_TerrainTile_Dds_BC4_Height },
		{ "TerrainTile_Dds_Rejected",     test_TerrainTile_Dds_Rejected },
		{ "TerrainTile_Package_MipLevel", test_TerrainTile_Package_MipLevel },
		{ "Vulkan_Requirements",          test_Vulkan_Requirements },
		{ "Vulkan_Describe_Missing",      test_Vulkan_Describe_Missing },
		{ "Vulkan_Ray_Tracing",           test_Vulkan_Ray_Tracing },
		{ "Vulkan_Ray_Query_Macro",       test_Vulkan_Ray_Query_Macro },
		{ "Rt_Classify",                  test_Rt_Classify },
		{ "Rt_Classify_Cutout",           test_Rt_Classify_Cutout },
		{ "Rt_Vertex_Count",              test_Rt_Vertex_Count },
		{ "Rt_Instance_Mask",             test_Rt_Instance_Mask },
		{ "Rt_Budget",                    test_Rt_Budget },
		{ "Rt_Cone",                      test_Rt_Cone },
		{ "Cloud_Noise",                  test_Cloud_Noise },
		{ "Cloud_Field_Constants",        test_Cloud_Field_Constants },
		{ "Ground_Smooth",                test_Ground_Smooth },
		{ "Snow_Field",                   test_Snow_Field },
		{ "Sky_Directions",               test_Sky_Directions },
		{ "Smoke_Record",                 test_Smoke_Record },
		{ "Rt_Choose_Lights",             test_Rt_Choose_Lights },
		{ "Light_Longest_Run",            test_Light_Longest_Run },
		{ "Light_Merge_Spots",            test_Light_Merge_Spots },
		{ "Light_Split_Cloud",            test_Light_Split_Cloud },
		{ "Rt_Frame_Lifetime",            test_Rt_Frame_Lifetime },
		{ "Rt_Transform",                 test_Rt_Transform },
		{ "Rt_Key",                       test_Rt_Key },
		{ "Rt_Blas_Cache",                test_Rt_Blas_Cache },
		{ "Rt_Take_Instance",             test_Rt_Take_Instance },
		{ "Rt_Tile_Indices",              test_Rt_Tile_Indices },
		{ "Rt_Tile_Table",                test_Rt_Tile_Table },
		{ "Vulkan_Choose_Device",         test_Vulkan_Choose_Device },
		{ "Gpu_Adapter_Choose",           test_Gpu_Adapter_Choose },
		{ "Vulkan_Choose_Device_Preferred", test_Vulkan_Choose_Device_Preferred },
		{ "Spirv_Prepare",                test_Spirv_Prepare },
		{ "Spirv_Acceleration_Structure", test_Spirv_Acceleration_Structure },
		{ "Spirv_Link_Inputs",            test_Spirv_Link_Inputs },
		{ "Triangle_Pieces_Over_16_Bit",  test_Triangle_Pieces_Over_16_Bit },
	};

	int failCount = 0;
	const int count = static_cast<int>(sizeof(tests) / sizeof(tests[0]));
	for (int i = 0; i < count; ++i) {
		printf("[RUN ] %s\n", tests[i].name);
		fflush(stdout);
		const bool ok = tests[i].fn();
		printf("[%s] %s\n", ok ? "PASS" : "FAIL", tests[i].name);
		fflush(stdout);
		if (!ok) ++failCount;
	}

	if (failCount == 0) {
		printf("All %d tests passed (%d Einzelpruefungen).\n", count, g_checks);
		return 0;
	}
	printf("%d of %d tests FAILED.\n", failCount, count);
	return 1;
}
