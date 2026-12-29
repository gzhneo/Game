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

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// W3DSmudge.cpp ////////////////////////////////////////////////////////////////////////////////
// Smudge System implementation
// Author: Mark Wilczynski, June 2003
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "Lib/BaseType.h"
#include "always.h"
#include "W3DDevice/GameClient/W3DSmudge.h"
#include "Common/GameMemory.h"
#include "GameClient/View.h"
#include "GameClient/Display.h"
#include "WW3D2/Material/texture.h"
#include "WW3D2/Buffers/indexbuffer.h"
#include "WW3D2/Common/renderdevice.h"
#include "WW3D2/System/ww3d.h"
#include "WW3D2/Scene/rinfo.h"
#include "WW3D2/Scene/camera.h"
#include "WW3D2/Buffers/sortingrenderer.h"


// The heat haze distorts what is already drawn, so it samples a copy of the bound target: a target can never be
// sampled while it is written. The scene stays in the scene target, where all effects of the renderer work.
static WW3DTextureHandle s_smudgeCopy = nullptr;
static unsigned s_smudgeCopyWidth = 0, s_smudgeCopyHeight = 0, s_smudgeCopyFormat = 0;

static void Release_Smudge_Copy(void)
{
	if (s_smudgeCopy)
		RenderDevice::Release_Resource(s_smudgeCopy);
	s_smudgeCopy = nullptr;
	s_smudgeCopyWidth = s_smudgeCopyHeight = s_smudgeCopyFormat = 0;
}

/// Sampling source: a copy of the current render target (nullptr if the copy fails).
static WW3DTextureHandle Smudge_Source(void)
{
	WW3DSurfaceHandle target = nullptr;
	if (RenderDevice::Get_Render_Target(&target) != S_OK || !target)
		return nullptr;
	WW3DSurfaceDesc desc;
	::memset(&desc, 0, sizeof(desc));
	const HRESULT hr = RenderDevice::Get_Surface_Desc(target, &desc);
	RenderDevice::Release_Resource(target);
	if (hr != S_OK || desc.Width == 0 || desc.Height == 0)
		return nullptr;
	if (!s_smudgeCopy || desc.Width != s_smudgeCopyWidth || desc.Height != s_smudgeCopyHeight || desc.Format != s_smudgeCopyFormat)
	{
		Release_Smudge_Copy();
		if (RenderDevice::Create_Device_Render_Target_Texture(desc.Width, desc.Height, static_cast<WW3DDeviceFormat>(desc.Format), &s_smudgeCopy) != S_OK)
		{	s_smudgeCopy = nullptr;
			return nullptr;
		}
		s_smudgeCopyWidth = desc.Width;
		s_smudgeCopyHeight = desc.Height;
		s_smudgeCopyFormat = desc.Format;
	}
	return RenderDevice::Copy_Render_Target_To_Texture(s_smudgeCopy) ? s_smudgeCopy : nullptr;
}

W3DSmudgeManager::W3DSmudgeManager(void)
{
}

W3DSmudgeManager::~W3DSmudgeManager()
{
	ReleaseResources();
}

void W3DSmudgeManager::init(void)
{
	SmudgeManager::init();
	ReAcquireResources();
}

void W3DSmudgeManager::reset (void)
{
	SmudgeManager::reset();	//base
}

void W3DSmudgeManager::ReleaseResources(void)
{
	Release_Smudge_Copy();
	REF_PTR_RELEASE(m_indexBuffer);
}

//Make sure (SMUDGE_DRAW_SIZE * 12) < 65535 because that's the max index buffer size.
constexpr auto SMUDGE_DRAW_SIZE = 500;	//draw at most 50 smudges per call. Tweak value to improve CPU/GPU parallelism.

void W3DSmudgeManager::ReAcquireResources(void)
{
	ReleaseResources();

	SurfaceClass *surface=RenderDevice::_Get_Back_Buffer();
	SurfaceClass::SurfaceDescription surface_desc;

	surface->Get_Description(surface_desc);
	REF_PTR_RELEASE(surface);

	m_backBufferWidth = surface_desc.Width;
	m_backBufferHeight = surface_desc.Height;

	m_indexBuffer=NEW_REF(DeviceIndexBufferClass,(SMUDGE_DRAW_SIZE*4*3));	//allocate 4 triangles per smudge, each with 3 indices.

	// Fill up the IB with static vertex indices that will be used for all smudges.
	{
		DeviceIndexBufferClass::WriteLockClass lockIdxBuffer(m_indexBuffer);
		UnsignedShort *ib=lockIdxBuffer.Get_Index_Array();
		//quad of 4 triangles:
		//	0-----3
		//  |\   /|
		//  |  4  |
		//	|/   \|
		//  1-----2
		Int vbCount=0;
		for (Int i=0; i<SMUDGE_DRAW_SIZE; i++)
		{
			//Top
			ib[0]=static_cast<UnsignedShort>(vbCount);
			ib[1]=static_cast<UnsignedShort>(vbCount+4);
			ib[2]=static_cast<UnsignedShort>(vbCount+3);
			//Right
			ib[3]=static_cast<UnsignedShort>(vbCount+3);
			ib[4]=static_cast<UnsignedShort>(vbCount+4);
			ib[5]=static_cast<UnsignedShort>(vbCount+2);
			//Bottom
			ib[6]=static_cast<UnsignedShort>(vbCount+2);
			ib[7]=static_cast<UnsignedShort>(vbCount+4);
			ib[8]=static_cast<UnsignedShort>(vbCount+1);
			//Left
			ib[9]=static_cast<UnsignedShort>(vbCount+1);
			ib[10]=static_cast<UnsignedShort>(vbCount+4);
			ib[11]=static_cast<UnsignedShort>(vbCount+0);

			vbCount += 5;
			ib+=12;
		}
	}
}

void W3DSmudgeManager::render(RenderInfoClass &rinfo)
{
	CameraClass &camera=rinfo.Camera;
	Vector3 vsVert;
	Vector4 ssVert;
	Real uvSpanX,uvSpanY;
	Vector3 vertex_offsets[4] = {
		Vector3(-0.5f, 0.5f, 0.0f),
		Vector3(-0.5f, -0.5f, 0.0f),
		Vector3(0.5f, -0.5f, 0.0f),
		Vector3(0.5f, 0.5f, 0.0f)
	};

#define THE_COLOR (0x00ffeedd)

	UnsignedInt vertexDiffuse[5]={THE_COLOR,THE_COLOR,THE_COLOR,THE_COLOR,THE_COLOR};

	Matrix4x4 proj;
	Matrix3D view;

	camera.Get_View_Matrix(&view);
	camera.Get_Projection_Matrix(&proj);

	// The camera's viewport in fractions of the target. It includes the rows drawn below the logical view.
	Vector2 uvMin,uvMax;
	camera.Get_Viewport(uvMin,uvMax);

	Real texScaleX = (uvMax.X-uvMin.X)*0.5f;
	Real texScaleY = (uvMax.Y-uvMin.Y)*0.5f;

	//Do a first pass over the smudges to determine how many are visible
	//and to fill in their world-space positions and screen uv coordinates.
	//TODO: Optimize out this extra pass!
	//TODO: Find size of screen rectangle that actually needs copying.

	SmudgeSet *set=m_usedSmudgeSetList.Head();	//first set that didn't fit into render batch.
	Int count = 0;

	if (set)
	{	//there are possibly some smudges to render, so make sure background particles have finished drawing.
		SortingRendererClass::Flush();	//draw sorted translucent polys like particles.
	}

	while (set)
	{
		Smudge *smudge=set->getUsedSmudgeList().Head();

		while (smudge)
		{
			//Get view-space center
			Matrix3D::Transform_Vector(view,smudge->m_pos,&vsVert);

			//Get 5 view-space vertices
			Smudge::smudgeVertex *verts=smudge->m_verts;

			//Do center vertex outside 'for' loop since it's different.
			verts[4].pos = vsVert;

			for (Int i=0; i<4; i++)
			{
				verts[i].pos = vsVert + vertex_offsets[i] * smudge->m_size;
				//Ge uv coordinates for each vertex
				ssVert = proj * verts[i].pos;
				Real oow = 1.0f/ssVert.W;
				ssVert *= oow;	//returned in camera space which is -1,-1 (bottom-left) to 1,1 (top-right)
				//convert camera space to uv space: 0,0 (top-left), 1,1 (bottom-right)
				verts[i].uv.Set(uvMin.X+(ssVert.X+1.0f)*texScaleX,uvMin.Y+(1.0f-ssVert.Y)*texScaleY);

				Vector2 &thisUV=verts[i].uv;

				//Clamp coordinates so we're not referencing texels outside the view.
				if (thisUV.X > uvMax.X)
					smudge->m_offset.X = 0;
				else
				if (thisUV.X < uvMin.X)
					smudge->m_offset.X = 0;

				if (thisUV.Y > uvMax.Y)
					smudge->m_offset.Y = 0;
				else
				if (thisUV.Y < uvMin.Y)
					smudge->m_offset.Y = 0;

			}

			//Finish center vertex
			//Ge uv coordinates by interpolating corner uv coordinates and applying desired offset.
			uvSpanX=verts[3].uv.X - verts[0].uv.X;
			uvSpanY=verts[1].uv.Y - verts[0].uv.Y;
			verts[4].uv.X=verts[0].uv.X+uvSpanX*(0.5f+smudge->m_offset.X);
			verts[4].uv.Y=verts[0].uv.Y+uvSpanY*(0.5f+smudge->m_offset.Y);

			count++;	//increment visible smudge count.
			smudge=smudge->Succ();
		}

		set=set->Succ();	//advance to next node.
	}

	if (!count)
		return;	//nothing to render.

	WW3DTextureHandle source = Smudge_Source();
	if (!source)
		return;

	// At another internal resolution the scene fills a different share of the target than the viewport says.
	Real uvScaleX,uvScaleY;
	{
		int width,height,bits;
		bool windowed;
		WW3D::Get_Render_Target_Resolution(width,height,bits,windowed);
		float scaleX,scaleY;
		RenderDevice::Get_Render_Scale(&scaleX,&scaleY);
		uvScaleX = scaleX*static_cast<Real>(width)/static_cast<Real>(s_smudgeCopyWidth);
		uvScaleY = scaleY*static_cast<Real>(height)/static_cast<Real>(s_smudgeCopyHeight);
	}

	Matrix4x4 oldView;
	RenderDevice::Get_Transform(WW3D_TS_VIEW,oldView);
	Matrix4x4 identity(true);
	RenderDevice::Set_Transform(WW3D_TS_WORLD,identity);	
	RenderDevice::Set_Transform(WW3D_TS_VIEW,identity);	

	RenderDevice::Set_Index_Buffer(m_indexBuffer,0);
	//RenderDevice::Set_Shader(ShaderClass::_PresetOpaqueSpriteShader);

	RenderDevice::Set_Shader(ShaderClass::_PresetAlphaShader);
	RenderDevice::Set_Texture(0,nullptr);
	//Need these states in case texture is non-power-of-2
	RenderDevice::Set_Sampler_State( 0, WW3D_SAMP_ADDRESSU, WW3D_TADDRESS_CLAMP);
	RenderDevice::Set_Sampler_State( 0, WW3D_SAMP_ADDRESSV, WW3D_TADDRESS_CLAMP);
	RenderDevice::Set_Sampler_State( 0, WW3D_SAMP_ADDRESSW, WW3D_TADDRESS_CLAMP);
	RenderDevice::Set_Sampler_State( 0, WW3D_SAMP_MAGFILTER, WW3D_TEXF_LINEAR);
	RenderDevice::Set_Sampler_State( 0, WW3D_SAMP_MINFILTER, WW3D_TEXF_LINEAR);
	RenderDevice::Set_Sampler_State( 0, WW3D_SAMP_MIPFILTER, WW3D_TEXF_NONE);
	VertexMaterialClass *vmat=VertexMaterialClass::Get_Preset(VertexMaterialClass::PRELIT_DIFFUSE);
	RenderDevice::Set_Material(vmat);
	REF_PTR_RELEASE(vmat);
	RenderDevice::Apply_Render_State_Changes();
	RenderDevice::Set_Device_Texture(0, source);	// past the texture bookkeeping, which was just emptied above

	//Disable reading texture alpha since it's undefined.
	//RenderDevice::Set_Texture_Stage_State(0,WW3D_TSS_COLOROP,WW3D_TOP_SELECTARG1);			
	RenderDevice::Set_Texture_Stage(0, TextureStageDesc().Alpha_Op(WW3D_TOP_SELECTARG2));

	Int smudgesRemaining=count;
	set=m_usedSmudgeSetList.Head();	//first smudge set that needs rendering.
	Smudge	*remainingSmudgeStart=set->getUsedSmudgeList().Head();	//first smudge that needs rendering.

	while (smudgesRemaining)	//keep drawing smudges until we run out.
	{
		//Now that we know how many smudges need rendering, allocate vertex buffer space and copy verts.
		count=smudgesRemaining;

		if (count > SMUDGE_DRAW_SIZE)
			count = SMUDGE_DRAW_SIZE;

		Int smudgesInRenderBatch=0;

		DynamicVBAccessClass vb_access(BUFFER_TYPE_DYNAMIC_DEVICE,dynamic_fvf_type,static_cast<unsigned>(count*5));	//allocate 5 verts per smudge.
		{
			DynamicVBAccessClass::WriteLockClass lock(&vb_access);
			VertexFormatXYZNDUV2* verts=lock.Get_Formatted_Vertex_Array();
			Bool batchFull = false;

			while (set)
			{
				Smudge *smudge=remainingSmudgeStart;

				while (smudge)
				{
					Smudge::smudgeVertex *smVerts = smudge->m_verts;

					//Check if we exceeded maximum number of smudges allowed per draw call.
					if (smudgesInRenderBatch >= count)
					{	remainingSmudgeStart = smudge;
						batchFull = true;
						break;
					}

					//Set center vertex opacity.
					vertexDiffuse[4] = (static_cast<Int>(smudge->m_opacity * 255.0f) << 24) | THE_COLOR;

					for (Int i=0; i<5; i++)
					{
						verts->x=smVerts->pos.X;
						verts->y=smVerts->pos.Y;
						verts->z=smVerts->pos.Z;
						verts->nx=0;	//keep AGP write-combining active
						verts->ny=0;
						verts->nz=0;
						verts->diffuse=vertexDiffuse[i];	//set to transparent
						verts->u1=smVerts->uv.X*uvScaleX;
						verts->v1=smVerts->uv.Y*uvScaleY;
						verts->u2=0;	//keep AGP write-combining active
						verts->v2=0;
						verts++;
						smVerts++;
					}

					smudgesInRenderBatch++;
					smudge=smudge->Succ();
				}
				if (batchFull)
					break;	// the next batch starts at remainingSmudgeStart in this set

				set=set->Succ();	//advance to next node.

				if (set)	//start next batch at beginning of set.
					remainingSmudgeStart = set->getUsedSmudgeList().Head();
			}
			RenderDevice::Set_Vertex_Buffer(vb_access);
		}

		RenderDevice::Draw_Triangles(	0,static_cast<unsigned>(smudgesInRenderBatch*4), 0, static_cast<unsigned>(smudgesInRenderBatch*5));	

//Debug Code which draws outline around smudge
/*		RenderDevice::Set_Render_State(WW3D_RS_FILLMODE,WW3D_FILL_WIREFRAME);
		RenderDevice::Set_Render_State(WW3D_RS_ALPHABLENDENABLE,FALSE);
		RenderDevice::Set_Texture_Stage(0, TextureStageDesc().Color_Op(WW3D_TOP_SELECTARG2));
		RenderDevice::Draw_Triangles(	0,smudgesInRenderBatch*4, 0, smudgesInRenderBatch*5);	
		RenderDevice::Set_Render_State(WW3D_RS_FILLMODE,WW3D_FILL_SOLID);
		RenderDevice::Set_Render_State(WW3D_RS_ALPHABLENDENABLE,TRUE);
		RenderDevice::Set_Texture_Stage(0, TextureStageDesc().Color_Op(WW3D_TOP_SELECTARG1));
*/
		smudgesRemaining -= smudgesInRenderBatch;
	}

	RenderDevice::Set_Texture_Stage(0, TextureStageDesc().Color_Op(WW3D_TOP_MODULATE).Alpha_Op(WW3D_TOP_MODULATE));
	RenderDevice::Set_Device_Texture(0, nullptr);
	RenderDevice::Set_Transform(WW3D_TS_VIEW,oldView);
}
