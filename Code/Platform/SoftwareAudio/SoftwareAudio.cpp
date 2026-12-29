/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SoftwareAudio.cpp -- see SoftwareAudio.h.
//
// One mutex guards the engine and its voices. The audio thread holds it while it mixes a block and calls
// the voice callbacks, so DestroyVoice on another thread returns only when the voice is no longer in use.
// The mutex is recursive: a callback may call into the voices. Mixing and the callbacks do not allocate;
// voices and their buffers are set up by the calls of the game. The mutex is never held while the output
// is started or stopped, which takes a lock of its own.

#include "SoftwareAudio.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

namespace SoftwareAudio
{
namespace
{

constexpr UINT32 MAX_CHANNELS = 8;
constexpr UINT32 MIN_SAMPLE_RATE = 1000;
constexpr UINT32 MAX_SAMPLE_RATE = 200000;

class Engine;

// SPEAKER_* masks of the usual channel counts, in the channel order of SDL and Windows.
DWORD channelMaskFor(UINT32 channels)
{
	static const DWORD masks[MAX_CHANNELS + 1] = { 0,
		SPEAKER_FRONT_CENTER,
		SPEAKER_STEREO,
		SPEAKER_STEREO | SPEAKER_LOW_FREQUENCY,
		SPEAKER_STEREO | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT,
		SPEAKER_STEREO | SPEAKER_LOW_FREQUENCY | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT,
		SPEAKER_STEREO | SPEAKER_FRONT_CENTER | SPEAKER_LOW_FREQUENCY | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT,
		SPEAKER_STEREO | SPEAKER_FRONT_CENTER | SPEAKER_LOW_FREQUENCY | SPEAKER_BACK_CENTER
			| SPEAKER_SIDE_LEFT | SPEAKER_SIDE_RIGHT,
		SPEAKER_STEREO | SPEAKER_FRONT_CENTER | SPEAKER_LOW_FREQUENCY | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT
			| SPEAKER_SIDE_LEFT | SPEAKER_SIDE_RIGHT };
	return channels <= MAX_CHANNELS ? masks[channels] : 0;
}

// The matrix of a send that was not given one; levels[destination * sources + source].
void defaultMatrix(UINT32 sources, UINT32 destinations, float *levels)
{
	std::fill(levels, levels + static_cast<size_t>(sources) * destinations, 0.0f);
	if (destinations == 1)
	{
		for (UINT32 s = 0; s < sources; ++s)
			levels[s] = 1.0f / static_cast<float>(sources);
	}
	else if (sources == 1)
	{
		levels[0] = 1.0f;
		levels[1] = 1.0f;
	}
	else if (sources <= destinations)
	{
		// Every channel goes to the same speaker of the wider layout, or keeps its place if that is missing.
		const DWORD from = channelMaskFor(sources);
		const DWORD to = channelMaskFor(destinations);
		UINT32 s = 0;
		for (DWORD bit = 1; bit != 0 && s < sources; bit <<= 1)
		{
			if (!(from & bit))
				continue;
			UINT32 d = s;
			if (to & bit)
			{
				d = 0;
				for (DWORD below = 1; below < bit; below <<= 1)
					if (to & below)
						++d;
			}
			levels[d * sources + s] = 1.0f;
			++s;
		}
	}
	else if (destinations == 2)
	{
		// Downmix by the speakers of the source layout: center to both sides, rear and side speakers to
		// their side, each at -3 dB, no low frequency channel; scaled so that full scale cannot clip.
		const DWORD mask = channelMaskFor(sources);
		UINT32 s = 0;
		for (DWORD bit = 1; bit != 0 && s < sources; bit <<= 1)
		{
			if (!(mask & bit))
				continue;
			const bool left = bit == SPEAKER_FRONT_LEFT || bit == SPEAKER_BACK_LEFT || bit == SPEAKER_SIDE_LEFT;
			const bool right = bit == SPEAKER_FRONT_RIGHT || bit == SPEAKER_BACK_RIGHT || bit == SPEAKER_SIDE_RIGHT;
			const bool middle = bit == SPEAKER_FRONT_CENTER || bit == SPEAKER_BACK_CENTER;
			const float gain = (bit == SPEAKER_FRONT_LEFT || bit == SPEAKER_FRONT_RIGHT) ? 1.0f : 0.70710678f;
			if (left || middle)
				levels[s] = gain;
			if (right || middle)
				levels[sources + s] = gain;
			++s;
		}
		for (UINT32 d = 0; d < 2; ++d)
		{
			float sum = 0.0f;
			for (UINT32 i = 0; i < sources; ++i)
				sum += levels[d * sources + i];
			if (sum > 1.0f)
				for (UINT32 i = 0; i < sources; ++i)
					levels[d * sources + i] /= sum;
		}
	}
	else
	{
		for (UINT32 s = 0; s < destinations; ++s)
			levels[s * sources + s] = 1.0f;
	}
}

struct VoiceBase;

struct Send
{
	VoiceBase *destination = nullptr;
	std::vector<float> matrix;		// as set
	std::vector<float> gains;		// matrix times volume at the end of the last block
	bool fresh = true;				// nothing was mixed yet: no ramp from silence
};

// What source, submix and mastering voices have in common.
struct VoiceBase
{
	Engine *engine = nullptr;
	UINT32 channels = 0;
	UINT32 sampleRate = 0;
	float volume = 1.0f;
	bool destroyed = false;
	std::vector<Send> sends;
	std::vector<float> input;		// submix and mastering voice: the sum of what is sent to them

	virtual ~VoiceBase() = default;
	Send *findSend(const IXAudio2Voice *destination);
	// Adds frames of this voice (interleaved, its channel count) to the destinations.
	void mixInto(const float *samples, UINT32 frames);
};

class Engine final : public IXAudio2
{
	public:
		explicit Engine(std::unique_ptr<Output> output) : m_output(std::move(output)) {}

		HRESULT STDMETHODCALLTYPE CreateSourceVoice(IXAudio2SourceVoice **voice, const WAVEFORMATEX *format,
			UINT32 flags, float maxFrequencyRatio, IXAudio2VoiceCallback *callback,
			const XAUDIO2_VOICE_SENDS *sends, const XAUDIO2_EFFECT_CHAIN *effects) override;
		HRESULT STDMETHODCALLTYPE CreateSubmixVoice(IXAudio2SubmixVoice **voice, UINT32 inputChannels,
			UINT32 inputSampleRate, UINT32 flags, UINT32 processingStage, const XAUDIO2_VOICE_SENDS *sends,
			const XAUDIO2_EFFECT_CHAIN *effects) override;
		HRESULT STDMETHODCALLTYPE CreateMasteringVoice(IXAudio2MasteringVoice **voice, UINT32 inputChannels,
			UINT32 inputSampleRate) override;
		ULONG STDMETHODCALLTYPE Release() override;

		void render(float *samples, UINT32 frames);
		void destroy(VoiceBase *voice);

		std::recursive_mutex m_mutex;

		UINT32 outputRate() const;
		VoiceBase *master() const { return m_master; }

	private:
		~Engine() = default;
		bool connect(VoiceBase &voice, const XAUDIO2_VOICE_SENDS *sends);
		void mixBlock();
		void sweep();
		static void renderCallback(void *context, float *samples, UINT32 frames);

		std::unique_ptr<Output> m_output;
		std::atomic<ULONG> m_references{1};
		std::vector<std::unique_ptr<VoiceBase>> m_sources;		// SourceVoice
		std::vector<std::unique_ptr<VoiceBase>> m_submixes;		// SubmixVoice, by processing stage
		std::vector<UINT32> m_stages;							// parallel to m_submixes
		std::unique_ptr<VoiceBase> m_masterOwner;
		VoiceBase *m_master = nullptr;
		std::vector<float> m_block;			// the current block of the output
		std::vector<float> m_scratch;		// samples of one source voice
		UINT32 m_blockFrames = 0;
		UINT32 m_blockPosition = 0;
		float m_masterGain = -1.0f;		// master volume at the end of the last block; below 0 before the first
		bool m_mixing = false;
};

template <class Interface>
class Voice : public Interface, public VoiceBase
{
	public:
		void STDMETHODCALLTYPE GetVoiceDetails(XAUDIO2_VOICE_DETAILS *details) override
		{
			details->CreationFlags = 0;
			details->ActiveFlags = 0;
			details->InputChannels = channels;
			details->InputSampleRate = sampleRate;
		}

		HRESULT STDMETHODCALLTYPE SetVolume(float level, UINT32) override
		{
			if (!std::isfinite(level))
				return E_INVALIDARG;
			const std::lock_guard<std::recursive_mutex> lock(engine->m_mutex);
			volume = std::min(std::max(level, -16777216.0f), 16777216.0f);
			return S_OK;
		}

		HRESULT STDMETHODCALLTYPE SetOutputMatrix(IXAudio2Voice *destination, UINT32 sourceChannels,
			UINT32 destinationChannels, const float *levels, UINT32) override
		{
			const std::lock_guard<std::recursive_mutex> lock(engine->m_mutex);
			Send *send = findSend(destination);
			if (send == nullptr || levels == nullptr || sourceChannels != channels
				|| destinationChannels != send->destination->channels)
				return E_INVALIDARG;
			for (size_t i = 0; i < send->matrix.size(); ++i)
				send->matrix[i] = std::isfinite(levels[i]) ? levels[i] : 0.0f;
			return S_OK;
		}

		void STDMETHODCALLTYPE GetOutputMatrix(IXAudio2Voice *destination, UINT32 sourceChannels,
			UINT32 destinationChannels, float *levels) override
		{
			const std::lock_guard<std::recursive_mutex> lock(engine->m_mutex);
			const Send *send = findSend(destination);
			if (send != nullptr && sourceChannels == channels && destinationChannels == send->destination->channels)
				std::copy(send->matrix.begin(), send->matrix.end(), levels);
		}

		void STDMETHODCALLTYPE DestroyVoice() override { engine->destroy(this); }
};

class SubmixVoice final : public Voice<IXAudio2SubmixVoice>
{
};

class MasteringVoice final : public Voice<IXAudio2MasteringVoice>
{
	public:
		HRESULT STDMETHODCALLTYPE GetChannelMask(DWORD *mask) override
		{
			*mask = channelMaskFor(channels);
			return S_OK;
		}
};

class SourceVoice final : public Voice<IXAudio2SourceVoice>
{
	public:
		WORD formatTag = 0;
		WORD bits = 0;
		WORD blockAlign = 0;
		float maxRatio = XAUDIO2_DEFAULT_FREQ_RATIO;
		IXAudio2VoiceCallback *callback = nullptr;

		HRESULT STDMETHODCALLTYPE Start(UINT32, UINT32) override
		{
			const std::lock_guard<std::recursive_mutex> lock(engine->m_mutex);
			m_running = true;
			return S_OK;
		}

		HRESULT STDMETHODCALLTYPE Stop(UINT32, UINT32) override
		{
			const std::lock_guard<std::recursive_mutex> lock(engine->m_mutex);
			m_running = false;
			return S_OK;
		}

		HRESULT STDMETHODCALLTYPE SubmitSourceBuffer(const XAUDIO2_BUFFER *buffer,
			const XAUDIO2_BUFFER_WMA *) override
		{
			if (buffer == nullptr || buffer->pAudioData == nullptr || buffer->AudioBytes == 0
				|| buffer->AudioBytes % blockAlign != 0 || buffer->LoopCount > XAUDIO2_LOOP_INFINITE)
				return XAUDIO2_E_INVALID_CALL;
			const UINT32 frames = buffer->AudioBytes / blockAlign;
			Entry entry;
			entry.buffer = *buffer;
			entry.playBegin = buffer->PlayBegin;
			if (entry.playBegin >= frames || buffer->PlayLength > frames - entry.playBegin)
				return XAUDIO2_E_INVALID_CALL;
			entry.playEnd = buffer->PlayLength != 0 ? entry.playBegin + buffer->PlayLength : frames;
			entry.loopsLeft = buffer->LoopCount;
			if (entry.loopsLeft != 0)
			{
				entry.loopBegin = buffer->LoopBegin;
				if (entry.loopBegin >= entry.playEnd || buffer->LoopLength > frames - entry.loopBegin)
					return XAUDIO2_E_INVALID_CALL;
				entry.loopEnd = buffer->LoopLength != 0 ? entry.loopBegin + buffer->LoopLength : entry.playEnd;
				if (entry.loopEnd <= entry.playBegin)
					return XAUDIO2_E_INVALID_CALL;
			}

			const std::lock_guard<std::recursive_mutex> lock(engine->m_mutex);
			if (m_count + m_flushed >= XAUDIO2_MAX_QUEUED_BUFFERS)
				return XAUDIO2_E_INVALID_CALL;
			if (m_count == 0)
				m_position = static_cast<uint64_t>(entry.playBegin) << 32;
			m_queue[(m_head + m_count) % m_queue.size()] = entry;
			++m_count;
			return S_OK;
		}

		// A playing voice keeps the buffer it is in. The others are reported as ended with the next block.
		HRESULT STDMETHODCALLTYPE FlushSourceBuffers() override
		{
			const std::lock_guard<std::recursive_mutex> lock(engine->m_mutex);
			const UINT32 keep = (m_running && m_count > 0 && front().started) ? 1u : 0u;
			for (UINT32 i = keep; i < m_count; ++i)
				m_flushedContexts[m_flushed++] = m_queue[(m_head + i) % m_queue.size()].buffer.pContext;
			m_count = keep;
			return S_OK;
		}

		void STDMETHODCALLTYPE GetState(XAUDIO2_VOICE_STATE *state, UINT32 flags) override
		{
			const std::lock_guard<std::recursive_mutex> lock(engine->m_mutex);
			state->pCurrentBufferContext = m_count > 0 ? front().buffer.pContext : nullptr;
			state->BuffersQueued = m_count + m_flushed;
			state->SamplesPlayed = (flags & XAUDIO2_VOICE_NOSAMPLESPLAYED) ? 0 : m_samplesPlayed;
		}

		HRESULT STDMETHODCALLTYPE SetFrequencyRatio(float ratio, UINT32) override
		{
			if (!std::isfinite(ratio))
				return E_INVALIDARG;
			const std::lock_guard<std::recursive_mutex> lock(engine->m_mutex);
			m_ratio = std::min(std::max(ratio, XAUDIO2_MIN_FREQ_RATIO), maxRatio);
			return S_OK;
		}

		// One block; scratch holds blockFrames * channels samples.
		void process(float *scratch, UINT32 blockFrames)
		{
			if (callback != nullptr)
				callback->OnVoiceProcessingPassStart(0);
			// Ended by FlushSourceBuffers; a callback may flush again, which appends.
			for (UINT32 i = 0; i < m_flushed && !destroyed; ++i)
			{
				if (callback != nullptr)
					callback->OnBufferEnd(m_flushedContexts[i]);
			}
			m_flushed = 0;
			if (m_running && m_count > 0 && !destroyed)
			{
				const UINT32 produced = produce(scratch, blockFrames);
				std::fill(scratch + static_cast<size_t>(produced) * channels,
					scratch + static_cast<size_t>(blockFrames) * channels, 0.0f);
				if (!destroyed)
					mixInto(scratch, blockFrames);
			}
			if (callback != nullptr && !destroyed)
				callback->OnVoiceProcessingPassEnd();
		}

	private:
		struct Entry
		{
			XAUDIO2_BUFFER buffer = {};
			UINT32 playBegin = 0;
			UINT32 playEnd = 0;
			UINT32 loopBegin = 0;
			UINT32 loopEnd = 0;
			UINT32 loopsLeft = 0;
			bool started = false;
		};

		Entry &front() { return m_queue[m_head]; }

		float sampleAt(const Entry &entry, UINT32 frame, UINT32 channel) const
		{
			const BYTE *p = entry.buffer.pAudioData + static_cast<size_t>(frame) * blockAlign
				+ static_cast<size_t>(channel) * (bits / 8);
			switch (bits)
			{
				case 8:
					return static_cast<float>(static_cast<int>(p[0]) - 128) / 128.0f;
				case 16:
				{
					int16_t value;
					std::memcpy(&value, p, sizeof(value));
					return value / 32768.0f;
				}
				case 24:
				{
					const uint32_t value = (static_cast<uint32_t>(p[0]) << 8) | (static_cast<uint32_t>(p[1]) << 16)
						| (static_cast<uint32_t>(p[2]) << 24);
					return static_cast<float>(static_cast<int32_t>(value)) / 2147483648.0f;
				}
				default:
				{
					if (formatTag == WAVE_FORMAT_IEEE_FLOAT)
					{
						float value;
						std::memcpy(&value, p, sizeof(value));
						return std::isfinite(value) ? value : 0.0f;
					}
					int32_t value;
					std::memcpy(&value, p, sizeof(value));
					return static_cast<float>(value) / 2147483648.0f;
				}
			}
		}

		// Returns the frames written; fewer than asked if the queue runs empty or a callback stops the voice.
		UINT32 produce(float *out, UINT32 frames)
		{
			// Source frames per output frame as 32.32 fixed point: whole ratios are exact.
			const uint64_t step = static_cast<uint64_t>(std::llround(
				static_cast<double>(sampleRate) * m_ratio / engine->outputRate() * 4294967296.0));
			UINT32 produced = 0;
			while (produced < frames && m_running && m_count > 0 && !destroyed)
			{
				if (!front().started)
				{
					front().started = true;
					if (callback != nullptr)
						callback->OnBufferStart(front().buffer.pContext);
					continue;
				}
				const Entry &entry = front();
				const UINT32 index = static_cast<UINT32>(m_position >> 32);
				const float fraction = static_cast<float>(static_cast<uint32_t>(m_position)) / 4294967296.0f;
				const UINT32 end = entry.loopsLeft != 0 ? entry.loopEnd : entry.playEnd;

				// The neighbour of the last sample: the loop start, the next buffer, or the sample itself.
				const Entry *next = &entry;
				UINT32 nextIndex = index + 1;
				if (nextIndex >= end)
				{
					if (entry.loopsLeft != 0)
						nextIndex = entry.loopBegin;
					else if (m_count > 1)
					{
						next = &m_queue[(m_head + 1) % m_queue.size()];
						nextIndex = next->playBegin;
					}
					else
						nextIndex = index;
				}
				float *frame = out + static_cast<size_t>(produced) * channels;
				for (UINT32 c = 0; c < channels; ++c)
				{
					const float a = sampleAt(entry, index, c);
					frame[c] = a + (sampleAt(*next, nextIndex, c) - a) * fraction;
				}
				++produced;
				++m_samplesPlayed;
				m_position += step;
				advance();
			}
			return produced;
		}

		// Loop and buffer ends the position has passed, with their callbacks.
		void advance()
		{
			while (m_count > 0 && !destroyed)
			{
				Entry &entry = front();
				const UINT32 end = entry.loopsLeft != 0 ? entry.loopEnd : entry.playEnd;
				if (static_cast<UINT32>(m_position >> 32) < end)
					return;
				void *context = entry.buffer.pContext;
				if (entry.loopsLeft != 0)
				{
					if (entry.loopsLeft != XAUDIO2_LOOP_INFINITE)
						--entry.loopsLeft;
					m_position -= static_cast<uint64_t>(entry.loopEnd - entry.loopBegin) << 32;
					if (callback != nullptr)
						callback->OnLoopEnd(context);
					continue;
				}
				const uint64_t excess = m_position - (static_cast<uint64_t>(entry.playEnd) << 32);
				const bool endOfStream = (entry.buffer.Flags & XAUDIO2_END_OF_STREAM) != 0;
				m_head = (m_head + 1) % m_queue.size();
				--m_count;
				m_position = m_count > 0 ? (static_cast<uint64_t>(front().playBegin) << 32) + excess : 0;
				if (callback != nullptr)
					callback->OnBufferEnd(context);
				if (endOfStream)
				{
					m_samplesPlayed = 0;
					if (callback != nullptr && !destroyed)
						callback->OnStreamEnd();
				}
			}
		}

		std::array<Entry, XAUDIO2_MAX_QUEUED_BUFFERS> m_queue;
		std::array<void *, XAUDIO2_MAX_QUEUED_BUFFERS> m_flushedContexts = {};
		size_t m_head = 0;
		UINT32 m_count = 0;
		UINT32 m_flushed = 0;
		uint64_t m_position = 0;		// frame in the front buffer, 32.32
		UINT64 m_samplesPlayed = 0;
		float m_ratio = 1.0f;
		bool m_running = false;
};

Send *VoiceBase::findSend(const IXAudio2Voice *destination)
{
	// No destination means the only one, as for XAudio2.
	if (destination == nullptr)
		return sends.size() == 1 ? &sends.front() : nullptr;
	const VoiceBase *wanted = dynamic_cast<const VoiceBase *>(destination);
	for (Send &send : sends)
		if (send.destination == wanted)
			return &send;
	return nullptr;
}

void VoiceBase::mixInto(const float *samples, UINT32 frames)
{
	for (Send &send : sends)
	{
		const UINT32 out = send.destination->channels;
		float *target = send.destination->input.data();
		for (UINT32 d = 0; d < out; ++d)
		{
			for (UINT32 s = 0; s < channels; ++s)
			{
				const size_t cell = static_cast<size_t>(d) * channels + s;
				const float wanted = send.matrix[cell] * volume;
				const float from = send.fresh ? wanted : send.gains[cell];
				send.gains[cell] = wanted;
				if (from == 0.0f && wanted == 0.0f)
					continue;
				const float step = (wanted - from) / static_cast<float>(frames);
				for (UINT32 i = 0; i < frames; ++i)
				{
					const float gain = from == wanted ? wanted : from + step * static_cast<float>(i + 1);
					target[static_cast<size_t>(i) * out + d] += samples[static_cast<size_t>(i) * channels + s] * gain;
				}
			}
		}
		send.fresh = false;
	}
}

UINT32 Engine::outputRate() const { return m_master->sampleRate; }

// Called under the lock. Without a send list the voice goes to the mastering voice.
bool Engine::connect(VoiceBase &voice, const XAUDIO2_VOICE_SENDS *sends)
{
	if (m_master == nullptr)
		return false;
	std::vector<VoiceBase *> destinations;
	if (sends == nullptr)
		destinations.push_back(m_master);
	else
		for (UINT32 i = 0; i < sends->SendCount; ++i)
		{
			VoiceBase *destination = dynamic_cast<VoiceBase *>(sends->pSends[i].pOutputVoice);
			bool known = destination == m_master;
			for (const auto &submix : m_submixes)
				known = known || submix.get() == destination;
			if (!known || destination->destroyed)
				return false;
			destinations.push_back(destination);
		}
	for (VoiceBase *destination : destinations)
	{
		Send send;
		send.destination = destination;
		send.matrix.resize(static_cast<size_t>(voice.channels) * destination->channels);
		send.gains.resize(send.matrix.size(), 0.0f);
		defaultMatrix(voice.channels, destination->channels, send.matrix.data());
		voice.sends.push_back(std::move(send));
	}
	return true;
}

bool validRate(UINT32 rate) { return rate >= MIN_SAMPLE_RATE && rate <= MAX_SAMPLE_RATE; }

HRESULT Engine::CreateSourceVoice(IXAudio2SourceVoice **result, const WAVEFORMATEX *format, UINT32,
	float maxFrequencyRatio, IXAudio2VoiceCallback *callback, const XAUDIO2_VOICE_SENDS *sends,
	const XAUDIO2_EFFECT_CHAIN *)
{
	if (result == nullptr || format == nullptr)
		return E_INVALIDARG;
	*result = nullptr;
	const WORD bits = format->wBitsPerSample;
	const bool integer = format->wFormatTag == WAVE_FORMAT_PCM && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
	const bool floating = format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT && bits == 32;
	if (!(integer || floating) || format->nChannels == 0 || format->nChannels > MAX_CHANNELS
		|| !validRate(format->nSamplesPerSec) || format->nBlockAlign != format->nChannels * (bits / 8))
		return XAUDIO2_E_INVALID_CALL;

	auto voice = std::make_unique<SourceVoice>();
	voice->engine = this;
	voice->channels = format->nChannels;
	voice->sampleRate = format->nSamplesPerSec;
	voice->formatTag = format->wFormatTag;
	voice->bits = bits;
	voice->blockAlign = format->nBlockAlign;
	voice->maxRatio = std::max(maxFrequencyRatio, XAUDIO2_MIN_FREQ_RATIO);
	voice->callback = callback;

	const std::lock_guard<std::recursive_mutex> lock(m_mutex);
	if (!connect(*voice, sends))
		return XAUDIO2_E_INVALID_CALL;
	*result = voice.get();
	m_sources.push_back(std::move(voice));
	return S_OK;
}

HRESULT Engine::CreateSubmixVoice(IXAudio2SubmixVoice **result, UINT32 inputChannels, UINT32 inputSampleRate,
	UINT32, UINT32 processingStage, const XAUDIO2_VOICE_SENDS *sends, const XAUDIO2_EFFECT_CHAIN *)
{
	if (result == nullptr)
		return E_INVALIDARG;
	*result = nullptr;
	const std::lock_guard<std::recursive_mutex> lock(m_mutex);
	// A submix runs at the rate of the mastering voice; the game creates its submixes that way.
	if (m_master == nullptr || inputChannels == 0 || inputChannels > MAX_CHANNELS || inputSampleRate != outputRate())
		return XAUDIO2_E_INVALID_CALL;
	auto voice = std::make_unique<SubmixVoice>();
	voice->engine = this;
	voice->channels = inputChannels;
	voice->sampleRate = inputSampleRate;
	voice->input.assign(static_cast<size_t>(m_blockFrames) * inputChannels, 0.0f);
	if (!connect(*voice, sends))
		return XAUDIO2_E_INVALID_CALL;
	*result = voice.get();
	// Submixes of the same stage in the order of their creation; a submix sends only to later stages.
	size_t at = 0;
	while (at < m_stages.size() && m_stages[at] <= processingStage)
		++at;
	m_stages.insert(m_stages.begin() + static_cast<std::ptrdiff_t>(at), processingStage);
	m_submixes.insert(m_submixes.begin() + static_cast<std::ptrdiff_t>(at), std::move(voice));
	return S_OK;
}

HRESULT Engine::CreateMasteringVoice(IXAudio2MasteringVoice **result, UINT32 inputChannels, UINT32 inputSampleRate)
{
	if (result == nullptr)
		return E_INVALIDARG;
	*result = nullptr;
	UINT32 channels = inputChannels;
	if (channels == XAUDIO2_DEFAULT_CHANNELS)
	{
		channels = 2;
		if (m_output != nullptr && !m_output->defaultChannels(channels))
			return XAUDIO2_E_DEVICE_INVALIDATED;
		channels = std::min(std::max(channels, 1u), MAX_CHANNELS);
	}
	const UINT32 rate = inputSampleRate != XAUDIO2_DEFAULT_SAMPLERATE ? inputSampleRate : 44100;
	if (channels > MAX_CHANNELS || !validRate(rate))
		return XAUDIO2_E_INVALID_CALL;

	auto voice = std::make_unique<MasteringVoice>();
	voice->engine = this;
	voice->channels = channels;
	voice->sampleRate = rate;
	MasteringVoice *master = voice.get();
	{
		const std::lock_guard<std::recursive_mutex> lock(m_mutex);
		if (m_master != nullptr)
			return XAUDIO2_E_INVALID_CALL;
		m_blockFrames = std::max(rate / 100, 1u);
		m_blockPosition = m_blockFrames;
		m_masterGain = -1.0f;
		voice->input.assign(static_cast<size_t>(m_blockFrames) * channels, 0.0f);
		m_block.assign(static_cast<size_t>(m_blockFrames) * channels, 0.0f);
		m_scratch.assign(static_cast<size_t>(m_blockFrames) * MAX_CHANNELS, 0.0f);
		m_masterOwner = std::move(voice);
		m_master = master;
	}
	if (m_output != nullptr && !m_output->start(channels, rate, &Engine::renderCallback, this))
	{
		destroy(master);
		return XAUDIO2_E_DEVICE_INVALIDATED;
	}
	*result = master;
	return S_OK;
}

ULONG Engine::Release()
{
	const ULONG left = --m_references;
	if (left == 0)
	{
		if (m_output != nullptr)
			m_output->stop();
		delete this;
	}
	return left;
}

void Engine::destroy(VoiceBase *voice)
{
	// The audio thread must not run into the voice while the output is closed for the mastering voice.
	bool isMaster = false;
	{
		const std::lock_guard<std::recursive_mutex> lock(m_mutex);
		isMaster = voice == m_master;
	}
	if (isMaster && m_output != nullptr)
		m_output->stop();

	const std::lock_guard<std::recursive_mutex> lock(m_mutex);
	voice->destroyed = true;
	// Nothing sends to it any more.
	const auto detach = [voice](VoiceBase &other) {
		other.sends.erase(std::remove_if(other.sends.begin(), other.sends.end(),
			[voice](const Send &send) { return send.destination == voice; }), other.sends.end());
	};
	if (!m_mixing)
	{
		for (auto &source : m_sources)
			detach(*source);
		for (auto &submix : m_submixes)
			detach(*submix);
		if (isMaster)
		{
			m_masterOwner.reset();
			m_master = nullptr;
		}
		sweep();
	}
}

// Frees the destroyed source and submix voices. Called under the lock and never while mixing.
void Engine::sweep()
{
	m_sources.erase(std::remove_if(m_sources.begin(), m_sources.end(),
		[](const std::unique_ptr<VoiceBase> &voice) { return voice->destroyed; }), m_sources.end());
	for (size_t i = m_submixes.size(); i-- > 0; )
	{
		if (!m_submixes[i]->destroyed)
			continue;
		m_submixes.erase(m_submixes.begin() + static_cast<std::ptrdiff_t>(i));
		m_stages.erase(m_stages.begin() + static_cast<std::ptrdiff_t>(i));
	}
}

void Engine::mixBlock()
{
	m_mixing = true;
	std::fill(m_master->input.begin(), m_master->input.end(), 0.0f);
	for (auto &submix : m_submixes)
		std::fill(submix->input.begin(), submix->input.end(), 0.0f);

	// By index: a callback may create a voice, which appends.
	for (size_t i = 0; i < m_sources.size(); ++i)
	{
		SourceVoice &source = static_cast<SourceVoice &>(*m_sources[i]);
		if (!source.destroyed)
			source.process(m_scratch.data(), m_blockFrames);
	}
	for (size_t i = 0; i < m_submixes.size(); ++i)
		if (!m_submixes[i]->destroyed)
			m_submixes[i]->mixInto(m_submixes[i]->input.data(), m_blockFrames);

	const float volume = m_master->volume;
	const float from = m_masterGain < 0.0f ? volume : m_masterGain;
	m_masterGain = volume;
	const UINT32 channels = m_master->channels;
	for (UINT32 frame = 0; frame < m_blockFrames; ++frame)
	{
		const float gain = from + (volume - from) * static_cast<float>(frame + 1) / static_cast<float>(m_blockFrames);
		for (UINT32 c = 0; c < channels; ++c)
		{
			const size_t i = static_cast<size_t>(frame) * channels + c;
			const float sample = m_master->input[i] * gain;
			m_block[i] = std::isfinite(sample) ? std::min(std::max(sample, -1.0f), 1.0f) : 0.0f;
		}
	}
	m_mixing = false;

	// Voices destroyed from a callback of this block.
	const auto destroyedSend = [](VoiceBase &voice) {
		voice.sends.erase(std::remove_if(voice.sends.begin(), voice.sends.end(),
			[](const Send &send) { return send.destination->destroyed; }), voice.sends.end());
	};
	for (auto &source : m_sources)
		destroyedSend(*source);
	for (auto &submix : m_submixes)
		destroyedSend(*submix);
	sweep();
}

void Engine::render(float *samples, UINT32 frames)
{
	const std::lock_guard<std::recursive_mutex> lock(m_mutex);
	// A mastering voice destroyed by a callback stays until the engine goes.
	if (m_master == nullptr || m_master->destroyed)
		return;
	const UINT32 channels = m_master->channels;
	while (frames > 0)
	{
		if (m_blockPosition == m_blockFrames)
		{
			mixBlock();
			m_blockPosition = 0;
		}
		const UINT32 count = std::min(frames, m_blockFrames - m_blockPosition);
		std::copy_n(m_block.data() + static_cast<size_t>(m_blockPosition) * channels,
			static_cast<size_t>(count) * channels, samples);
		samples += static_cast<size_t>(count) * channels;
		m_blockPosition += count;
		frames -= count;
	}
}

void Engine::renderCallback(void *context, float *samples, UINT32 frames)
{
	static_cast<Engine *>(context)->render(samples, frames);
}

}	// namespace

IXAudio2 *createEngine(std::unique_ptr<Output> output)
{
	return new Engine(std::move(output));
}

void render(IXAudio2 *engine, float *samples, UINT32 frames)
{
	static_cast<Engine *>(engine)->render(samples, frames);
}

}	// namespace SoftwareAudio
