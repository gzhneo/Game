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

// FILE: W3DLaserDraw.h ///////////////////////////////////////////////////////////////////////////
// Author: 
// Desc:   
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef __W3DLASERDRAW_H_
#define __W3DLASERDRAW_H_

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "Common/DrawModule.h"
//#include "WW3D2/Line3D.h"
#include "GameClient/Color.h"
#include "W3DDevice/GameClient/W3DWeaponLights.h"

class LaserUpdate;
class SegmentedLineClass;
class TextureClass;

class W3DLaserDrawModuleData : public ModuleData
{
public:

  Color m_innerColor;
  Color m_outerColor;
	Real m_innerBeamWidth;
	Real m_outerBeamWidth;
	Real m_scrollRate;
	Bool m_tile;
  UnsignedInt m_numBeams;
  UnsignedInt m_maxIntensityFrames;
  UnsignedInt m_fadeFrames;
	AsciiString m_textureName;
	UnsignedInt m_segments;
	Real m_arcHeight;
	Real m_segmentOverlapRatio;
	Real m_tilingScalar;

	W3DLaserDrawModuleData();
	~W3DLaserDrawModuleData() override;
	static void buildFieldParse(MultiIniFieldParse& p);
};

//-------------------------------------------------------------------------------------------------
/** W3D laser draw */
//-------------------------------------------------------------------------------------------------
class W3DLaserDraw : public DrawModule, public LaserDrawInterface, public W3DWeaponLightSource
{

	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( W3DLaserDraw, "W3DLaserDraw" )
	MAKE_STANDARD_MODULE_MACRO_WITH_MODULE_DATA( W3DLaserDraw, W3DLaserDrawModuleData )
		
public:

	W3DLaserDraw( Thing *thing, const ModuleData* moduleData );
	// virtual destructor prototype provided by memory pool declaration

	virtual void doDrawModule(const Matrix3D* transformMtx) override;
	virtual void showInterpolated(const Matrix3D* transformMtx, Real alpha) override;
	virtual void endInterpolated() override;
	virtual void releaseShadows(void) override {};	///< we don't care about preserving temporary shadows.	
	virtual void allocateShadows(void) override {};	///< we don't care about preserving temporary shadows.
	virtual void setShadowsEnabled(Bool enable) override { }
	virtual void setFullyObscuredByShroud(Bool fullyObscured) override { };
	virtual void reactToTransformChange(const Matrix3D* oldMtx, const Coord3D* oldPos, Real oldAngle) override { }
	virtual void reactToGeometryChange() override { }
	virtual Bool isLaser() const override { return true; }
	Real getLaserTemplateWidth() const override;
	
	virtual LaserDrawInterface* getLaserDrawInterface() override { return this; }
	virtual const LaserDrawInterface* getLaserDrawInterface() const override { return this; }

	Bool getWeaponLight( W3DWeaponLight &light ) const override;
	Bool getImpactLight( W3DWeaponLight &light ) const override;

protected:

	LaserUpdate *findLaserUpdate() const;
	void placeLines( const Coord3D& start, const Coord3D& end, Real widthScale );

	void setGlowColor();

	enum { GLOW_HALO, GLOW_CORE, GLOW_LINES };
	SegmentedLineClass **m_line3D;  ///< line 3D for effect
	SegmentedLineClass **m_glowLine;	///< GLOW_LINES per segment around and inside the beam (beamglow), nullptr = off
	TextureClass *m_texture;
	Real m_textureAspectRatio;			///< aspect ratio of texture
	Bool m_selfDirty;								// not saved
	Vector3 *m_baseColor;						///< colour per line as set up from the module data
	Bool m_superseded;							///< a newer laser of the same shooter/target pair is drawn instead (not saved)
	Vector3 m_lightColor;						///< colour of the light the beam casts, brightest channel 1; 0 = no light
	Real m_stackBrightness;					///< brightness factor last applied to the line colours (not saved)
	Coord3D m_tickStart;						///< the laser as drawn in the tick (not saved)
	Coord3D m_tickEnd;
	Real m_tickWidthScale;
	Coord3D m_shownStart;						///< the laser as the lines show it now (not saved)
	Coord3D m_shownEnd;
	Real m_shownWidthScale;
	Bool m_interpolated;						///< the lines show an interpolated frame (not saved)

};

#endif // __W3DLASERDRAW_H_

