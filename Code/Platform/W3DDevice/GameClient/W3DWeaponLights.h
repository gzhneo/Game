/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// W3DWeaponLights.h ------------------------------------------------------------------------------
//
// What weapons light up besides the light pulses and particles of their effects: laser beams, tracers and the muzzle flash
// that is part of a model. The collection of the dynamic lights (W3DDisplay.cpp) reads them every drawn frame. Client only:
// nothing here is read by the game logic.
// ------------------------------------------------------------------------------------------------

#pragma once

#include "Lib/BaseType.h"
#include "WWMath/vector3.h"

/// A light in world space: a point, or a line with its other end at end (isLine). The color carries the intensity.
struct W3DWeaponLight
{
	Vector3	start;
	Vector3	end;
	Vector3	color;
	Real		radius;
	Bool		isLine;
};

/// A draw module that lights its surroundings while it exists. The objects form a list of their own, in order of creation.
class W3DWeaponLightSource
{
public:
	enum Kind { BEAM, TRACER };

	/// The light at this moment; false if there is none.
	virtual Bool getWeaponLight( W3DWeaponLight &light ) const = 0;

	/// A second light where a beam hits (beamglow); false if there is none.
	virtual Bool getImpactLight( W3DWeaponLight & ) const { return FALSE; }

	Kind getWeaponLightKind() const { return m_kind; }
	const W3DWeaponLightSource *getNextWeaponLight() const { return m_next; }
	static const W3DWeaponLightSource *getFirstWeaponLight() { return s_first; }

protected:
	explicit W3DWeaponLightSource( Kind kind );
	virtual ~W3DWeaponLightSource();

private:
	W3DWeaponLightSource( const W3DWeaponLightSource & ) = delete;
	W3DWeaponLightSource &operator=( const W3DWeaponLightSource & ) = delete;

	Kind m_kind;
	W3DWeaponLightSource *m_prev;
	W3DWeaponLightSource *m_next;
	static W3DWeaponLightSource *s_first;
	static W3DWeaponLightSource *s_last;
};

/// The muzzle flash of a model came on: size is the radius of its mesh.
void W3DWeaponLights_AddMuzzleFlash( const Vector3 &pos, Real size );

/// The lights of the muzzle flashes at the render time nowMs, at most limit; returns how many.
Int W3DWeaponLights_GetMuzzleFlashes( UnsignedInt nowMs, W3DWeaponLight *lights, Int limit );
