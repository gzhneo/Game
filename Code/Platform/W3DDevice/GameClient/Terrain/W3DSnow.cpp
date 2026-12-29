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

// FILE: W3DSnow.h /////////////////////////////////////////////////////////

#include "W3DDevice/GameClient/W3DSnow.h"
#include "W3DDevice/GameClient/HeightMap.h"
#include "W3DDevice/GameClient/W3DShroud.h"
#include "GameClient/View.h"
#include "WW3D2/Common/renderdevice.h"
#include "WW3D2/Scene/rinfo.h"
#include "WW3D2/Scene/camera.h"
#include "WW3D2/System/assetmgr.h"


// Flakes and drops are camera-facing quads. With SnowPointSprites their size follows a distance-scaled point sprite
// (SnowPointSize, SnowMin/MaxPointSize), otherwise they have the world size SnowQuadSize.
constexpr auto SNOW_BATCH_SIZE = 2048;	//we render at most this many particles per drawprimitive call.  This number * 6 must be less than 65536 to fit into index buffer.

W3DSnowManager::W3DSnowManager(void)
{
	m_indexBuffer=nullptr;
	m_snowTexture=nullptr;
	m_lastSyncTime=0;
	m_lastSyncValid=FALSE;
}

W3DSnowManager::~W3DSnowManager()
{
	ReleaseResources();
}

void W3DSnowManager::init( void )
{
	SnowManager::init();
	ReAcquireResources();
}

/** Releases all W3D/D3D assets before a reset.. */
void W3DSnowManager::ReleaseResources(void)
{
	REF_PTR_RELEASE(m_snowTexture);
	REF_PTR_RELEASE(m_indexBuffer);
}

/** (Re)allocates all W3D/D3D assets after a reset.. */
Bool W3DSnowManager::ReAcquireResources(void)
{
	ReleaseResources();

	if (!TheWeatherSetting->m_snowEnabled)
		return TRUE;	//no need for resources if snow is disabled.

	{
		m_indexBuffer=NEW_REF(DeviceIndexBufferClass,(SNOW_BATCH_SIZE *6));	//allocate 2 triangles per flake, each with 3 indices.

		// Fill up the IB with static vertex indices that will be used for all smudges.
		{
			DeviceIndexBufferClass::WriteLockClass lockIdxBuffer(m_indexBuffer);
			UnsignedShort *ib=lockIdxBuffer.Get_Index_Array();
			//quad of 4 triangles:
			//	0-----3
			//  |\   /|
			//  |  X  |
			//	|/   \|
			//  1-----2
			Int vbCount=0;
			for (Int i=0; i<SNOW_BATCH_SIZE; i++)
			{
				//Top
				ib[0]=static_cast<UnsignedShort>(vbCount+3);
				ib[1]=static_cast<UnsignedShort>(vbCount);
				ib[2]=static_cast<UnsignedShort>(vbCount+2);
				//Bottom
				ib[3]=static_cast<UnsignedShort>(vbCount+2);
				ib[4]=static_cast<UnsignedShort>(vbCount);
				ib[5]=static_cast<UnsignedShort>(vbCount+1);
		
				vbCount += 4;
				ib+=6;
			}
		}
	}

	m_snowTexture = WW3DAssetManager::Get_Instance()->Get_Texture(TheWeatherSetting->m_snowTexture.str());

	return TRUE;
}

void W3DSnowManager::updateIniSettings(void)
{
	//Call base class
	SnowManager::updateIniSettings();

	if (m_snowTexture && stricmp(m_snowTexture->Get_Texture_Name(),TheWeatherSetting->m_snowTexture.str()) != 0)
	{	
		REF_PTR_RELEASE(m_snowTexture);
		m_snowTexture = WW3DAssetManager::Get_Instance()->Get_Texture(TheWeatherSetting->m_snowTexture.str());
	}
}

void W3DSnowManager::reset( void )
{
	SnowManager::reset();
	m_lastSyncValid=FALSE;
}

void W3DSnowManager::update(void)
{

	// The W3D animation time since the last update: between two ticks several drawn frames sync it, so the time of the
	// last frame alone (WW3D::Get_Frame_Time) would let the snow fall too slowly at high frame rates.
	const UnsignedInt syncTime = WW3D::Get_Sync_Time();
	const UnsignedInt frameTime = m_lastSyncValid ? syncTime - m_lastSyncTime : WW3D::Get_Frame_Time();
	m_lastSyncTime = syncTime;
	m_lastSyncValid = TRUE;
	m_time += frameTime / 1000.0f;

	//find current time offset, adjusting for overflow
	m_time=fmod(m_time,m_fullTimePeriod);
}

constexpr auto MAXIMUM_CAMERA_DISTANCE = 100000;	//maximum distance of camera position from world origin.
#define ISPOW2(x)  ((x) != 0 && ((x) & ((x)-1)) == 0)	//is a number a power of 2?
#define MODPOW2(x,y) ((x) & (y-1))		//mod '%' operator for powers of 2.


// The snow of the render device (effect "snowfall"); the look of the flakes is its own, amount, speed and sideways
// movement come from the map.
Bool W3DSnowManager::renderOnGpu(RenderInfoClass &rinfo)
{
	if (!(RenderDevice::Get_Effect_Settings().snowfall > 0.0f))
		return FALSE;
	// Rain comes through the same weather settings and differs only in its texture; its drops stay quads.
	AsciiString texture = TheWeatherSetting->m_snowTexture;
	texture.toLower();
	if (strstr(texture.str(), "rain") != nullptr)
		return FALSE;

	RenderSnowParams params;
	memset(&params, 0, sizeof(params));
	params.milliseconds = WW3D::Get_Sync_Time();
	params.density = TheWeatherSetting->m_snowBoxDensity;
	params.velocity = TheWeatherSetting->m_snowVelocity;
	params.swirl = TheWeatherSetting->m_snowAmplitude;
	W3DShroud *shroud = TheTerrainRenderObject ? TheTerrainRenderObject->getShroud() : nullptr;
	if (shroud && shroud->getShroudTexture() && TheTerrainRenderObject->getMap())
	{
		// One texel per cell, moved by the unused border texel (as W3DShaderManager::setShroudTex).
		params.shroud = shroud->getShroudTexture()->Peek_D3D_Texture();
		params.shroud_scale[0] = 1.0f / shroud->getCellWidth();
		params.shroud_scale[1] = 1.0f / shroud->getCellHeight();
		params.shroud_offset[0] = 1.0f - static_cast<Real>(shroud->getDrawOriginX()) * params.shroud_scale[0];
		params.shroud_offset[1] = 1.0f - static_cast<Real>(shroud->getDrawOriginY()) * params.shroud_scale[1];
	}
	// The particles before may have left another view.
	Matrix3D view;
	rinfo.Camera.Get_View_Matrix(&view);
	RenderDevice::Set_Transform(WW3D_TS_VIEW, view);
	return RenderDevice::Draw_Snow(params);
}

void W3DSnowManager::render(RenderInfoClass &rinfo)
{
	if (!TheWeatherSetting->m_snowEnabled || !m_isVisible)
		return;

	if (renderOnGpu(rinfo))
		return;

	//make sure the noise table is powers of 2 in dimensions.
	WWASSERT(ISPOW2(SNOW_NOISE_X) && ISPOW2(SNOW_NOISE_Y));

	//CameraClass &camera=rinfo.Camera;

	const Coord3D &cPos=TheTacticalView->get3DCameraPosition();
	Vector3 camPos(cPos.x,cPos.y,cPos.z);

	//Number of emitters from cube center to edge of visible extent.
	Int mumEmittersInHalf=static_cast<Int>(floor(m_boxDimensions / m_emitterSpacing * 0.5f));

	//Find origin of visible cube surrounding camera.
	Int cubeCenterX=static_cast<Int>(floor(camPos.X/m_emitterSpacing));
	Int cubeCenterY=static_cast<Int>(floor(camPos.Y/m_emitterSpacing));

	//Find extents of visible cube surrounding camera.
	Int cubeOriginX=cubeCenterX - mumEmittersInHalf;	//top/left extents.
	Int cubeOriginY=cubeCenterY - mumEmittersInHalf;
	Int cubeDimX=cubeCenterX + mumEmittersInHalf;		//bottom/right extents.
	Int cubeDimY=cubeCenterY + mumEmittersInHalf;

 	const FrustumClass & frustum = rinfo.Camera.Get_Frustum();
	AABoxClass bbox;

	//Get a bounding box around our visible universe.  Bounded by terrain and the sky
	//so much tighter fitting volume than what's actually visible.  This will cull
	//particles falling under the ground.

 	TheTerrainRenderObject->getMaximumVisibleBox(frustum, &bbox, TRUE);

	//Particles move outside the visible box as a result of local sine movement
	//so adjust bounding box to include them.
	bbox.Extent.X += m_amplitude+m_quadSize;
	bbox.Extent.Y += m_amplitude+m_quadSize;

	//Clip our visible snow rendering box
	if ((cubeOriginX * m_emitterSpacing ) < (bbox.Center.X - bbox.Extent.X))
		cubeOriginX = static_cast<Int>(floor ((bbox.Center.X - bbox.Extent.X)/m_emitterSpacing));

	if ((cubeOriginY * m_emitterSpacing ) < (bbox.Center.Y - bbox.Extent.Y))
		cubeOriginY = static_cast<Int>(floor ((bbox.Center.Y - bbox.Extent.Y)/m_emitterSpacing));

	if ((cubeDimX * m_emitterSpacing ) > (bbox.Center.X + bbox.Extent.X))
		cubeDimX = static_cast<Int>(floor ((bbox.Center.X + bbox.Extent.X)/m_emitterSpacing));

	if ((cubeDimY * m_emitterSpacing ) > (bbox.Center.Y + bbox.Extent.Y))
		cubeDimY = static_cast<Int>(floor ((bbox.Center.Y + bbox.Extent.Y)/m_emitterSpacing));

	if ((cubeDimY - cubeOriginY) < 0 || (cubeDimX-cubeOriginX) < 0)
		return;	//entire snow box is culled by either x or y screen boundary.

	//Find total number of particles that need rendering.
	Int totalPart=(cubeDimY-cubeOriginY)*(cubeDimX-cubeOriginX);

	if (totalPart <= 0)
		return;	//nothing to render.

	//Height at the top of the cube with camera at center.
	m_snowCeiling = camPos.Z + m_boxDimensions/2.0f;

	//Offset to allow cube extents to move with camera.
	Real cameraOffset = fmod (camPos.Z,m_boxDimensions);
	// m_time advances per tick, the frames between two ticks add the animation time since then.
	Real time = m_time;
	if (m_lastSyncValid)
		time += MAX(static_cast<Int>(WW3D::Get_Sync_Time() - m_lastSyncTime), 0) / 1000.0f;
	m_heightTraveled=time*m_velocity+cameraOffset;	//height that snow flake traveled this frame.

	Matrix4x4 identity(true);
	RenderDevice::Set_Transform(WW3D_TS_WORLD,identity);	

	RenderDevice::Set_Shader(ShaderClass::_PresetAlphaShader);

	VertexMaterialClass *vmat=VertexMaterialClass::Get_Preset(VertexMaterialClass::PRELIT_DIFFUSE);
	RenderDevice::Set_Material(vmat);
	REF_PTR_RELEASE(vmat);

	//make sure we have all the resources we need
	if (!m_indexBuffer)
		ReAcquireResources();

	RenderDevice::Set_Texture(0,m_snowTexture);

	renderAsQuads(rinfo,cubeOriginX,cubeOriginY,cubeDimX,cubeDimY);
}


/**Renders snow as camera-facing quads.*/
void W3DSnowManager::renderAsQuads(RenderInfoClass &rinfo, Int cubeOriginX, Int cubeOriginY, Int cubeDimX, Int cubeDimY)
{

	Matrix4x4 proj;
	Matrix3D view;
	Vector3 snowCenter;
	Vector3 snowCenterVS;

	CameraClass &camera=rinfo.Camera;

	camera.Get_View_Matrix(&view);
	camera.Get_Projection_Matrix(&proj);

	Vector3 vertex_offsets[4] = {
		Vector3(-0.5f, 0.5f, 0.0f),
		Vector3(-0.5f, -0.5f, 0.0f),
		Vector3(0.5f, -0.5f, 0.0f),
		Vector3(0.5f, 0.5f, 0.0f)
	};

	Vector2 quad_uvs[4] = {
		Vector2(0.0f, 0.0f),
		Vector2(0.0f, 1.0f),
		Vector2(1.0f, 1.0f),
		Vector2(1.0f, 0.0f)
	};


	// Pixels: viewport height * SnowPointSize / distance, enlarged because the textures of flakes and drops fill
	// only part of the quad and vanish in their mip levels at the plain point size.
	constexpr Real POINT_SIZE_SCALE = 2.5f;
	const Bool pointSizes = TheWeatherSetting->m_usePointSprites;
	const Real viewHeight = static_cast<Real>(MAX(TheTacticalView->getHeight(), 1));
	const Real minPixels = MAX(m_minPointSize, viewHeight / 300.0f);
	const Real maxPixels = MAX(m_maxPointSize, minPixels);
	// world size of one pixel per unit of view depth
	const Real pixelSize = 2.0f / (viewHeight * proj[1][1]);

	Matrix4x4 identity(true);
	RenderDevice::Set_Transform(WW3D_TS_VIEW,identity);	

	RenderDevice::Set_Index_Buffer(m_indexBuffer,0);

	Int y=cubeOriginY;	//loop counter.
	Int cubeOriginXRemainder = cubeOriginX;	//loop counter - adjusted when not all particles fit into render buffer.

	//Find total number of particles that need rendering.
	Int totalPart=(cubeDimY-cubeOriginY)*(cubeDimX-cubeOriginX);

	m_totalRendered += totalPart;

	while (totalPart)
	{
		Int batchSize=totalPart;

		if (batchSize > SNOW_BATCH_SIZE)
			batchSize = SNOW_BATCH_SIZE;

		Int numberInBatch=0;

		DynamicVBAccessClass vb_access(BUFFER_TYPE_DYNAMIC_DEVICE,dynamic_fvf_type,static_cast<unsigned>(batchSize*4));	//allocate 4 verts per flake
		{
			DynamicVBAccessClass::WriteLockClass lock(&vb_access);
			VertexFormatXYZNDUV2* verts=lock.Get_Formatted_Vertex_Array();
			Bool batchFull = false;

			for (;y<cubeDimY; y++)
			{
				for (Int x=cubeOriginXRemainder; x<cubeDimX; x++)
				{
					if (numberInBatch >= batchSize)
					{	cubeOriginXRemainder = x;
						batchFull = true;
						break;
					}

					//Get initial height from noise table.  We add a large value to make sure it's positive.  Then
					//modulate by table dimensions to find a value.
					Int noiseOffset=MODPOW2(x+MAXIMUM_CAMERA_DISTANCE,SNOW_NOISE_X)+MODPOW2(y+MAXIMUM_CAMERA_DISTANCE,SNOW_NOISE_Y)*SNOW_NOISE_X;
					if (noiseOffset > (SNOW_NOISE_X * SNOW_NOISE_Y))
						noiseOffset = 0;	//this should never happen but check to prevent buffer over/under flow.

					//find current height
					Real h0=m_snowCeiling-fmod(m_heightTraveled+m_startingHeights[noiseOffset],m_boxDimensions);

					//find world-space position of snow flake
					snowCenter.Set(x*m_emitterSpacing,y*m_emitterSpacing,h0);

					//Get view-space position
					Matrix3D::Transform_Vector(view,snowCenter,&snowCenterVS);

					//Adjust position so snow flakes don't fall straight down.
					snowCenterVS.X += m_amplitude * WWMath::Fast_Sin( h0 * m_frequencyScaleX + static_cast<Real>(x));
					snowCenterVS.Y += m_amplitude * WWMath::Fast_Sin( h0 * m_frequencyScaleY + static_cast<Real>(y));

					Real size = m_quadSize;
					if (pointSizes)
					{
						const Real distance = MAX(snowCenterVS.Length(), 1.0f);
						const Real pixels = MIN(MAX(viewHeight * m_pointSize * POINT_SIZE_SCALE / distance, minPixels), maxPixels);
						size = pixels * pixelSize * MAX(-snowCenterVS.Z, 0.0f);
					}

					for (Int i=0; i<4; i++)
					{
						*reinterpret_cast<Vector3 *>(verts)=snowCenterVS + vertex_offsets[i] * size;
						verts->nx=0;	//keep AGP write-combining active
						verts->ny=0;
						verts->nz=0;
						verts->diffuse=0xffffffff;	//set to opaque
						verts->u1=quad_uvs[i].X;
						verts->v1=quad_uvs[i].Y;
						verts->u2=0;	//keep AGP write-combining active
						verts->v2=0;
						verts++;
					}

					numberInBatch++;
				}
				if (batchFull)
					break;	// continue at this row with the next batch
				//getting here means we did not overflow the render buffer, so reset x origin to normal.
				cubeOriginXRemainder = cubeOriginX;	//reset to normal amount
			}
		}

		//Render any particles that may be queued up.
		if (numberInBatch)
		{
			RenderDevice::Set_Vertex_Buffer(vb_access);
			RenderDevice::Draw_Triangles(	0,static_cast<unsigned>(numberInBatch*2), 0, static_cast<unsigned>(numberInBatch*4));	
			totalPart -= numberInBatch;
		}
	}
}