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

// W3DParticleSys.cpp
// W3D Particle System implementation
// Author: Michael S. Booth, November 2001

#include "Common/GlobalData.h"
#include "GameClient/Color.h"
#include "W3DDevice/GameClient/W3DParticleSys.h"
#include "W3DDevice/GameClient/W3DAssetManager.h"
#include "W3DDevice/GameClient/W3DDisplay.h"
#include "W3DDevice/GameClient/HeightMap.h"
#include "W3DDevice/GameClient/W3DSmudge.h"
#include "W3DDevice/GameClient/W3DSnow.h"
#include "WW3D2/Scene/camera.h"
#include "Engine/Clock.h"
#include "formatinto.h"

//------------------------------------------------------------------------------ Performance Timers 
//#include "Common/PerfMetrics.h"
//#include "Common/PerfTimer.h"

//-------------------------------------------------------------------------------------------------


#include "Common/QuickTrig.h"
#include "GameClient/GameClient.h"	// render interpolation state
#include "GameLogic/GameLogic.h"		// extrapolate particles only while the logic advances
#include "WW3D2/Common/renderdevice.h"
W3DParticleSystemManager::W3DParticleSystemManager()
{
	m_pointGroup = nullptr;
	m_streakLine = nullptr;
	m_posBuffer = nullptr;
	m_RGBABuffer = nullptr;
	m_sizeBuffer = nullptr;
	m_angleBuffer = nullptr;
	m_readyToRender = false;
	m_updateMs = 0.0;
	m_updateParticles = 0.0;
	m_updates = 0;
	m_drawMs = 0.0;
	m_drawParticles = 0.0;
	m_draws = 0;

	m_onScreenParticleCount = 0;

	m_pointGroup = std::make_unique<PointGroupClass>();
	//m_streakLine = NULL;
	m_streakLine = NEW StreakLineClass();
	
	ensurePointBuffers( INITIAL_POINT_BUFFER_SIZE );
}

// The arrays of the CPU path hold every particle of one system; the point group needs them equally long.
void W3DParticleSystemManager::ensurePointBuffers( Int points )
{
	if (m_posBuffer != nullptr && m_posBuffer->Get_Count() >= points)
		return;
	if (m_posBuffer != nullptr)
		points = max( points, 2 * m_posBuffer->Get_Count() );

	REF_PTR_RELEASE(m_posBuffer);
	REF_PTR_RELEASE(m_RGBABuffer);
	REF_PTR_RELEASE(m_sizeBuffer);
	REF_PTR_RELEASE(m_angleBuffer);
	m_posBuffer = NEW_REF( ShareBufferClass<Vector3>, (points, "W3DParticleSystemManager::m_posBuffer") );
	m_RGBABuffer = NEW_REF( ShareBufferClass<Vector4>, (points, "W3DParticleSystemManager::m_RGBABuffer") );
	m_sizeBuffer = NEW_REF( ShareBufferClass<float>, (points, "W3DParticleSystemManager::m_sizeBuffer") );
	m_angleBuffer = NEW_REF( ShareBufferClass<uint16>, (points, "W3DParticleSystemManager::m_angleBuffer") );
	m_personalities.resize( static_cast<size_t>(points) );
}

void W3DParticleSystemManager::releaseDeviceResources()
{
	m_pointGroup.reset();
	m_pointGroup = nullptr;
	if (m_streakLine)
	{
		REF_PTR_RELEASE(m_streakLine);
		m_streakLine = nullptr;
	}
}

W3DParticleSystemManager::~W3DParticleSystemManager()
{
	m_pointGroup.reset();

//	W3DDisplay::m_3DScene->Remove_Render_Object( m_streakLine );

	if (m_streakLine)
	{
		REF_PTR_RELEASE(m_streakLine);
	}

	REF_PTR_RELEASE(m_posBuffer);
	REF_PTR_RELEASE(m_RGBABuffer);
	REF_PTR_RELEASE(m_sizeBuffer);
	REF_PTR_RELEASE(m_angleBuffer);
}

/**
 * Hack because DoParticles is called from Flush(), which is called
 * multiple times per frame.  We only want to render once.
 * @todo Clean up the flag/Flush hack.
 */
void W3DParticleSystemManager::queueParticleRender()
{
	m_readyToRender = true;
}

/**
 * Nasty hack to render particles last. Called directly by WW3D::Flush()
 */
void DoParticles( RenderInfoClass &rinfo )
{
	if (TheParticleSystemManager)
		TheParticleSystemManager->doParticles(rinfo);
}

//temporary hack that checks if texture name starts with "SMUD" - if so, we can assume it's a smudge type
static Bool isSmudgeSystem( ParticleSystem *sys )
{
	return /*sys->isUsingSmudge()*/ *((DWORD *)sys->getParticleTypeName().str()) == 0x44554D53;
}

// Random displacement of the background inside a smudge, new with every tick. Frames between two ticks repeat it,
// so the shimmer has the same pace at every frame rate.
static Vector2 smudgeOffset( UnsignedInt personality )
{
	UnsignedInt h = personality * 0x9E3779B1u ^ TheGameClient->getFrame() * 0x85EBCA77u;
	h ^= h >> 15;
	h *= 0xC2B2AE3Du;
	h ^= h >> 13;
	const Real x = static_cast<Real>( h & 0xFFFFu ) / 65535.0f * 2.0f - 1.0f;
	const Real y = static_cast<Real>( h >> 16 ) / 65535.0f * 2.0f - 1.0f;
	return Vector2( x * 0.06f, y * 0.03f );
}

// Particles of up to this lifetime (seen for three ticks) are taken for a glow at the emitter, not for a trail.
constexpr UnsignedInt SHORT_PARTICLE_LIFETIME = 4;

// Particles are advanced by their per-tick changes so they keep up with interpolated models. Only while the logic has
// counted a frame since the last update(); while paused or with frozen time they would otherwise oscillate.
//
// The emitter moves on between two ticks as well, but emits only in the tick. A free particle stays where it was
// emitted. A glow made of particles that live for a few ticks only would lag behind a moving model and jump after it:
// these keep their place at the emitter and hand it over to the particles of the next tick. The same goes for the
// newest point of a streak, so that the streak starts at the model.
W3DParticleSystemManager::SystemView W3DParticleSystemManager::getSystemView( ParticleSystem *sys ) const
{
	SystemView view = {};
	view.sys = sys;
	view.states = sys->getParticleStates( &view.slots );
	view.additive = ( sys->getShaderType() == ParticleSystemInfo::ADDITIVE );
	if (!GameClient_IsRenderInterpolated())
		return view;

	view.interpolate = TheGameLogic != nullptr && m_lastLogicFrameUpdate != TheGameLogic->getFrame();
	view.renderAlpha = GameClient_RenderInterpolation();
	if (view.slots == 0)
		return view;
	if (sys->isUsingStreak())
	{
		if (sys->isEmitting( FALSE ) && sys->getShownEmitterOffset( &view.emitterOffset ))
			for (UnsignedInt i = view.slots; i-- > 0 && view.carriedHead == nullptr; )
				if (view.states[i].alive)
					view.carriedHead = &view.states[i];
	}
	else if (sys->getShortestLifetime() <= SHORT_PARTICLE_LIFETIME)
		view.carryShortLived = sys->isEmitting( TRUE ) && sys->getShownEmitterOffset( &view.emitterOffset );
	return view;
}

// Between two ticks every value moves on by its change in the next tick, so that growing, turning and fading
// are as smooth as the motion. Ticks show the state itself.
void W3DParticleSystemManager::getShownParticle( const SystemView &view, UnsignedInt slot, ShownParticle *shown )
{
	const ParticleState &state = view.states[slot];
	shown->pos = state.pos;
	shown->color = state.color;
	shown->alpha = state.alpha;
	shown->size = state.size;
	shown->angleZ = state.angleZ;
	if (&state == view.carriedHead || (view.carryShortLived && view.sys->getParticleLifetime( slot ) <= SHORT_PARTICLE_LIFETIME))
	{
		// its successor takes over with these very values
		shown->pos.add( &view.emitterOffset );
		return;
	}
	if (!view.interpolate)
		return;

	const Real t = view.renderAlpha;
	shown->pos.x += state.move.x * t;
	shown->pos.y += state.move.y * t;
	shown->pos.z += state.move.z * t;
	shown->color.red = WWMath::Clamp( state.color.red + (state.colorRate.red + state.colorScale) * t, 0.0f, 1.0f );
	shown->color.green = WWMath::Clamp( state.color.green + (state.colorRate.green + state.colorScale) * t, 0.0f, 1.0f );
	shown->color.blue = WWMath::Clamp( state.color.blue + (state.colorRate.blue + state.colorScale) * t, 0.0f, 1.0f );
	if (!view.additive)	// the update leaves the alpha of additive particles alone
		shown->alpha = WWMath::Clamp( state.alpha + state.alphaRate * t, 0.0f, 1.0f );
	shown->size += state.sizeRate * t;
	if (!state.upTowardsEmitter)	// those get their angle from the position
		shown->angleZ += state.angularRateZ * t;
}

// Outside the edges of screen and terrain?
Bool W3DParticleSystemManager::isCulled( const ShownParticle &shown, const CullBox &cull )
{
	return WWMath::Fabs( shown.pos.x - cull.centerX ) > ( cull.extentX + shown.size )
		|| WWMath::Fabs( shown.pos.y - cull.centerY ) > ( cull.extentY + shown.size )
		|| WWMath::Fabs( shown.pos.z - cull.centerZ ) > ( cull.extentZ + shown.size );
}

// Orientation for the point group, 65536 units per turn; negative angles wrap around.
static uint16 pointOrientation( Real angle )
{
	return static_cast<uint16>( static_cast<int>( angle * (65536.0f / (2.0f * PI)) ) );
}

// Culls the particles of one system and writes the visible ones as GPU instances, with the values the
// position, color, size and angle arrays of the point group path end up as.
void W3DParticleSystemManager::buildInstances( InstancedSystem &system, const CullBox &cull, RenderParticleInstance *out ) const
{
	ParticleSystem *sys = system.sys;
	const Bool field = ( sys->getPriority() == AREA_EFFECT && sys->m_isGroundAligned != FALSE );
	RenderParticleInstance *dst = out + system.first;
	UnsignedInt count = 0;
	UnsignedInt fieldParticles = 0;

	const SystemView view = getSystemView( sys );
	for (UnsignedInt i = 0; i < view.slots; ++i)
	{
		const ParticleState *p = &view.states[i];
		if (!p->alive)
			continue;
		ShownParticle shown;
		getShownParticle( view, i, &shown );
		if (isCulled( shown, cull ))
			continue;

		fieldParticles += field;

		RenderParticleInstance &instance = dst[count++];
		instance.x = shown.pos.x;
		instance.y = shown.pos.y;
		instance.z = shown.pos.z;
		instance.size = shown.size;
		instance.color = RenderDevice::Convert_Color_Clamp( Vector4( shown.color.red, shown.color.green, shown.color.blue, shown.alpha ) );
		instance.orientation = pointOrientation( shown.angleZ );
		instance.seed[0] = static_cast<uint8>(p->personality);
		instance.seed[1] = static_cast<uint8>(p->personality >> 8);
	}
	system.count = count;
	system.fieldParticles = fieldParticles;
}

void W3DParticleSystemManager::doParticles(RenderInfoClass &rinfo)
{
	if (m_readyToRender == false)
		return;

	// external mechanism must tell us when it's OK to render again...
	m_readyToRender = false;
	const Engine::ScopedTimer drawTimer;

	// Particle lighting: object light of the current time of day relative to the afternoon, per channel
	// (ambient plus half the diffuse lights, as on a surface facing no light in particular). The authored
	// daylight look stays; evening and night smoke gets darker and tinted.
	if ((RenderDevice::Get_Effect_Settings().flags & RENDER_EFFECT_PARTICLE_LIGHT)
		&& TheGlobalData->m_timeOfDay >= TIME_OF_DAY_FIRST && TheGlobalData->m_timeOfDay < TIME_OF_DAY_COUNT)
	{
		const Int lightCount = (TheGlobalData->m_numGlobalLights < MAX_GLOBAL_LIGHTS) ? TheGlobalData->m_numGlobalLights : MAX_GLOBAL_LIGHTS;
		const GlobalData::TerrainLighting *now = TheGlobalData->m_terrainObjectsLighting[TheGlobalData->m_timeOfDay];
		const GlobalData::TerrainLighting *noon = TheGlobalData->m_terrainObjectsLighting[TIME_OF_DAY_AFTERNOON];
		Real nowRGB[3] = { now[0].ambient.red, now[0].ambient.green, now[0].ambient.blue };
		Real noonRGB[3] = { noon[0].ambient.red, noon[0].ambient.green, noon[0].ambient.blue };
		for (Int i = 0; i < lightCount; ++i)
		{
			nowRGB[0] += 0.5f * now[i].diffuse.red;
			nowRGB[1] += 0.5f * now[i].diffuse.green;
			nowRGB[2] += 0.5f * now[i].diffuse.blue;
			noonRGB[0] += 0.5f * noon[i].diffuse.red;
			noonRGB[1] += 0.5f * noon[i].diffuse.green;
			noonRGB[2] += 0.5f * noon[i].diffuse.blue;
		}
		float scale[3];
		for (Int c = 0; c < 3; ++c)
		{
			const Real ratio = (noonRGB[c] > 0.05f) ? nowRGB[c] / noonRGB[c] : 1.0f;
			scale[c] = static_cast<float>((ratio < 0.2f) ? 0.2f : ((ratio > 1.25f) ? 1.25f : ratio));
		}
		RenderDevice::Set_Particle_Lighting(scale);
	}

	//reset each frame
	/// @todo lorenzen sez: this should be debug only:
	m_onScreenParticleCount = 0;

 	const FrustumClass & frustum = rinfo.Camera.Get_Frustum();
	AABoxClass bbox;

	//Get a bounding box around our visible universe.  Bounded by terrain and the sky
	//so much tighter fitting volume than what's actually visible.  This will cull
	//particles falling under the ground.

 	TheTerrainRenderObject->getMaximumVisibleBox(frustum, &bbox, TRUE);

	const CullBox cull = { bbox.Center.X, bbox.Center.Y, bbox.Center.Z, bbox.Extent.X, bbox.Extent.Y, bbox.Extent.Z };

	m_fieldParticleCount = 0;

	SmudgeSet *set=nullptr;
	if (TheSmudgeManager)
		set=TheSmudgeManager->addSmudgeSet();	//global smudge set through which all smudges are rendered.

	ParticleSystemManager::ParticleSystemList &particleSysList = TheParticleSystemManager->getAllParticleSystems();

	// Plain particle systems get their GPU instances built up front, straight from the particle states; the
	// draws below keep the order of the system list. (Building takes well under 0.1 ms for 4000 particles,
	// less than waking worker threads costs.)
	m_instancedSystems.clear();
	if (m_pointGroup && PointGroupClass::Prepare_GPU_Instances())
	{
		UnsignedInt total = 0;
		for( ParticleSystemManager::ParticleSystemListIt it = particleSysList.begin(); it != particleSysList.end(); ++it)
		{
			ParticleSystem *sys = (*it);
			if (!sys || sys->isUsingDrawables() || isSmudgeSystem(sys) || sys->isUsingStreak() || sys->getVolumeParticleDepth() > 1)
				continue;
			UnsignedInt slots;
			sys->getParticleStates( &slots );
			const InstancedSystem system = { sys, total, 0, 0 };
			m_instancedSystems.push_back( system );
			total += slots;
		}
		if (m_instances.size() < total)
			m_instances.resize( total );

		for (size_t k = 0; k < m_instancedSystems.size(); ++k)
			buildInstances( m_instancedSystems[k], cull, m_instances.data() );
	}
	size_t nextInstanced = 0;

	for( ParticleSystemManager::ParticleSystemListIt it = particleSysList.begin(); it != particleSysList.end(); ++it)
	{
		ParticleSystem *sys = (*it);
		if (!sys) {
			continue;
		}

		// only look at particle/point style systems
		if (sys->isUsingDrawables())
			continue;

		if (isSmudgeSystem(sys))
		{
			if (TheSmudgeManager && TheGlobalData->m_useHeatEffects)
			{
				//set-up all the per-particle
				const SystemView view = getSystemView( sys );
				for (UnsignedInt i = 0; i < view.slots; ++i)
				{
					const ParticleState *p = &view.states[i];
					if (!p->alive)
						continue;
					ShownParticle shown;
					getShownParticle( view, i, &shown );
					if (isCulled( shown, cull ))
						continue;

					Smudge *smudge = set->addSmudgeToSet();

					smudge->m_pos.Set( shown.pos.x, shown.pos.y, shown.pos.z );
					smudge->m_offset = smudgeOffset( p->personality );
					smudge->m_size = shown.size;
					smudge->m_opacity = shown.alpha;
				}
			}
			continue;
		}

		if (nextInstanced < m_instancedSystems.size() && m_instancedSystems[nextInstanced].sys == sys)
		{
			const InstancedSystem &system = m_instancedSystems[nextInstanced++];
			m_fieldParticleCount += system.fieldParticles;
			if (system.count == 0)
				continue;	//this system has no particles to render

			TextureClass *texture = W3DDisplay::m_assetManager->Get_Texture( sys->getParticleTypeName().str() );
			m_pointGroup->Set_Texture( texture );
			texture->Release_Ref();//release reference since it's held by pointGroup
			m_pointGroup->Set_Flag( PointGroupClass::TRANSFORM, true );	// transform to screen space
			switch( sys->getShaderType() )
			{
				case ParticleSystemInfo::ADDITIVE:
					m_pointGroup->Set_Shader( ShaderClass::_PresetAdditiveSpriteShader );
					break;
				case ParticleSystemInfo::ALPHA:
					m_pointGroup->Set_Shader( ShaderClass::_PresetAlphaSpriteShader );
					break;
				case ParticleSystemInfo::ALPHA_TEST:
					m_pointGroup->Set_Shader( ShaderClass::_PresetATestSpriteShader );
					break;
				case ParticleSystemInfo::MULTIPLY:
					m_pointGroup->Set_Shader( ShaderClass::_PresetMultiplicativeSpriteShader );
					break;
			}
			m_pointGroup->Set_Point_Mode( PointGroupClass::QUADS );
			m_pointGroup->Set_Billboard( sys->shouldBillboard() );
			m_pointGroup->Set_Point_Frame( 0 );
			m_pointGroup->Render_Instances( &m_instances[system.first], static_cast<int>(system.count) );

			m_onScreenParticleCount += system.count;
			continue;
		}

		// build W3D particle buffer
		const SystemView view = getSystemView( sys );
		ensurePointBuffers( static_cast<Int>(view.slots) );

		Int count = 0;
		Vector3 *posArray = m_posBuffer->Get_Array();
		Real *sizeArray = m_sizeBuffer->Get_Array();
		Vector4 *RGBAArray = m_RGBABuffer->Get_Array();
		uint16 *angleArray = m_angleBuffer->Get_Array();
		const Bool field = ( sys->getPriority() == AREA_EFFECT && sys->m_isGroundAligned != FALSE );

		//set-up all the per-particle
		for (UnsignedInt i = 0; i < view.slots; ++i)
		{
			const ParticleState *p = &view.states[i];
			if (!p->alive)
				continue;
			ShownParticle shown;
			getShownParticle( view, i, &shown );
			if (isCulled( shown, cull ))
				continue;

			m_fieldParticleCount += field;

			m_personalities[count] = p->personality;
			posArray[count].Set( shown.pos.x, shown.pos.y, shown.pos.z );
			sizeArray[count] = shown.size;
			RGBAArray[count].Set( shown.color.red, shown.color.green, shown.color.blue, shown.alpha );
			angleArray[count] = pointOrientation( shown.angleZ );
			++count;
		}

		if ( count == 0 )
			continue;	//this system has no particles to render

		TextureClass *texture = W3DDisplay::m_assetManager->Get_Texture( sys->getParticleTypeName().str() );
		
		if ( m_streakLine && sys->isUsingStreak() && (count >= 2) ) 
		{
			m_streakLine->Reset_Line();

			m_streakLine->Set_Texture( texture );
			texture->Release_Ref();//release reference since it's held by streakline
			switch( sys->getShaderType() )
			{
				case ParticleSystemInfo::ADDITIVE:
					m_streakLine->Set_Shader( ShaderClass::_PresetAdditiveSpriteShader );
					break;
				case ParticleSystemInfo::ALPHA:
					m_streakLine->Set_Shader( ShaderClass::_PresetAlphaSpriteShader );
					break;
				case ParticleSystemInfo::ALPHA_TEST:
					m_streakLine->Set_Shader( ShaderClass::_PresetATestSpriteShader );
					break;
				case ParticleSystemInfo::MULTIPLY:
					m_streakLine->Set_Shader( ShaderClass::_PresetMultiplicativeSpriteShader );
					break;
			}
			
			// The oldest point fades out, otherwise the streak ends in a hard edge. Invisible is black with
			// alpha 0, for a multiplying streak white.
			const Real invisible = (sys->getShaderType() == ParticleSystemInfo::MULTIPLY) ? 1.0f : 0.0f;
			RGBAArray[0].X = invisible;
			RGBAArray[0].Y = invisible;
			RGBAArray[0].Z = invisible;
			RGBAArray[0].W = 0.0f;

			//UPDATE THE STREAK'S ARRAYS
			m_streakLine->Set_LocsWidthsColors( 
				count,
				m_posBuffer->Get_Array(),
				m_sizeBuffer->Get_Array(),
				m_RGBABuffer->Get_Array(),
				m_personalities.data()
				);

			//WWASSERT( m_streakLine->Get_Num_Points() == count );

			//RENDER STREAK!
			m_streakLine->Render( rinfo );
			
		}
		else 
		{

			WWASSERT( m_pointGroup );

			if ( m_pointGroup ) // this catches the particle and volumeparticle cases
			{
				// render all the systems' particles
				m_pointGroup->Set_Texture( texture );
				texture->Release_Ref();//release reference since it's held by pointGroup
				m_pointGroup->Set_Flag( PointGroupClass::TRANSFORM, true );	// transform to screen space

				switch( sys->getShaderType() )
				{
					case ParticleSystemInfo::ADDITIVE:
						m_pointGroup->Set_Shader( ShaderClass::_PresetAdditiveSpriteShader );
						break;
					case ParticleSystemInfo::ALPHA:
						m_pointGroup->Set_Shader( ShaderClass::_PresetAlphaSpriteShader );
						break;
					case ParticleSystemInfo::ALPHA_TEST:
						m_pointGroup->Set_Shader( ShaderClass::_PresetATestSpriteShader );
						break;
					case ParticleSystemInfo::MULTIPLY:
						m_pointGroup->Set_Shader( ShaderClass::_PresetMultiplicativeSpriteShader );
						break;
				}

				/// @todo Use both QUADS and TRIS for particles
				m_pointGroup->Set_Point_Mode( PointGroupClass::QUADS );
				m_pointGroup->Set_Arrays( m_posBuffer, m_RGBABuffer, nullptr, m_sizeBuffer, m_angleBuffer, nullptr, count );
				m_pointGroup->Set_Billboard(sys->shouldBillboard());

				/// @todo Support animated texture particles
				/// @todo lorenzen sez: unimplemented code wastes cpu cycles
				m_pointGroup->Set_Point_Frame( 0 );

				//RENDER IT!
				if( sys->getVolumeParticleDepth() > 1 )
				{
					m_pointGroup->RenderVolumeParticle( rinfo, sys->getVolumeParticleDepth() );
				}
				else
					m_pointGroup->Render( rinfo );
		
			}
		}


		/// @todo lorenzen sez: this should be debug only:
		//add particle count to total
		m_onScreenParticleCount += count;

	/*
		// draw the wind vector for this particle system on the screen
		UnsignedInt width = TheDisplay->getWidth();
		UnsignedInt height = TheDisplay->getHeight();
		Coord3D worldStart, worldEnd;
		ICoord2D pixelStart, pixelEnd;
		sys->getPosition( &worldStart );
		worldEnd.x = Cos( sys->getWindAngle() ) * 50.0f + worldStart.x;
		worldEnd.y = Sin( sys->getWindAngle() ) * 50.0f + worldStart.y;
		worldEnd.z = worldStart.z;
		TheTacticalView->worldToScreen( &worldStart, &pixelStart );
		TheTacticalView->worldToScreen( &worldEnd, &pixelEnd );
		Color colorStart = GameMakeColor( 255, 255, 255, 255 );
		Color colorEnd = GameMakeColor( 255, 128, 128, 255 );
		TheDisplay->drawLine( pixelStart.x, pixelStart.y, pixelEnd.x, pixelEnd.y, 1.0f, colorStart, colorEnd );
	*/


	}// next system

		/// @todo lorenzen sez: this should be debug only:
	TheParticleSystemManager->setOnScreenParticleCount(m_onScreenParticleCount);

	//Draw any particles belonging to weather effects
	if (TheSnowManager)
		(static_cast<W3DSnowManager *>(TheSnowManager))->render(rinfo);

	//Now process screen smudges which are particles that distort the background behind them.
	if(TheSmudgeManager)
	{
		(static_cast<W3DSmudgeManager *>(TheSmudgeManager))->render(rinfo);
		TheSmudgeManager->reset();	//clear all the smudges after rendering since we fill again each frame.
	}

	m_drawMs += drawTimer.elapsedMilliseconds();
	m_drawParticles += m_onScreenParticleCount;
	++m_draws;
}

void W3DParticleSystemManager::addUpdateTime(double ms)
{
	m_updateMs += ms;
	m_updateParticles += getParticleCount();
	++m_updates;
}

void W3DParticleSystemManager::formatCpuTimes(char *text, size_t size) const
{
	text[0] = 0;
	if (m_updates == 0 && m_draws == 0)
		return;
	const double updates = m_updates ? static_cast<double>(m_updates) : 1.0;
	const double draws = m_draws ? static_cast<double>(m_draws) : 1.0;
	WWFormat::Into(text, size, "PARTICLETIME simulation {:.4f} ms per tick ({:d} ticks, {:.1f} particles) prepare {:.4f} ms per frame ({:d} frames, {:.1f} particles visible)",
		m_updateMs / updates, m_updates, m_updateParticles / updates, m_drawMs / draws, m_draws, m_drawParticles / draws);
}
