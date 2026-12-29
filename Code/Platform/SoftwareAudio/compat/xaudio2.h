/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// xaudio2.h -- the part of the XAudio2 interface the game uses, for the builds without Windows. The
// sound manager and the video player keep one source for both platforms; here their calls end in the
// software mixer (SoftwareAudio.h), which mixes into an SDL audio stream.
//
// Declarations follow the public documentation of XAudio2. Only the names and members the game uses are
// declared; binary compatibility with the Windows library is neither needed nor given.

#pragma once

#ifndef GZH_COMPAT_XAUDIO2_H
#define GZH_COMPAT_XAUDIO2_H

#if defined(_WIN32)
#error "compat/xaudio2.h is for the builds without the Windows headers"
#endif

#include <atomic>

#include "Lib/GzhTypes.h"

#define STDMETHODCALLTYPE
typedef float FLOAT32;

// COM is not there; the sound manager initializes it before it creates the engine.
#define COINIT_MULTITHREADED 0x0
inline HRESULT CoInitializeEx(void *, DWORD) { return S_OK; }
inline void CoUninitialize() {}

// The atomic counter of the sound manager (std::atomic on this platform).
inline LONG InterlockedIncrement(std::atomic<LONG> *value) { return ++*value; }

#define WAVE_FORMAT_PCM 0x0001
#define WAVE_FORMAT_IEEE_FLOAT 0x0003

typedef struct tWAVEFORMATEX
{
	WORD wFormatTag;
	WORD nChannels;
	DWORD nSamplesPerSec;
	DWORD nAvgBytesPerSec;
	WORD nBlockAlign;
	WORD wBitsPerSample;
	WORD cbSize;
} WAVEFORMATEX;

#define XAUDIO2_E_INVALID_CALL ((HRESULT)0x88960001L)
#define XAUDIO2_E_DEVICE_INVALIDATED ((HRESULT)0x88960004L)

#define XAUDIO2_COMMIT_NOW 0
#define XAUDIO2_DEFAULT_PROCESSOR 0x00000001
#define XAUDIO2_DEFAULT_CHANNELS 0
#define XAUDIO2_DEFAULT_SAMPLERATE 0
#define XAUDIO2_DEFAULT_FREQ_RATIO 2.0f
#define XAUDIO2_MIN_FREQ_RATIO (1.0f / 1024.0f)
#define XAUDIO2_MAX_AUDIO_CHANNELS 64
#define XAUDIO2_MAX_QUEUED_BUFFERS 64
#define XAUDIO2_END_OF_STREAM 0x0040
#define XAUDIO2_LOOP_INFINITE 255
#define XAUDIO2_VOICE_NOSAMPLESPLAYED 0x0100

#define SPEAKER_FRONT_LEFT 0x1
#define SPEAKER_FRONT_RIGHT 0x2
#define SPEAKER_FRONT_CENTER 0x4
#define SPEAKER_LOW_FREQUENCY 0x8
#define SPEAKER_BACK_LEFT 0x10
#define SPEAKER_BACK_RIGHT 0x20
#define SPEAKER_FRONT_LEFT_OF_CENTER 0x40
#define SPEAKER_FRONT_RIGHT_OF_CENTER 0x80
#define SPEAKER_BACK_CENTER 0x100
#define SPEAKER_SIDE_LEFT 0x200
#define SPEAKER_SIDE_RIGHT 0x400
#define SPEAKER_STEREO (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT)

typedef struct XAUDIO2_BUFFER
{
	UINT32 Flags;
	UINT32 AudioBytes;
	const BYTE *pAudioData;
	UINT32 PlayBegin;
	UINT32 PlayLength;
	UINT32 LoopBegin;
	UINT32 LoopLength;
	UINT32 LoopCount;
	void *pContext;
} XAUDIO2_BUFFER;

struct XAUDIO2_BUFFER_WMA;
struct XAUDIO2_EFFECT_CHAIN;

typedef struct XAUDIO2_VOICE_STATE
{
	void *pCurrentBufferContext;
	UINT32 BuffersQueued;
	UINT64 SamplesPlayed;
} XAUDIO2_VOICE_STATE;

typedef struct XAUDIO2_VOICE_DETAILS
{
	UINT32 CreationFlags;
	UINT32 ActiveFlags;
	UINT32 InputChannels;
	UINT32 InputSampleRate;
} XAUDIO2_VOICE_DETAILS;

class IXAudio2Voice;

typedef struct XAUDIO2_SEND_DESCRIPTOR
{
	UINT32 Flags;
	IXAudio2Voice *pOutputVoice;
} XAUDIO2_SEND_DESCRIPTOR;

typedef struct XAUDIO2_VOICE_SENDS
{
	UINT32 SendCount;
	XAUDIO2_SEND_DESCRIPTOR *pSends;
} XAUDIO2_VOICE_SENDS;

// Called on the audio thread. After DestroyVoice has returned, no call for that voice follows.
class IXAudio2VoiceCallback
{
	public:
		virtual void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32 bytesRequired) = 0;
		virtual void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() = 0;
		virtual void STDMETHODCALLTYPE OnStreamEnd() = 0;
		virtual void STDMETHODCALLTYPE OnBufferStart(void *context) = 0;
		virtual void STDMETHODCALLTYPE OnBufferEnd(void *context) = 0;
		virtual void STDMETHODCALLTYPE OnLoopEnd(void *context) = 0;
		virtual void STDMETHODCALLTYPE OnVoiceError(void *context, HRESULT error) = 0;
};

class IXAudio2Voice
{
	public:
		virtual void STDMETHODCALLTYPE GetVoiceDetails(XAUDIO2_VOICE_DETAILS *details) = 0;
		virtual HRESULT STDMETHODCALLTYPE SetVolume(float volume, UINT32 operationSet = XAUDIO2_COMMIT_NOW) = 0;
		virtual HRESULT STDMETHODCALLTYPE SetOutputMatrix(IXAudio2Voice *destination, UINT32 sourceChannels,
			UINT32 destinationChannels, const float *levels, UINT32 operationSet = XAUDIO2_COMMIT_NOW) = 0;
		virtual void STDMETHODCALLTYPE GetOutputMatrix(IXAudio2Voice *destination, UINT32 sourceChannels,
			UINT32 destinationChannels, float *levels) = 0;
		virtual void STDMETHODCALLTYPE DestroyVoice() = 0;

	protected:
		~IXAudio2Voice() = default;
};

class IXAudio2SourceVoice : public IXAudio2Voice
{
	public:
		virtual HRESULT STDMETHODCALLTYPE Start(UINT32 flags = 0, UINT32 operationSet = XAUDIO2_COMMIT_NOW) = 0;
		virtual HRESULT STDMETHODCALLTYPE Stop(UINT32 flags = 0, UINT32 operationSet = XAUDIO2_COMMIT_NOW) = 0;
		virtual HRESULT STDMETHODCALLTYPE SubmitSourceBuffer(const XAUDIO2_BUFFER *buffer,
			const XAUDIO2_BUFFER_WMA *wma = nullptr) = 0;
		virtual HRESULT STDMETHODCALLTYPE FlushSourceBuffers() = 0;
		virtual void STDMETHODCALLTYPE GetState(XAUDIO2_VOICE_STATE *state, UINT32 flags = 0) = 0;
		virtual HRESULT STDMETHODCALLTYPE SetFrequencyRatio(float ratio, UINT32 operationSet = XAUDIO2_COMMIT_NOW) = 0;

	protected:
		~IXAudio2SourceVoice() = default;
};

class IXAudio2SubmixVoice : public IXAudio2Voice
{
	protected:
		~IXAudio2SubmixVoice() = default;
};

class IXAudio2MasteringVoice : public IXAudio2Voice
{
	public:
		virtual HRESULT STDMETHODCALLTYPE GetChannelMask(DWORD *channelMask) = 0;

	protected:
		~IXAudio2MasteringVoice() = default;
};

class IXAudio2
{
	public:
		virtual HRESULT STDMETHODCALLTYPE CreateSourceVoice(IXAudio2SourceVoice **voice, const WAVEFORMATEX *format,
			UINT32 flags = 0, float maxFrequencyRatio = XAUDIO2_DEFAULT_FREQ_RATIO,
			IXAudio2VoiceCallback *callback = nullptr, const XAUDIO2_VOICE_SENDS *sends = nullptr,
			const XAUDIO2_EFFECT_CHAIN *effects = nullptr) = 0;
		virtual HRESULT STDMETHODCALLTYPE CreateSubmixVoice(IXAudio2SubmixVoice **voice, UINT32 inputChannels,
			UINT32 inputSampleRate, UINT32 flags = 0, UINT32 processingStage = 0,
			const XAUDIO2_VOICE_SENDS *sends = nullptr, const XAUDIO2_EFFECT_CHAIN *effects = nullptr) = 0;
		virtual HRESULT STDMETHODCALLTYPE CreateMasteringVoice(IXAudio2MasteringVoice **voice,
			UINT32 inputChannels = XAUDIO2_DEFAULT_CHANNELS, UINT32 inputSampleRate = XAUDIO2_DEFAULT_SAMPLERATE) = 0;
		virtual ULONG STDMETHODCALLTYPE Release() = 0;

	protected:
		~IXAudio2() = default;
};

// Creates the engine that mixes into the default playback device of SDL (SdlAudioOutput.cpp). A
// computer without one gets an engine as well; creating its mastering voice then fails.
HRESULT XAudio2Create(IXAudio2 **engine, UINT32 flags = 0, UINT32 processor = XAUDIO2_DEFAULT_PROCESSOR);

#endif	// GZH_COMPAT_XAUDIO2_H
