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

// FILE: W3DLaserDraw.cpp /////////////////////////////////////////////////////////////////////////
// Author: Colin Day, May 2001
// Desc:   W3DLaserDraw 
// Updated: Kris Morness July 2002 -- made it data driven and added new features to make it flexible.
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include <math.h>
#include <stdlib.h>

#include "Common/GlobalData.h"
#include "Common/Thing.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#include "GameClient/Color.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameClient.h"
#include "GameClient/RayEffect.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Module/LaserUpdate.h"
#include "W3DDevice/GameClient/Module/W3DLaserDraw.h"
#include "W3DDevice/GameClient/W3DDisplay.h"
#include "W3DDevice/GameClient/W3DScene.h"
#include "WW3D2/Scene/rinfo.h"
#include "WW3D2/Scene/camera.h"
#include "WW3D2/Effects/segline.h"
#include "WWMath/vector3.h"
#include "WW3D2/System/assetmgr.h"
#include "WW3D2/System/ww3d.h"
#include "LogicMath/LogicMath.h"


// PUBLIC FUNCTIONS ///////////////////////////////////////////////////////////////////////////////

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
W3DLaserDrawModuleData::W3DLaserDrawModuleData()
{
	m_innerBeamWidth = 0.0f;         //The total width of beam
	m_outerBeamWidth = 1.0f;         //The total width of beam
  m_numBeams = 1;                 //Number of overlapping cylinders that make the beam. 1 beam will just use inner data.
  m_maxIntensityFrames = 0;				//Laser stays at max intensity for specified time in ms.
  m_fadeFrames = 0;               //Laser will fade and delete.
	m_scrollRate = 0.0f;
	m_tile = false;
	m_segments = 1;
	m_arcHeight = 0.0f;
	m_segmentOverlapRatio = 0.0f;
	m_tilingScalar = 1.0f;
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
W3DLaserDrawModuleData::~W3DLaserDrawModuleData()
{
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void W3DLaserDrawModuleData::buildFieldParse(MultiIniFieldParse& p) 
{
  ModuleData::buildFieldParse(p);

	static const FieldParse dataFieldParse[] = 
	{
		{ "NumBeams",							INI::parseUnsignedInt,					nullptr, offsetof( W3DLaserDrawModuleData, m_numBeams ) },
		{ "InnerBeamWidth",				INI::parseReal,									nullptr, offsetof( W3DLaserDrawModuleData, m_innerBeamWidth ) },
		{ "OuterBeamWidth",				INI::parseReal,									nullptr, offsetof( W3DLaserDrawModuleData, m_outerBeamWidth ) },
		{ "InnerColor",						INI::parseColorInt,							nullptr, offsetof( W3DLaserDrawModuleData, m_innerColor ) },
		{ "OuterColor",						INI::parseColorInt,							nullptr, offsetof( W3DLaserDrawModuleData, m_outerColor ) },
		{ "MaxIntensityLifetime",	INI::parseDurationUnsignedInt,	nullptr, offsetof( W3DLaserDrawModuleData, m_maxIntensityFrames ) },
		{ "FadeLifetime",					INI::parseDurationUnsignedInt,	nullptr, offsetof( W3DLaserDrawModuleData, m_fadeFrames ) },
		{ "Texture",							INI::parseAsciiString,					nullptr, offsetof( W3DLaserDrawModuleData, m_textureName ) },
		{ "ScrollRate",						INI::parseReal,									nullptr, offsetof( W3DLaserDrawModuleData, m_scrollRate ) },
		{ "Tile",									INI::parseBool,									nullptr, offsetof( W3DLaserDrawModuleData, m_tile ) },
		{ "Segments",							INI::parseUnsignedInt,					nullptr, offsetof( W3DLaserDrawModuleData, m_segments ) },
    { "ArcHeight",						INI::parseReal,									nullptr, offsetof( W3DLaserDrawModuleData, m_arcHeight ) },
		{ "SegmentOverlapRatio",	INI::parseReal,									nullptr, offsetof( W3DLaserDrawModuleData, m_segmentOverlapRatio ) },
		{ "TilingScalar",					INI::parseReal,									nullptr, offsetof( W3DLaserDrawModuleData, m_tilingScalar ) },
		{ 0, 0, 0, 0 }
	};
  p.add(dataFieldParse);
}


//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
W3DLaserDraw::W3DLaserDraw( Thing *thing, const ModuleData* moduleData ) : 
	DrawModule( thing, moduleData ),
	W3DWeaponLightSource( BEAM ),
	m_line3D(nullptr),
	m_glowLine(nullptr),
	m_baseColor(nullptr),
	m_superseded(FALSE),
	m_lightColor( 0.0f, 0.0f, 0.0f ),
	m_stackBrightness(1.0f),
	m_texture(nullptr),
	m_textureAspectRatio(1.0f),
	m_selfDirty(TRUE)
{
	m_tickStart.zero();
	m_tickEnd.zero();
	m_tickWidthScale = 1.0f;
	m_shownStart.zero();
	m_shownEnd.zero();
	m_shownWidthScale = 1.0f;
	m_interpolated = false;

	Vector3 dummyPos1( 0.0f, 0.0f, 0.0f );
	Vector3 dummyPos2( 1.0f, 1.0f, 1.0f );
	Int i;

	const W3DLaserDrawModuleData *data = getW3DLaserDrawModuleData();

	m_texture = WW3DAssetManager::Get_Instance()->Get_Texture( data->m_textureName.str() );
	if (m_texture)
	{
		if (!m_texture->Is_Initialized())
			m_texture->Init();	//make sure texture is actually loaded before accessing surface.

		SurfaceClass::SurfaceDescription surfaceDesc; 
		m_texture->Get_Level_Description(surfaceDesc);
		m_textureAspectRatio = static_cast<Real>(surfaceDesc.Width)/static_cast<Real>(surfaceDesc.Height);
	}

	//Get the color components for calculation purposes.
	Real innerRed, innerGreen, innerBlue, innerAlpha, outerRed, outerGreen, outerBlue, outerAlpha;
	GameGetColorComponentsReal( data->m_innerColor, &innerRed, &innerGreen, &innerBlue, &innerAlpha );
	GameGetColorComponentsReal( data->m_outerColor, &outerRed, &outerGreen, &outerBlue, &outerAlpha );

	//Make sure our beams range between 1 and the maximum cap.
#ifdef I_WANT_TO_BE_FIRED
// srj sez: this data is const for a reason. casting away the constness because we don't like the values
// isn't an acceptable solution. if you need to constrain the values, do so at parsing time, when
// it's still legal to modify these values. (In point of fact, there's not even really any reason to limit
// the numBeams or segments anymore.)
	data->m_numBeams =		 __min( __max( 1, data->m_numBeams ), MAX_LASER_LINES );
	data->m_segments =		 __min( __max( 1, data->m_segments ), MAX_SEGMENTS );
	data->m_tilingScalar = __max( 0.01f, data->m_tilingScalar );
#endif

	//Allocate an array of lines equal to the number of beams * segments
	m_line3D = NEW SegmentedLineClass *[ data->m_numBeams * data->m_segments ];
	m_baseColor = NEW Vector3[ data->m_numBeams * data->m_segments ];

	for( int segment = 0; static_cast<UnsignedInt>(segment) < data->m_segments; segment++ )
	{
		//We don't care about segment positioning yet until we actually set the position
		
		// create all the lines we need at the right transparency level
		for( i = data->m_numBeams - 1; i >= 0; i-- )
		{
			int index = segment * data->m_numBeams + i;

			Real red, green, blue, alpha, width;

			if( data->m_numBeams == 1 )
			{	
				width = data->m_innerBeamWidth;
				alpha = innerAlpha;
				red = innerRed * innerAlpha;
				green = innerGreen * innerAlpha;
				blue = innerBlue * innerAlpha;
			}
			else
			{
				//Calculate the scale between min and max values
				//0 means use min value, 1 means use max value
				//0.2 means min value + 20% of the diff between min and max
				Real scale = i / ( data->m_numBeams - 1.0f);
				
				width		= data->m_innerBeamWidth	+ scale * (data->m_outerBeamWidth - data->m_innerBeamWidth);
				alpha		= innerAlpha							+ scale * (outerAlpha - innerAlpha);
				red			= innerRed								+ scale * (outerRed - innerRed) * innerAlpha;
				green		= innerGreen							+ scale * (outerGreen - innerGreen) * innerAlpha;
				blue		= innerBlue								+ scale * (outerBlue - innerBlue) * innerAlpha;
			}

			m_line3D[ index ] = NEW SegmentedLineClass;
			
			SegmentedLineClass *line = m_line3D[ index ];
			if( line )
			{
				line->Set_Texture( m_texture );
				line->Set_Shader( ShaderClass::_PresetAdditiveShader );	//pick the alpha blending mode you want - see shader.h for others.
				line->Set_Width( width );
				line->Set_Color( Vector3( red, green, blue ) );
				m_baseColor[ index ] = Vector3( red, green, blue );
				// The texture scroll is set in doDrawModule from the render clock.
				line->Set_UV_Offset_Rate( Vector2(0.0f, 0.0f) );
				if( m_texture )
				{
					line->Set_Texture_Mapping_Mode(SegLineRendererClass::TILED_TEXTURE_MAP);	//this tiles the texture across the line
				}

				// add to scene
				W3DDisplay::m_3DScene->Add_Render_Object( line );	//add it to our scene so it gets rendered with other objects.

				// hide the render object until the first time we come to draw it and
				// set the correct position
				line->Set_Visible( 0 );
			}


		}  // end for i

	} //end segment loop

	// The wide outer beams of a stack cover the most area and carry the color of the glow.
	Real widthSum = 0.0f;
	for( UnsignedInt beam = 0; beam < data->m_numBeams; ++beam )
	{
		const Real scale = data->m_numBeams > 1 ? beam / ( data->m_numBeams - 1.0f ) : 0.0f;
		const Real width = MAX( data->m_innerBeamWidth + scale * ( data->m_outerBeamWidth - data->m_innerBeamWidth ), 0.01f );
		m_lightColor += m_baseColor[ beam ] * width;
		widthSum += width;
	}
	if( widthSum > 0.0f )
		m_lightColor /= widthSum;
	const Real peak = MAX( m_lightColor.X, MAX( m_lightColor.Y, m_lightColor.Z ) );
	if( peak >= 0.05f )
		m_lightColor /= peak;
	else
		m_lightColor.Set( 0.0f, 0.0f, 0.0f );

	// A hot core inside the beam and a wide faint halo around it.
	if( TheGlobalData->m_renderEffectBeamGlow > 0.0f && m_lightColor.Length2() > 0.0f )
	{
		m_glowLine = NEW SegmentedLineClass *[ GLOW_LINES * data->m_segments ];
		for( UnsignedInt line = 0; line < GLOW_LINES * data->m_segments; ++line )
		{
			SegmentedLineClass *glow = NEW SegmentedLineClass;
			glow->Set_Texture( m_texture );
			glow->Set_Shader( ShaderClass::_PresetAdditiveShader );
			glow->Set_UV_Offset_Rate( Vector2( 0.0f, 0.0f ) );
			if( m_texture )
				glow->Set_Texture_Mapping_Mode( SegLineRendererClass::TILED_TEXTURE_MAP );
			W3DDisplay::m_3DScene->Add_Render_Object( glow );
			glow->Set_Visible( 0 );
			m_glowLine[ line ] = glow;
		}
		setGlowColor();
	}
}

//-------------------------------------------------------------------------------------------------
/** The core is nearly white and lies over the beam, so an HDR scene target gets more than white there. */
//-------------------------------------------------------------------------------------------------
void W3DLaserDraw::setGlowColor()
{
	if( m_glowLine == nullptr )
		return;
	const Real strength = TheGlobalData->m_renderEffectBeamGlow * m_stackBrightness;
	const Real core = MIN( 0.8f * strength, 1.0f ), halo = MIN( 0.22f * strength, 1.0f );
	const Vector3 white( 1.0f, 1.0f, 1.0f );
	for( UnsignedInt segment = 0; segment < getW3DLaserDrawModuleData()->m_segments; ++segment )
	{
		m_glowLine[ segment * GLOW_LINES + GLOW_HALO ]->Set_Color( m_lightColor * halo );
		m_glowLine[ segment * GLOW_LINES + GLOW_CORE ]->Set_Color( ( m_lightColor * 0.4f + white * 0.6f ) * core );
	}
}

//-------------------------------------------------------------------------------------------------
/** A small bright light in front of the place the beam hits, on top of the light along the beam. */
//-------------------------------------------------------------------------------------------------
Bool W3DLaserDraw::getImpactLight( W3DWeaponLight &light ) const
{
	if( m_glowLine == nullptr || !getWeaponLight( light ) )
		return FALSE;
	const W3DLaserDrawModuleData *data = getW3DLaserDrawModuleData();
	Vector3 back = light.start - light.end;
	const Real length = back.Length();
	if( length > 0.01f )
		light.end += back * ( MIN( 6.0f, 0.5f * length ) / length );
	if( data->m_arcHeight > 0.0f && data->m_segments > 1 )
		light.end.Z -= data->m_arcHeight * ( 2.0f / PI );		// the arc comes down to its end
	light.start = light.end;
	light.isLine = FALSE;
	light.color *= 1.5f * MIN( TheGlobalData->m_renderEffectBeamGlow, 2.0f );
	light.radius *= 0.9f;
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** The beam lights its surroundings along its whole length, the wider the brighter and farther. */
//-------------------------------------------------------------------------------------------------
Bool W3DLaserDraw::getWeaponLight( W3DWeaponLight &light ) const
{
	if( m_superseded || m_lightColor.Length2() <= 0.0f )
		return FALSE;
	Drawable *draw = const_cast<W3DLaserDraw*>( this )->getDrawable();
	if( draw == nullptr || draw->isDrawableEffectivelyHidden() )
		return FALSE;
	// A frame without the update of the tick shows the lines as placed; otherwise doDrawModule follows and places them
	// where the update has them now.
	Coord3D start = m_shownStart, end = m_shownEnd;
	Real shownWidthScale = m_shownWidthScale;
	if( !GameClient_IsRenderOnlyFrame() )
	{
		LaserUpdate *update = findLaserUpdate();
		if( update == nullptr )
			return FALSE;
		start = *update->getStartPos();
		end = *update->getEndPos();
		shownWidthScale = update->getWidthScale();
	}
	else if( m_selfDirty )
		return FALSE;	// not drawn yet
	const W3DLaserDrawModuleData *data = getW3DLaserDrawModuleData();
	const Real width = data->m_numBeams > 1 ? MAX( data->m_innerBeamWidth, data->m_outerBeamWidth ) : data->m_innerBeamWidth;
	const Real widthScale = MIN( MAX( shownWidthScale, 0.0f ), 1.0f );
	const Real intensity = MIN( 0.3f + 0.03f * width, 1.0f ) * widthScale * MIN( m_stackBrightness, 1.5f );
	if( intensity < 0.02f )
		return FALSE;
	light.start.Set( start.x, start.y, start.z );
	light.end.Set( end.x, end.y, end.z );
	if( data->m_arcHeight > 0.0f && data->m_segments > 1 )
	{
		// An arc is a straight line at its mean height.
		light.start.Z += data->m_arcHeight * ( 2.0f / PI );
		light.end.Z += data->m_arcHeight * ( 2.0f / PI );
	}
	light.color = m_lightColor * intensity;
	light.radius = MIN( MAX( 30.0f + 4.0f * width, 35.0f ), 200.0f );
	light.isLine = TRUE;
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
// Slow visible scrolling (a few UV units per second) is kept; the ECM stream asks for 35, which strobes at
// common frame rates. Very large rates are a deliberate blur and stay.
//-------------------------------------------------------------------------------------------------
static Real visibleScrollRate( Real scrollRate )
{
	const Real maxVisibleScroll = 5.0f;
	if( fabsf( scrollRate ) > maxVisibleScroll && fabsf( scrollRate ) < 100.0f )
		return scrollRate < 0.0f ? -maxVisibleScroll : maxVisibleScroll;
	return scrollRate;
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
W3DLaserDraw::~W3DLaserDraw( void )
{
	const W3DLaserDrawModuleData *data = getW3DLaserDrawModuleData();

	for( int i = 0; static_cast<UnsignedInt>(i) < data->m_numBeams * data->m_segments; i++ )
	{

		// remove line from scene
		W3DDisplay::m_3DScene->Remove_Render_Object( m_line3D[ i ] );

		// delete line
		REF_PTR_RELEASE( m_line3D[ i ] );

	}  // end for i

	if( m_glowLine )
	{
		for( UnsignedInt line = 0; line < GLOW_LINES * data->m_segments; ++line )
		{
			W3DDisplay::m_3DScene->Remove_Render_Object( m_glowLine[ line ] );
			REF_PTR_RELEASE( m_glowLine[ line ] );
		}
		delete [] m_glowLine;
	}

	delete [] m_line3D;
	delete [] m_baseColor;
	// the texture from Get_Texture() is ref-counted and must be released here
	REF_PTR_RELEASE(m_texture);
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
Real W3DLaserDraw::getLaserTemplateWidth() const
{
	const W3DLaserDrawModuleData *data = getW3DLaserDrawModuleData();
	return data->m_outerBeamWidth * 0.5f;
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
LaserUpdate *W3DLaserDraw::findLaserUpdate() const
{
	static NameKeyType key_LaserUpdate = NAMEKEY( "LaserUpdate" );
	return static_cast<LaserUpdate*>( const_cast<Drawable*>( getDrawable() )->findClientUpdateModule( key_LaserUpdate ) );
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void W3DLaserDraw::doDrawModule(const Matrix3D* transformMtx)
{
	//UnsignedInt currentFrame = TheGameClient->getFrame();
	const W3DLaserDrawModuleData *data = getW3DLaserDrawModuleData();

	//Get the updatemodule that drives it...
	LaserUpdate *update = findLaserUpdate();
	if( !update )
	{
		DEBUG_ASSERTCRASH( 0, ("W3DLaserDraw::doDrawModule() expects its owner drawable %s to have a ClientUpdate = LaserUpdate module.", getDrawable()->getTemplate()->getName().str() ));
		return;
	}

	// Stacked stream (a new laser before the old ones expire): only the newest is drawn, as bright as the smoothed
	// stack, so the beam no longer flickers with the changing number of overlapping additive beams.
	const Bool superseded = update->isSupersededInPair();
	if( superseded != m_superseded )
	{
		m_superseded = superseded;
		m_selfDirty = true;
	}
	if( !m_superseded )
	{
		const Real brightness = update->getPairBrightness();
		if( fabsf( brightness - m_stackBrightness ) > 0.001f )
		{
			m_stackBrightness = brightness;
			for( UnsignedInt i = 0; i < data->m_numBeams * data->m_segments; ++i )
				if( m_line3D[ i ] )
					m_line3D[ i ]->Set_Color( m_baseColor[ i ] * m_stackBrightness );
			setGlowColor();
		}
	}

	// The scroll phase comes from the render clock, so a stream that replaces the previous one of a stacked pair
	// continues its texture instead of restarting it with every shot.
	const Real scrollRate = visibleScrollRate( data->m_scrollRate );
	if( !m_superseded && scrollRate != 0.0f )
	{
		double phase = static_cast<double>( WW3D::Get_Sync_Time() ) * 0.001 * scrollRate;
		phase -= floor( phase );
		for( UnsignedInt i = 0; i < data->m_numBeams * data->m_segments; ++i )
			if( m_line3D[ i ] )
				m_line3D[ i ]->Set_Current_UV_Offset( Vector2( 0.0f, static_cast<float>( phase ) ) );
		if( m_glowLine )
			for( UnsignedInt line = 0; line < GLOW_LINES * data->m_segments; ++line )
				m_glowLine[ line ]->Set_Current_UV_Offset( Vector2( 0.0f, static_cast<float>( phase ) ) );
	}

	//If the update has moved the laser, it requires a reset of the laser.
	if (update->isDirty() || m_selfDirty)
	{
		update->setDirty(false);
		m_selfDirty = false;

		m_tickStart = *update->getStartPos();
		m_tickEnd = *update->getEndPos();
		m_tickWidthScale = update->getWidthScale();
		placeLines( m_tickStart, m_tickEnd, m_tickWidthScale );
	}
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void W3DLaserDraw::showInterpolated(const Matrix3D* , Real alpha)
{
	LaserUpdate *update = findLaserUpdate();
	if( !update || m_superseded )
		return;

	Coord3D start = m_tickStart, end = m_tickEnd;
	update->getShownPoints( &start, &end, alpha );
	update->showFlares( start, end );
	const Real widthScale = update->getShownWidthScale( alpha );
	if( start == m_tickStart && end == m_tickEnd && widthScale == m_tickWidthScale )
		return;
	placeLines( start, end, widthScale );
	m_interpolated = true;
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void W3DLaserDraw::endInterpolated()
{
	if( m_interpolated )
		placeLines( m_tickStart, m_tickEnd, m_tickWidthScale );
	m_interpolated = false;
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void W3DLaserDraw::placeLines( const Coord3D& start, const Coord3D& end, Real widthScale )
{
	const W3DLaserDrawModuleData *data = getW3DLaserDrawModuleData();
	Vector3 laserPoints[ 2 ];
	m_shownStart = start;
	m_shownEnd = end;
	m_shownWidthScale = widthScale;

	for( int segment = 0; static_cast<UnsignedInt>(segment) < data->m_segments; segment++ )
	{
		if( data->m_arcHeight > 0.0f && data->m_segments > 1 )
		{
			//CALCULATE A CURVED LINE BASED ON TOTAL LENGTH AND DESIRED HEIGHT INCREASE
			//To do this we will use a portion of the cos wave ranging between -0.25PI
			//and +0.25PI. 0PI is 1.0 and 0.25PI is 0.70 -- resulting in a somewhat
			//gentle curve depending on the line height and length. We also have to make
			//the line *level* for this phase of the calculations.

			//Get the desired direct line
			Coord3D lineStart, lineEnd, lineVector;
			lineStart = start;
			lineEnd = end;
			//This is critical -- in the case we have sloped lines (at the end, we'll fix it)
//				lineEnd.z = lineStart.z;

			//Get the length of the line
			lineVector.set( &lineEnd );
			lineVector.sub( &lineStart );
			Real lineLength = lineVector.length();

			//Get the middle point (we'll use this to determine how far we are from
			//that to calculate our height -- middle point is the highest).
			Coord3D lineMiddle;
			lineMiddle.set( &lineStart );
			lineMiddle.add( &lineEnd );
			lineMiddle.scale( 0.5 );

			//The half length is used to scale with the distance from middle to 
			//get our cos( 0 to 0.25 PI) cos value
			Real halfLength = lineLength * 0.5f;
			// Start and target coincide: dividing by zero would put NaN into the beam points.
			if( halfLength < 0.01f )
				halfLength = 0.01f;

			//Now calculate which segment we will use.
			Real startSegmentRatio = segment / (static_cast<Real>(data->m_segments));
			Real endSegmentRatio = (segment + 1.0f) / (static_cast<Real>(data->m_segments));

			//Offset the segment ever-so-slightly to minimize overlap -- only apply
			//to segments that are not the start/end point
			if( segment > 0 ) 
			{
				startSegmentRatio -= data->m_segmentOverlapRatio;
			}
			if( static_cast<UnsignedInt>(segment) < data->m_segments - 1 )
			{
				endSegmentRatio += data->m_segmentOverlapRatio;
			}

			//Calculate our start segment position on the *ground*.
			Coord3D segmentStart, segmentEnd, vector;
			vector.set( &lineVector );
			vector.scale( startSegmentRatio );
			segmentStart.set( &lineStart );
			segmentStart.add( &vector );

			//Calculate our end segment position on the *ground*.
			vector.set( &lineVector );
			vector.scale( endSegmentRatio );
			segmentEnd.set( &lineStart );
			segmentEnd.add( &vector );

			//--------------------------------------------------------------------------------
			//Now at this point, we have our segment line in the level positions that we want.
			//Calculate the raised height for the start/end segment positions using cosine.
			//--------------------------------------------------------------------------------

			//Calculate the distance from midpoint for the start positions.
			vector.set( &lineMiddle );
			vector.sub( &segmentStart );
			Real dist = vector.length();
			Real scaledRadians = dist / halfLength * PI * 0.5f; 
			Real height = LogicMath::cosf( scaledRadians );
			height *= data->m_arcHeight;
			segmentStart.z += height;

			//Now do the same thing for the end position.
			vector.set( &lineMiddle );
			vector.sub( &segmentEnd );
			dist = vector.length();
			scaledRadians = dist / halfLength * PI * 0.5f; 
			height = LogicMath::cosf( scaledRadians );
			height *= data->m_arcHeight;
			segmentEnd.z += height;
			
			//This makes the laser skim the ground rather than penetrate it!
			laserPoints[ 0 ].Set( segmentStart.x, segmentStart.y, 
				MAX( segmentStart.z, 2.0f + TheTerrainLogic->getGroundHeight(segmentStart.x, segmentStart.y) ) );
			laserPoints[ 1 ].Set( segmentEnd.x, segmentEnd.y, 
				MAX( segmentEnd.z, 2.0f + TheTerrainLogic->getGroundHeight(segmentEnd.x, segmentEnd.y) ) );
			
		}
		else
		{
			//No arc -- way simpler!
			laserPoints[ 0 ].Set( start.x, start.y, start.z );
			laserPoints[ 1 ].Set( end.x, end.y, end.z );
		}

		//Get the color components for calculation purposes.
		Real innerRed, innerGreen, innerBlue, innerAlpha, outerRed, outerGreen, outerBlue, outerAlpha;
		GameGetColorComponentsReal( data->m_innerColor, &innerRed, &innerGreen, &innerBlue, &innerAlpha );
		GameGetColorComponentsReal( data->m_outerColor, &outerRed, &outerGreen, &outerBlue, &outerAlpha );

		for( Int i = data->m_numBeams - 1; i >= 0; i-- )
		{

			Real alpha, width;
			int index = segment * data->m_numBeams + i;

			if( data->m_numBeams == 1 )
			{	
				width = data->m_innerBeamWidth * widthScale;
				alpha = innerAlpha;
			}
			else
			{
				//Calculate the scale between min and max values
				//0 means use min value, 1 means use max value
				//0.2 means min value + 20% of the diff between min and max
				Real scale = i / ( data->m_numBeams - 1.0f);
				width		= (data->m_innerBeamWidth	+ scale * (data->m_outerBeamWidth - data->m_innerBeamWidth));
				width *= widthScale;
				alpha		= innerAlpha							+ scale * (outerAlpha - innerAlpha);
			}


			//Calculate the number of times to tile the line based on the height of the texture used.
			if( m_texture && data->m_tile )
			{
				//Calculate the length of the line.
				Vector3 lineVector;
				Vector3::Subtract( laserPoints[1], laserPoints[0], &lineVector );
				Real length = lineVector.Length();

				//Adjust tile factor so texture is NOT stretched but tiled equally in both width and length.
				Real tileFactor = length/width*m_textureAspectRatio*data->m_tilingScalar;

				//Set the tile factor
				m_line3D[ index ]->Set_Texture_Tile_Factor( tileFactor );	//number of times to tile texture across each segment
			}

			m_line3D[ index ]->Set_Width( m_superseded ? 0.0f : width );
			m_line3D[ index ]->Set_Points( 2, &laserPoints[0] );
		}

		if( m_glowLine )
		{
			const Real outer = data->m_numBeams > 1 ? MAX( data->m_innerBeamWidth, data->m_outerBeamWidth ) : data->m_innerBeamWidth;
			const Real widths[ GLOW_LINES ] = { 3.0f * outer * widthScale, MAX( 0.7f * data->m_innerBeamWidth, 0.2f * outer ) * widthScale };
			for( Int kind = 0; kind < GLOW_LINES; ++kind )
			{
				SegmentedLineClass *glow = m_glowLine[ segment * GLOW_LINES + kind ];
				// The texture keeps the length it has on the widest beam.
				if( m_texture && data->m_tile && outer * widthScale > 0.0f )
					glow->Set_Texture_Tile_Factor( ( laserPoints[ 1 ] - laserPoints[ 0 ] ).Length() / ( outer * widthScale ) * m_textureAspectRatio * data->m_tilingScalar );
				glow->Set_Width( m_superseded ? 0.0f : widths[ kind ] );
				glow->Set_Points( 2, &laserPoints[ 0 ] );
			}
		}
	}
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void W3DLaserDraw::crc( Xfer *xfer )
{

	// extend base class
	DrawModule::crc( xfer );

}  // end crc

// ------------------------------------------------------------------------------------------------
/** Xfer method
	* Version Info:
	* 1: Initial version */
// ------------------------------------------------------------------------------------------------
void W3DLaserDraw::xfer( Xfer *xfer )
{

	// version
	const XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// extend base class
	DrawModule::xfer( xfer );

	// Kris says there is no data to save for these, go ask him.
	// m_selfDirty is not saved, is runtime only

}  // end xfer

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void W3DLaserDraw::loadPostProcess( void )
{

	// extend base class
	DrawModule::loadPostProcess();

	m_selfDirty = true;	// so we update the first time after reload

}  // end loadPostProcess
