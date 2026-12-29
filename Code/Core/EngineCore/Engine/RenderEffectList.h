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

// RenderEffectList.h -- reads the lists of render effects ("fxaa,sharpen=0.6,-taa,rtshadows=2") of the detail levels,
// Settings.ini and -effects. Without engine headers, so EngineTests covers it; GlobalData::parseRenderEffects calls it
// and describes the entries.

#pragma once

#ifndef ENGINE_RENDEREFFECTLIST_H
#define ENGINE_RENDEREFFECTLIST_H

namespace Engine
{

/// flags gets the bits of the list, or base without the removed ones if every entry with a bit starts with "-". An entry
/// that is only a value (ray tracing, clouds, snow, ...) never changes flags. Every output except flags may be null and
/// keeps its value when the list does not name it. false: an entry is unknown, the others still apply.
bool parseRenderEffects( const char *list, unsigned int *flags, float *sharpen, int *msaa, unsigned int base, int *shadowMapSize,
	float *shadowTerrain, float *terrainDetail, float *terrainRock, float *bloom, float *heat, float *haze, float *lights,
	float *particleLight, float *terrainNormal, float *terrainTess, float *rockTess, float *shadowSoft, float *flatSnow,
	float *heightFog, float *sunShafts, float *gpuSmoke, int *rtShadows, int *rtLights, int *rtReflections, int *rtSmoke,
	float *beamGlow, float *shockWave, float *embers,
	float *clouds, float *groundMist, float *snowfall, float *skyLight, float *smokeShadows, float *snowCover, float *snowTracks, float *rockMantle, int *rtRock );

}	// namespace Engine

#endif	// ENGINE_RENDEREFFECTLIST_H
