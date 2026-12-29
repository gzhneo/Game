/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// X3DAudio.cpp -- the output matrix of a positioned sound (compat/x3daudio.h).
//
// The speakers stand on a circle around the listener. A sound is shared between the two speakers next to
// its direction, linearly by angle, so the gains always add up to one; the direction is that in the
// listener's horizontal plane, the elevation does not count. A sound at the listener or straight above or
// below goes to all speakers alike. The low frequency channel gets nothing. This is the behaviour of
// X3DAudio for a point source without cones, inner radius and Doppler, which is what the game asks for.

#include <x3daudio.h>
#include <xaudio2.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{

constexpr float PI = 3.14159265358979f;
constexpr UINT32 MAX_SPEAKERS = 11;

struct Speaker
{
	UINT32 channel;		// position of its bit among the set bits of the mask
	float azimuth;		// radians, positive to the right, 0 straight ahead
};

struct Layout
{
	UINT32 channels = 0;				// channels of the output, the low frequency one included
	UINT32 count = 0;					// speakers that take part in the panning
	Speaker speaker[MAX_SPEAKERS] = {};	// sorted by azimuth
};

Layout layoutOf(UINT32 mask)
{
	// Front left and right stand wider apart if there is no speaker beside or behind them and no center.
	const bool frontPairOnly = (mask & ~static_cast<UINT32>(SPEAKER_LOW_FREQUENCY)) == SPEAKER_STEREO;
	const float front = frontPairOnly ? 90.0f : 45.0f;

	const struct { UINT32 bit; float degrees; } table[] = {
		{ SPEAKER_FRONT_LEFT, -front }, { SPEAKER_FRONT_RIGHT, front }, { SPEAKER_FRONT_CENTER, 0.0f },
		{ SPEAKER_LOW_FREQUENCY, 0.0f }, { SPEAKER_BACK_LEFT, -135.0f }, { SPEAKER_BACK_RIGHT, 135.0f },
		{ SPEAKER_FRONT_LEFT_OF_CENTER, -22.5f }, { SPEAKER_FRONT_RIGHT_OF_CENTER, 22.5f },
		{ SPEAKER_BACK_CENTER, 180.0f }, { SPEAKER_SIDE_LEFT, -90.0f }, { SPEAKER_SIDE_RIGHT, 90.0f } };

	// The table is in the order of the mask bits, so are the channels of the output.
	Layout layout;
	for (const auto &entry : table)
	{
		if (!(mask & entry.bit))
			continue;
		if (entry.bit != SPEAKER_LOW_FREQUENCY)
			layout.speaker[layout.count++] = { layout.channels, entry.degrees * PI / 180.0f };
		++layout.channels;
	}
	std::sort(layout.speaker, layout.speaker + layout.count,
		[](const Speaker &a, const Speaker &b) { return a.azimuth < b.azimuth; });
	return layout;
}

float dot(const X3DAUDIO_VECTOR &a, const X3DAUDIO_VECTOR &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// Gain of the volume curve at a distance; without a curve the inverse distance law beyond one unit.
float curveGain(const X3DAUDIO_DISTANCE_CURVE *curve, float distance)
{
	if (curve == nullptr || curve->pPoints == nullptr || curve->PointCount == 0)
		return 1.0f / std::max(distance, 1.0f);
	const X3DAUDIO_DISTANCE_CURVE_POINT *points = curve->pPoints;
	if (distance <= points[0].Distance)
		return points[0].DSPSetting;
	for (UINT32 i = 1; i < curve->PointCount; ++i)
	{
		if (distance <= points[i].Distance)
		{
			const float span = points[i].Distance - points[i - 1].Distance;
			const float t = span > 0.0f ? (distance - points[i - 1].Distance) / span : 1.0f;
			return points[i - 1].DSPSetting + t * (points[i].DSPSetting - points[i - 1].DSPSetting);
		}
	}
	return points[curve->PointCount - 1].DSPSetting;
}

}	// namespace

void X3DAudioInitialize(UINT32 speakerChannelMask, float, X3DAUDIO_HANDLE instance)
{
	std::memset(instance, 0, X3DAUDIO_HANDLE_BYTESIZE);
	std::memcpy(instance, &speakerChannelMask, sizeof(speakerChannelMask));
}

void X3DAudioCalculate(const X3DAUDIO_HANDLE instance, const X3DAUDIO_LISTENER *listener,
	const X3DAUDIO_EMITTER *emitter, UINT32 flags, X3DAUDIO_DSP_SETTINGS *settings)
{
	if (instance == nullptr || listener == nullptr || emitter == nullptr || settings == nullptr
		|| !(flags & X3DAUDIO_CALCULATE_MATRIX) || settings->pMatrixCoefficients == nullptr)
		return;

	UINT32 mask = 0;
	std::memcpy(&mask, instance, sizeof(mask));
	const Layout layout = layoutOf(mask);

	const UINT32 sources = settings->SrcChannelCount;
	const UINT32 destinations = settings->DstChannelCount;
	float *matrix = settings->pMatrixCoefficients;
	std::fill(matrix, matrix + static_cast<size_t>(sources) * destinations, 0.0f);

	const X3DAUDIO_VECTOR relative = { emitter->Position.x - listener->Position.x,
		emitter->Position.y - listener->Position.y, emitter->Position.z - listener->Position.z };
	const float distance = std::sqrt(dot(relative, relative));
	settings->EmitterToListenerDistance = distance;

	// Left-handed: right = top x front.
	const X3DAUDIO_VECTOR &f = listener->OrientFront;
	const X3DAUDIO_VECTOR &t = listener->OrientTop;
	const X3DAUDIO_VECTOR right = { t.y * f.z - t.z * f.y, t.z * f.x - t.x * f.z, t.x * f.y - t.y * f.x };
	const float ahead = dot(relative, f);
	const float aside = dot(relative, right);

	const float scaler = emitter->CurveDistanceScaler > 0.0f ? emitter->CurveDistanceScaler : 1.0f;
	const float gain = curveGain(emitter->pVolumeCurve, distance / scaler);

	float perSpeaker[MAX_SPEAKERS] = {};	// indexed like layout.speaker
	if (layout.count == 0)
		return;
	if (std::sqrt(ahead * ahead + aside * aside) <= 1.0e-6f * std::max(distance, 1.0f))
	{
		for (UINT32 i = 0; i < layout.count; ++i)
			perSpeaker[i] = 1.0f / static_cast<float>(layout.count);
	}
	else if (layout.count == 1)
	{
		perSpeaker[0] = 1.0f;
	}
	else
	{
		const float azimuth = std::atan2(aside, ahead);
		// The pair around the direction; the last and the first speaker meet behind the listener.
		UINT32 upper = 0;
		while (upper < layout.count && layout.speaker[upper].azimuth < azimuth)
			++upper;
		const UINT32 lower = (upper + layout.count - 1) % layout.count;
		upper %= layout.count;
		float span = layout.speaker[upper].azimuth - layout.speaker[lower].azimuth;
		float offset = azimuth - layout.speaker[lower].azimuth;
		if (span <= 0.0f)
			span += 2.0f * PI;
		if (offset < 0.0f)
			offset += 2.0f * PI;
		const float share = std::min(offset / span, 1.0f);
		perSpeaker[lower] += 1.0f - share;
		perSpeaker[upper] += share;
	}

	for (UINT32 i = 0; i < layout.count; ++i)
	{
		const UINT32 channel = layout.speaker[i].channel;
		if (channel >= destinations)
			continue;
		for (UINT32 s = 0; s < sources; ++s)
			matrix[channel * sources + s] = perSpeaker[i] * gain;
	}
}
