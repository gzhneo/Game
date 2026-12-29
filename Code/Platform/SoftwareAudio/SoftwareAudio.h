/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SoftwareAudio.h -- the software mixer behind compat/xaudio2.h: source voices, submixes and a mastering
// voice in 32 bit float, mixed in blocks of 10 ms on the thread that asks for samples (the audio thread
// of the output, or a test).
//
// Rate conversion is linear interpolation between neighbouring samples: the game's sounds are mostly
// 22050 and 44100 Hz played at the output rate or close to it, and it is what the XAudio2 implementation
// of Wine does with the same input. Changes of a volume or of an output matrix are spread over one block,
// so that they do not click.

#pragma once

#ifndef SOFTWAREAUDIO_SOFTWAREAUDIO_H
#define SOFTWAREAUDIO_SOFTWAREAUDIO_H

#include <xaudio2.h>

#include <memory>

namespace SoftwareAudio
{

// Where the mix goes. render() of the engine is called by the output on a thread of its own.
class Output
{
	public:
		using Render = void (*)(void *context, float *samples, UINT32 frames);

		virtual ~Output() = default;
		// Channels of the default device; false if there is none.
		virtual bool defaultChannels(UINT32 &channels) = 0;
		// Opens the device and asks for interleaved float samples from now on; false if that fails.
		virtual bool start(UINT32 channels, UINT32 sampleRate, Render render, void *context) = 0;
		// No render call is running or follows once this has returned.
		virtual void stop() = 0;
};

// An engine that mixes into the given output. Without an output nothing asks for samples: the caller
// does it with render().
IXAudio2 *createEngine(std::unique_ptr<Output> output);

// Mixes the next frames (interleaved, channels of the mastering voice) and calls the voice callbacks
// that are due. Without a mastering voice nothing is written.
void render(IXAudio2 *engine, float *samples, UINT32 frames);

}	// namespace SoftwareAudio

#endif	// SOFTWAREAUDIO_SOFTWAREAUDIO_H
