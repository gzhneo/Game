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

// RenderEffectList.cpp -- see RenderEffectList.h.

#include "Engine/RenderEffectList.h"

#include <cctype>
#include <cstdlib>
#include <cstring>

namespace Engine
{

bool parseRenderEffects( const char *list, unsigned int *flags, float *sharpen, int *msaa, unsigned int base, int *shadowMapSize,
	float *shadowTerrain, float *terrainDetail, float *terrainRock, float *bloom, float *heat, float *haze, float *lights,
	float *particleLight, float *terrainNormal, float *terrainTess, float *rockTess, float *shadowSoft, float *flatSnow,
	float *heightFog, float *sunShafts, float *gpuSmoke, int *rtShadows, int *rtLights, int *rtReflections, int *rtSmoke,
	float *beamGlow, float *shockWave, float *embers,
	float *clouds, float *groundMist, float *snowfall, float *skyLight, float *smokeShadows, float *snowCover, float *snowTracks, float *rockMantle, int *rtRock )
{
	if (list == nullptr || flags == nullptr)
		return false;
	// An entry prefixed with "-" removes an effect from the default base (e.g. "-colorgrade" against the
	// detail level's list). If at least one entry without "-" is present, the list applies completely and
	// base is ignored; "none" clears, "all" sets all.
	unsigned int absolute = 0;
	unsigned int removed = 0;
	bool hasAbsolute = false;
	bool ok = true;
	const char *p = list;
	while (*p)
	{
		while (*p == ',' || *p == '+' || *p == ' ' || *p == '\t')
			++p;
		if (*p == 0)
			break;
		char token[64];
		int n = 0;
		while (*p && *p != ',' && *p != '+' && *p != ' ' && *p != '\t')
		{
			if (n < static_cast<int>(sizeof(token)) - 1)
				token[n++] = static_cast<char>(std::tolower(static_cast<unsigned char>(*p)));
			++p;
		}
		token[n] = 0;
		char *name = token;
		const bool remove = (*name == '-');
		if (remove)
			++name;
		char *value = std::strchr(name, '=');
		if (value)
			*value++ = 0;

		unsigned int bit = 0;
		if (std::strcmp(name, "none") == 0 || std::strcmp(name, "off") == 0 || std::strcmp(name, "aus") == 0)
		{
			if (!remove)
			{
				hasAbsolute = true;
				absolute = 0;
			}
			continue;
		}
		else if (std::strcmp(name, "all") == 0 || std::strcmp(name, "alle") == 0)
			bit = 0x1F;
		else if (std::strcmp(name, "fxaa") == 0)
			bit = 1 << 0;
		else if (std::strcmp(name, "sharpen") == 0 || std::strcmp(name, "cas") == 0)
		{
			bit = 1 << 1;
			if (value && sharpen && !remove)
			{
				float s = static_cast<float>(std::atof(value));
				*sharpen = (s < 0.0f) ? 0.0f : ((s > 1.0f) ? 1.0f : s);
			}
		}
		else if (std::strcmp(name, "softparticles") == 0 || std::strcmp(name, "soft") == 0)
			bit = 1 << 2;
		else if (std::strcmp(name, "ssao") == 0)
			bit = 1 << 3;
		else if (std::strcmp(name, "colorgrade") == 0 || std::strcmp(name, "grade") == 0)
			bit = 1 << 4;
		else if (std::strcmp(name, "msaa") == 0 && value && msaa)
		{
			*msaa = std::atoi(value);
			continue;
		}
		// Sun shadows via shadow map, not included in "all".
		else if (std::strcmp(name, "shadowmap") == 0 || std::strcmp(name, "schatten") == 0)
		{
			bit = 1 << 5;
			if (value && shadowMapSize && !remove)
			{
				int s = std::atoi(value);
				*shadowMapSize = (s < 512) ? 512 : ((s > 8192) ? 8192 : s);
			}
		}
		// Share of the shadows the terrain casts onto the terrain (1 = full like the other shadows); only a
		// value, no bit of its own.
		else if (std::strcmp(name, "shadowterrain") == 0 || std::strcmp(name, "schattengelaende") == 0)
		{
			if (value && shadowTerrain && !remove)
			{
				float s = static_cast<float>(std::atof(value));
				*shadowTerrain = (s < 0.0f) ? 0.0f : ((s > 1.0f) ? 1.0f : s);
			}
			continue;
		}
		// Terrain detail layer from CC0 photo scans, not in "all". "detailboden" is a German alias (like
		// "schatten"); "=x" sets the strength.
		else if (std::strcmp(name, "terraindetail") == 0 || std::strcmp(name, "detailboden") == 0)
		{
			bit = 1 << 6;
			if (value && terrainDetail && !remove)
			{
				float s = static_cast<float>(std::atof(value));
				*terrainDetail = (s < 0.0f) ? 0.0f : ((s > 2.0f) ? 2.0f : s);
			}
		}
		// Triplanar rock layer on steep slopes, not in "all"; "berge" is a German alias, "=x" sets the
		// strength (0..1).
		else if (std::strcmp(name, "terrainrock") == 0 || std::strcmp(name, "berge") == 0)
		{
			bit = 1 << 7;
			if (value && terrainRock && !remove)
			{
				float s = static_cast<float>(std::atof(value));
				*terrainRock = (s < 0.0f) ? 0.0f : ((s > 1.0f) ? 1.0f : s);
			}
		}
		// Bloom, heat shimmer and distance haze, not in "all"; "hitze" and "dunst" are German aliases. "=x" sets
		// the strength (bloom and heat 0..2, haze 0..1).
		else if (std::strcmp(name, "bloom") == 0)
		{
			bit = 1 << 8;
			if (value && bloom && !remove)
			{
				float s = static_cast<float>(std::atof(value));
				*bloom = (s < 0.0f) ? 0.0f : ((s > 2.0f) ? 2.0f : s);
			}
		}
		else if (std::strcmp(name, "heat") == 0 || std::strcmp(name, "hitze") == 0)
		{
			bit = 1 << 9;
			if (value && heat && !remove)
			{
				float s = static_cast<float>(std::atof(value));
				*heat = (s < 0.0f) ? 0.0f : ((s > 2.0f) ? 2.0f : s);
			}
		}
		else if (std::strcmp(name, "haze") == 0 || std::strcmp(name, "dunst") == 0)
		{
			bit = 1 << 10;
			if (value && haze && !remove)
			{
				float s = static_cast<float>(std::atof(value));
				*haze = (s < 0.0f) ? 0.0f : ((s > 1.0f) ? 1.0f : s);
			}
		}
		// Per-pixel point lights from explosions, fire and muzzle flashes, not in "all"; "=x" is the strength (0..2).
		else if (std::strcmp(name, "lights") == 0 || std::strcmp(name, "dynlights") == 0 || std::strcmp(name, "lichter") == 0)
		{
			bit = 1 << 11;
			if (value && lights && !remove)
			{
				float s = static_cast<float>(std::atof(value));
				*lights = (s < 0.0f) ? 0.0f : ((s > 2.0f) ? 2.0f : s);
			}
		}
		// Particles on the GPU, not in "all": smoke and dust take the time of day and the dynamic lights
		// ("=x" strength 0..1); billboards stay above the terrain.
		else if (std::strcmp(name, "particlelight") == 0 || std::strcmp(name, "partikellicht") == 0)
		{
			bit = 1 << 12;
			if (value && particleLight && !remove)
			{
				float s = static_cast<float>(std::atof(value));
				*particleLight = (s < 0.0f) ? 0.0f : ((s > 1.0f) ? 1.0f : s);
			}
		}
		else if (std::strcmp(name, "particleground") == 0 || std::strcmp(name, "partikelboden") == 0)
			bit = 1 << 13;
		// Relief of the terrain textures (normal maps and gloss next to them), not in "all"; "relief" is a German
		// alias, "=x" sets the strength (0..2).
		else if (std::strcmp(name, "terrainnormal") == 0 || std::strcmp(name, "relief") == 0)
		{
			bit = 1 << 14;
			if (value && terrainNormal && !remove)
			{
				float s = static_cast<float>(std::atof(value));
				*terrainNormal = (s < 0.0f) ? 0.0f : ((s > 2.0f) ? 2.0f : s);
			}
		}
		// Terrain tessellation with displacement from the heights of the terrain textures, not in "all";
		// "=x" sets the displacement strength (0..2; 0 tessellates without displacement, for comparisons).
		else if (std::strcmp(name, "terraintess") == 0 || std::strcmp(name, "tessellation") == 0)
		{
			bit = 1 << 15;
			if (value && terrainTess && !remove)
			{
				float s = static_cast<float>(std::atof(value));
				*terrainTess = (s < 0.0f) ? 0.0f : ((s > 2.0f) ? 2.0f : s);
			}
		}
		// Rock slopes in the tessellation (needs terraintess and terrainrock), not in "all"; "felstess" is a German
		// alias, "=x" sets the strength (0..2).
		else if (std::strcmp(name, "rocktess") == 0 || std::strcmp(name, "felstess") == 0)
		{
			bit = 1 << 16;
			if (value && rockTess && !remove)
			{
				float s = static_cast<float>(std::atof(value));
				*rockTess = (s < 0.0f) ? 0.0f : ((s > 2.0f) ? 2.0f : s);
			}
		}
		// Alpha test as coverage with multisampling (cut-out edges smoothed like geometry), not in "all"; without
		// multisampling it does nothing.
		else if (std::strcmp(name, "alphacoverage") == 0 || std::strcmp(name, "a2c") == 0)
			bit = 1 << 17;
		// Sun shadows (with shadowmap), not in "all": penumbra by the distance to the caster ("=x" light size 0..2),
		// contact shadows from short screen space rays.
		else if (std::strcmp(name, "softshadows") == 0 || std::strcmp(name, "weicheschatten") == 0)
		{
			bit = 1 << 18;
			if (value && shadowSoft && !remove)
			{
				float s = static_cast<float>(std::atof(value));
				*shadowSoft = (s < 0.0f) ? 0.0f : ((s > 2.0f) ? 2.0f : s);
			}
		}
		else if (std::strcmp(name, "contactshadows") == 0 || std::strcmp(name, "kontaktschatten") == 0)
			bit = 1 << 19;
		// Two shadow cascades (near map plus a far map over twice the range), not in "all".
		else if (std::strcmp(name, "shadowcascades") == 0 || std::strcmp(name, "schattenkaskaden") == 0)
			bit = 1 << 20;
		// Depth and color effects with multisampling (resolved depth), not in "all". They are on with multisampling anyway;
		// "-msaadepth" switches them off explicitly (bit 28).
		else if (std::strcmp(name, "msaadepth") == 0 || std::strcmp(name, "msaatiefe") == 0)
			bit = 1 << 21;
		// Values above 1 in the 3D scene and a tone curve into 8 bits, not in "all".
		else if (std::strcmp(name, "hdr") == 0)
			bit = 1 << 22;
		// Dithering against banding, water reflection, horizon based ambient occlusion; none of them in "all".
		else if (std::strcmp(name, "deband") == 0 || std::strcmp(name, "entbaenderung") == 0)
			bit = 1 << 23;
		else if (std::strcmp(name, "waterssr") == 0 || std::strcmp(name, "wasserspiegelung") == 0)
			bit = 1 << 24;
		else if (std::strcmp(name, "gtao") == 0)
			bit = 1 << 25;
		// Temporal anti-aliasing (replaces fxaa), not in "all".
		else if (std::strcmp(name, "taa") == 0)
			bit = 1 << 26;
		// Terrain light per pixel instead of per vertex, not in "all"; "bodenlicht" is a German alias.
		else if (std::strcmp(name, "terrainlight") == 0 || std::strcmp(name, "bodenlicht") == 0)
			bit = 1 << 27;
		// Snow on flat ground of winter maps (needs terrainrock), not in "all"; "schneeflach" is a German alias, "=x"
		// sets the share of snow (0..1).
		else if (std::strcmp(name, "flatsnow") == 0 || std::strcmp(name, "schneeflach") == 0)
		{
			bit = 1 << 29;
			if (value && flatSnow && !remove)
			{
				float s = static_cast<float>(std::atof(value));
				*flatSnow = (s < 0.0f) ? 0.0f : ((s > 1.0f) ? 1.0f : s);
			}
		}
		// Models lit per pixel instead of per vertex, not in "all"; "modelllicht" is a German alias.
		else if (std::strcmp(name, "modellight") == 0 || std::strcmp(name, "modelllicht") == 0)
			bit = 1 << 30;
		// Atmosphere (needs shadowmap), not in "all": height fog and sun shafts share bit 31, each with its own strength
		// (0..2, 1 without a value); "-heightfog" sets the fog strength to 0 and keeps the bit for the shafts.
		else if (std::strcmp(name, "heightfog") == 0 || std::strcmp(name, "hoehennebel") == 0 ||
				 std::strcmp(name, "sunshafts") == 0 || std::strcmp(name, "lichtstrahlen") == 0)
		{
			const bool fog = (name[0] == 'h');
			float *strength = fog ? heightFog : sunShafts;
			float s = value ? static_cast<float>(std::atof(value)) : 1.0f;
			s = (s < 0.0f) ? 0.0f : ((s > 2.0f) ? 2.0f : s);
			if (strength)
				*strength = remove ? 0.0f : s;
			if (remove)
				continue;
			bit = 1u << 31;
		}
		// Denser smoke and dust: the vertex shader draws several smaller quads per smoke particle. No bit, only the
		// density (0..2, 1 without a value); "gpurauch" is a German alias.
		else if (std::strcmp(name, "gpusmoke") == 0 || std::strcmp(name, "gpurauch") == 0)
		{
			float s = value ? static_cast<float>(std::atof(value)) : 1.0f;
			s = (s < 0.0f) ? 0.0f : ((s > 2.0f) ? 2.0f : s);
			if (gpuSmoke)
				*gpuSmoke = remove ? 0.0f : s;
			continue;
		}
		// Rock mantle: a mesh of ledges and blocks over the steep terrain (needs terrainrock). No bit, only the strength
		// of its shape (0..2, 1 without a value); "felsmantel" is a German alias.
		else if (std::strcmp(name, "rockmantle") == 0 || std::strcmp(name, "felsmantel") == 0)
		{
			float s = value ? static_cast<float>(std::atof(value)) : 1.0f;
			s = (s < 0.0f) ? 0.0f : ((s > 2.0f) ? 2.0f : s);
			if (rockMantle)
				*rockMantle = remove ? 0.0f : s;
			continue;
		}
		// Ray traced sun shadows of rigid casters (needs shadowmap and a device with ray tracing). No bit, only the
		// number of rays per pixel (1..8, 1 without a value).
		else if (std::strcmp(name, "rtshadows") == 0)
		{
			int rays = value ? std::atoi(value) : 1;
			rays = (rays < 0) ? 0 : ((rays > 8) ? 8 : rays);
			if (rtShadows)
				*rtShadows = remove ? 0 : rays;
			continue;
		}
		// Ray traced shadows of the strongest dynamic lights (needs lights and a device with ray tracing). No bit, only
		// the number of lights (1..32, 8 without a value).
		else if (std::strcmp(name, "rtlights") == 0 || std::strcmp(name, "lightshadows") == 0)
		{
			int count = value ? std::atoi(value) : 8;
			count = (count < 0) ? 0 : ((count > 32) ? 32 : count);
			if (rtLights)
				*rtLights = remove ? 0 : count;
			continue;
		}
		// Smoke and dust in ray traced sun shadows (needs shadowmap, particlelight and a device with ray tracing). No bit,
		// only on or off.
		else if (std::strcmp(name, "rtsmoke") == 0)
		{
			const int on = (!value || std::atoi(value) > 0) ? 1 : 0;
			if (rtSmoke)
				*rtSmoke = remove ? 0 : on;
			continue;
		}
		// Weapon effects: hot core and halo of laser beams, distortion ring of large explosions, glow of fresh scorch marks.
		// No bits, only the strengths (0..2, 1 without a value).
		else if (std::strcmp(name, "beamglow") == 0 || std::strcmp(name, "shockwave") == 0 || std::strcmp(name, "embers") == 0)
		{
			float *strength = (name[0] == 'b') ? beamGlow : ((name[0] == 's') ? shockWave : embers);
			float s = value ? static_cast<float>(std::atof(value)) : 1.0f;
			s = (s < 0.0f) ? 0.0f : ((s > 2.0f) ? 2.0f : s);
			if (strength)
				*strength = remove ? 0.0f : s;
			continue;
		}
		// Ray traced reflections on water (needs shadowmap, a device with ray tracing and water quality 2). No bit, on or off.
		else if (std::strcmp(name, "rtreflections") == 0)
		{
			if (rtReflections)
				*rtReflections = (remove || (value && std::atoi(value) == 0)) ? 0 : 1;
			continue;
		}
		// Ray traced light of the rock mantle: sun, sky and light from the ground (needs rockmantle and rtshadows). No bit,
		// only the number of hemisphere rays per pixel (1..4, 2 without a value).
		else if (std::strcmp(name, "rtrock") == 0)
		{
			int rays = value ? std::atoi(value) : 2;
			rays = (rays < 0) ? 0 : ((rays > 4) ? 4 : rays);
			if (rtRock)
				*rtRock = remove ? 0 : rays;
			continue;
		}
		// Ray traced sky light with color bleeding (needs rtshadows). No bit, only the strength (0..2, 1 without a value).
		else if (std::strcmp(name, "skylight") == 0)
		{
			float s = value ? static_cast<float>(std::atof(value)) : 1.0f;
			s = (s < 0.0f) ? 0.0f : ((s > 2.0f) ? 2.0f : s);
			if (skyLight)
				*skyLight = remove ? 0.0f : s;
			continue;
		}
		// Smoke casts and receives sun shadows (needs shadowmap); lying snow; ruts of vehicles in snow. No bits, only the strengths (0..2, 1 without a value).
		else if (std::strcmp(name, "smokeshadows") == 0 || std::strcmp(name, "snowcover") == 0 || std::strcmp(name, "snowtracks") == 0)
		{
			float s = value ? static_cast<float>(std::atof(value)) : 1.0f;
			s = (s < 0.0f) ? 0.0f : ((s > 2.0f) ? 2.0f : s);
			float *strength = (name[1] == 'm') ? smokeShadows : ((name[4] == 'c') ? snowCover : snowTracks);
			if (strength)
				*strength = remove ? 0.0f : s;
			continue;
		}
		// Cloud field, ground mist (both need shadowmap) and falling snow. No bits, only the strengths (0..2, 1 without a value).
		else if (std::strcmp(name, "clouds") == 0 || std::strcmp(name, "groundmist") == 0 || std::strcmp(name, "snowfall") == 0)
		{
			float *strength = (name[0] == 'c') ? clouds : ((name[0] == 'g') ? groundMist : snowfall);
			float s = value ? static_cast<float>(std::atof(value)) : 1.0f;
			s = (s < 0.0f) ? 0.0f : ((s > 2.0f) ? 2.0f : s);
			if (strength)
				*strength = remove ? 0.0f : s;
			continue;
		}
		else
		{
			ok = false;
			continue;
		}
		if (remove)
			removed |= bit;
		else
		{
			hasAbsolute = true;
			absolute |= bit;
		}
	}
	*flags = (hasAbsolute ? absolute : base) & ~removed;
	if (removed & (1u << 21))
		*flags |= 1u << 28;
	return ok;
}

}	// namespace Engine
