/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
**	Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// cloudfield.h -- the cloud field over the map and the smoothed ground height of the ground mist: everything that needs
// no device. The shaders read both through Data/Shaders/sm4/cloudfield.hlsli and atmosphere.ps.hlsl.
//
// The field is two layers of the same tiling noise at different scale and drift, so that no repetition shows. A point is
// shaded by what lies above it toward the sun: it is moved along the sun's direction up to the height of the clouds and
// the noise is read there.

#ifndef CLOUDFIELD_H
#define CLOUDFIELD_H

enum { CLOUD_NOISE_SIZE = 256 };

/// Tiling noise, CLOUD_NOISE_SIZE squared, one byte per texel. The values are evenly distributed (every byte value occurs
/// equally often), so a threshold in the shader gives a known share of cloud. The same bytes on every machine.
void Cloud_Noise(unsigned char* texels);

/// Constants of the field as the shaders take them (cloudfield.hlsli). strength 0 switches the field off in every shader.
struct CloudFieldConstants
{
	float	sun[4];		///< xy horizontal way toward the sun per unit of height, z height of the clouds (world), w strength (0..1)
	float	shape[4];	///< x, y 1/period of the two layers (world), z noise value where cloud begins, w 1/width of the transition
	float	drift[4];	///< xy offset of the first layer, zw of the second (noise uv, 0..1)
	float	color[4];	///< rgb factor on the light under full cloud
};

/// setting is the strength of the effect (0..2, 1 = tuned default), milliseconds the scene clock, shadow_color the factor the sun
/// shadows darken with.
void Cloud_Field_Constants(const float (&to_sun)[3], float setting, unsigned milliseconds, const float (&shadow_color)[3],
	CloudFieldConstants& out);

/// Cover 0..1 from the two noise values, as the shaders compute it.
float Cloud_Cover(const CloudFieldConstants& c, float first, float second);

/// Smoothed ground height for the ground mist: means over blocks of GROUND_BLOCK x GROUND_BLOCK grid points, then smoothed
/// with the neighbors. out holds Ground_Blocks(width) * Ground_Blocks(height) values.
enum { GROUND_BLOCK = 4 };
int Ground_Blocks(int points);
void Ground_Smooth(const unsigned char* heights, int width, int height, float height_scale, float* out);

#endif // CLOUDFIELD_H
