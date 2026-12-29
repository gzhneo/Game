/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// x3daudio.h -- the part of the X3DAudio interface the game uses (the output matrix of a positioned
// sound), for the builds without Windows. Declarations follow the public documentation; the members the
// implementation does not read are left out. See X3DAudio.cpp.
//
// As documented, the coordinate system is left-handed: the right hand side of a listener is
// OrientTop x OrientFront.

#pragma once

#ifndef GZH_COMPAT_X3DAUDIO_H
#define GZH_COMPAT_X3DAUDIO_H

#if defined(_WIN32)
#error "compat/x3daudio.h is for the builds without the Windows headers"
#endif

#include "Lib/GzhTypes.h"

#define X3DAUDIO_SPEED_OF_SOUND 343.5f
#define X3DAUDIO_CALCULATE_MATRIX 0x00000001
#define X3DAUDIO_HANDLE_BYTESIZE 20
typedef BYTE X3DAUDIO_HANDLE[X3DAUDIO_HANDLE_BYTESIZE];

typedef struct X3DAUDIO_VECTOR
{
	float x, y, z;
} X3DAUDIO_VECTOR;

typedef struct X3DAUDIO_DISTANCE_CURVE_POINT
{
	float Distance;
	float DSPSetting;
} X3DAUDIO_DISTANCE_CURVE_POINT;

typedef struct X3DAUDIO_DISTANCE_CURVE
{
	X3DAUDIO_DISTANCE_CURVE_POINT *pPoints;
	UINT32 PointCount;
} X3DAUDIO_DISTANCE_CURVE;

typedef struct X3DAUDIO_LISTENER
{
	X3DAUDIO_VECTOR OrientFront;
	X3DAUDIO_VECTOR OrientTop;
	X3DAUDIO_VECTOR Position;
	X3DAUDIO_VECTOR Velocity;
} X3DAUDIO_LISTENER;

typedef struct X3DAUDIO_EMITTER
{
	X3DAUDIO_VECTOR OrientFront;
	X3DAUDIO_VECTOR OrientTop;
	X3DAUDIO_VECTOR Position;
	X3DAUDIO_VECTOR Velocity;
	UINT32 ChannelCount;
	float ChannelRadius;
	float *pChannelAzimuths;
	X3DAUDIO_DISTANCE_CURVE *pVolumeCurve;
	float CurveDistanceScaler;
	float DopplerScaler;
} X3DAUDIO_EMITTER;

typedef struct X3DAUDIO_DSP_SETTINGS
{
	float *pMatrixCoefficients;
	UINT32 SrcChannelCount;
	UINT32 DstChannelCount;
	float EmitterToListenerDistance;
} X3DAUDIO_DSP_SETTINGS;

void X3DAudioInitialize(UINT32 speakerChannelMask, float speedOfSound, X3DAUDIO_HANDLE instance);
void X3DAudioCalculate(const X3DAUDIO_HANDLE instance, const X3DAUDIO_LISTENER *listener,
	const X3DAUDIO_EMITTER *emitter, UINT32 flags, X3DAUDIO_DSP_SETTINGS *settings);

#endif	// GZH_COMPAT_X3DAUDIO_H
