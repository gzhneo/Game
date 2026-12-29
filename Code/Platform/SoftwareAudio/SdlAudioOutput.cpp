/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlAudioOutput.cpp -- XAudio2Create: the software mixer on an SDL audio stream of the default playback
// device.
//
// SDL moves the stream to the new default device when that changes, and keeps asking for samples if the
// last device is gone, so the voices keep running. Without any audio driver the engine has no output:
// the mastering voice cannot be created, and the game runs silent, as on Windows without a device.

#include "SoftwareAudio.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <vector>

namespace
{

class SdlOutput final : public SoftwareAudio::Output
{
	public:
		SdlOutput() : m_initialized(SDL_InitSubSystem(SDL_INIT_AUDIO))
		{
			if (!m_initialized)
				std::fprintf(stderr, "Audio: no audio driver, the game is silent (%s)\n", SDL_GetError());
		}

		~SdlOutput() override
		{
			stop();
			if (m_initialized)
				SDL_QuitSubSystem(SDL_INIT_AUDIO);
		}

		bool defaultChannels(UINT32 &channels) override
		{
			SDL_AudioSpec spec = {};
			if (!m_initialized || !SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr))
				return false;
			channels = spec.channels > 0 ? static_cast<UINT32>(spec.channels) : 2;
			return true;
		}

		bool start(UINT32 channels, UINT32 sampleRate, Render render, void *context) override
		{
			if (!m_initialized || m_stream != nullptr)
				return false;
			m_render = render;
			m_context = context;
			m_channels = channels;
			m_buffer.resize(static_cast<size_t>(FRAMES) * channels);
			const SDL_AudioSpec spec = { SDL_AUDIO_F32, static_cast<int>(channels), static_cast<int>(sampleRate) };
			m_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &SdlOutput::feed, this);
			if (m_stream == nullptr || !SDL_ResumeAudioStreamDevice(m_stream))
			{
				std::fprintf(stderr, "Audio: no playback device, the game is silent (%s)\n", SDL_GetError());
				stop();
				return false;
			}
			std::fprintf(stderr, "Audio: SDL driver %s, %u channels, %u Hz\n", SDL_GetCurrentAudioDriver(),
				channels, sampleRate);
			return true;
		}

		void stop() override
		{
			// Waits for a running callback.
			if (m_stream != nullptr)
				SDL_DestroyAudioStream(m_stream);
			m_stream = nullptr;
		}

	private:
		static constexpr UINT32 FRAMES = 512;

		static void SDLCALL feed(void *userdata, SDL_AudioStream *stream, int additional, int)
		{
			SdlOutput &self = *static_cast<SdlOutput *>(userdata);
			const int frameBytes = static_cast<int>(self.m_channels * sizeof(float));
			while (additional > 0)
			{
				const int frames = SDL_min((additional + frameBytes - 1) / frameBytes, static_cast<int>(FRAMES));
				self.m_render(self.m_context, self.m_buffer.data(), static_cast<UINT32>(frames));
				if (!SDL_PutAudioStreamData(stream, self.m_buffer.data(), frames * frameBytes))
					return;
				additional -= frames * frameBytes;
			}
		}

		bool m_initialized;
		SDL_AudioStream *m_stream = nullptr;
		Render m_render = nullptr;
		void *m_context = nullptr;
		UINT32 m_channels = 0;
		std::vector<float> m_buffer;
};

}	// namespace

HRESULT XAudio2Create(IXAudio2 **engine, UINT32, UINT32)
{
	if (engine == nullptr)
		return E_INVALIDARG;
	*engine = SoftwareAudio::createEngine(std::make_unique<SdlOutput>());
	return S_OK;
}
