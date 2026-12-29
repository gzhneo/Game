/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SoftwareAudioTests.cpp -- tests of the software mixer (Code/Platform/SoftwareAudio). The mixer writes
// into memory and the tests check the numbers. The gains of X3DAudioCalculate and the order of the
// callbacks follow what the Windows interfaces of Wine give for the same input.

#include "SoftwareAudio.h"

#include <x3daudio.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{

int g_failures = 0;
int g_checks = 0;
const char *g_test = "";

void check(bool ok, const char *what, int line)
{
	++g_checks;
	if (!ok)
	{
		++g_failures;
		std::printf("FAIL %s line %d: %s\n", g_test, line, what);
	}
}

#define CHECK(condition) check((condition), #condition, __LINE__)
#define CHECK_NEAR(value, expected, tolerance) checkNear((value), (expected), (tolerance), #value, __LINE__)

void checkNear(double value, double expected, double tolerance, const char *what, int line)
{
	++g_checks;
	if (!(std::fabs(value - expected) <= tolerance))
	{
		++g_failures;
		std::printf("FAIL %s line %d: %s is %.6f, expected %.6f +- %g\n", g_test, line, what, value, expected,
			tolerance);
	}
}

constexpr UINT32 RATE = 44100;

// An engine without output: the test asks for the samples. It mixes blocks of 10 ms, so a voice started
// between two calls is heard from the next block on; the tests read in multiples of a block where that counts.
struct Mixer
{
	IXAudio2 *engine = SoftwareAudio::createEngine(nullptr);
	IXAudio2MasteringVoice *master = nullptr;
	UINT32 channels = 0;

	explicit Mixer(UINT32 channelCount = 2, UINT32 rate = RATE) : channels(channelCount)
	{
		CHECK(SUCCEEDED(engine->CreateMasteringVoice(&master, channelCount, rate)));
	}
	~Mixer() { engine->Release(); }

	std::vector<float> run(UINT32 frames)
	{
		std::vector<float> samples(static_cast<size_t>(frames) * channels, 0.0f);
		SoftwareAudio::render(engine, samples.data(), frames);
		return samples;
	}

	IXAudio2SourceVoice *voice(UINT32 sourceChannels = 1, UINT32 rate = RATE, IXAudio2VoiceCallback *callback = nullptr,
		IXAudio2Voice *destination = nullptr, WORD bits = 16, float maxRatio = XAUDIO2_DEFAULT_FREQ_RATIO)
	{
		WAVEFORMATEX format = {};
		format.wFormatTag = WAVE_FORMAT_PCM;
		format.nChannels = static_cast<WORD>(sourceChannels);
		format.nSamplesPerSec = rate;
		format.wBitsPerSample = bits;
		format.nBlockAlign = static_cast<WORD>(sourceChannels * bits / 8);
		format.nAvgBytesPerSec = rate * format.nBlockAlign;
		XAUDIO2_SEND_DESCRIPTOR send = { 0, destination };
		XAUDIO2_VOICE_SENDS sends = { 1, &send };
		IXAudio2SourceVoice *result = nullptr;
		CHECK(SUCCEEDED(engine->CreateSourceVoice(&result, &format, 0, maxRatio, callback,
			destination != nullptr ? &sends : nullptr, nullptr)));
		return result;
	}
};

XAUDIO2_BUFFER buffer(const std::vector<int16_t> &samples, UINT32 flags = XAUDIO2_END_OF_STREAM,
	void *context = nullptr, UINT32 loops = 0)
{
	XAUDIO2_BUFFER result = {};
	result.Flags = flags;
	result.AudioBytes = static_cast<UINT32>(samples.size() * sizeof(int16_t));
	result.pAudioData = reinterpret_cast<const BYTE *>(samples.data());
	result.LoopCount = loops;
	result.pContext = context;
	return result;
}

void *number(int value) { return reinterpret_cast<void *>(static_cast<intptr_t>(value)); }

std::vector<int16_t> constant(size_t frames, int16_t value) { return std::vector<int16_t>(frames, value); }

std::vector<int16_t> sine(size_t frames, double frequency, double rate, double amplitude)
{
	std::vector<int16_t> samples(frames);
	for (size_t i = 0; i < frames; ++i)
		samples[i] = static_cast<int16_t>(std::lround(amplitude * std::sin(2.0 * M_PI * frequency * static_cast<double>(i) / rate) * 32767.0));
	return samples;
}

// Frequency of a channel from the distance between its first and last rising zero crossing.
double frequencyOf(const std::vector<float> &samples, UINT32 channels, UINT32 channel, double rate)
{
	double first = -1.0, last = -1.0;
	int crossings = 0;
	const size_t frames = samples.size() / channels;
	for (size_t i = 1; i < frames; ++i)
	{
		const float a = samples[(i - 1) * channels + channel];
		const float b = samples[i * channels + channel];
		if (a < 0.0f && b >= 0.0f)
		{
			const double at = static_cast<double>(i - 1) + static_cast<double>(a / (a - b));
			if (first < 0.0)
				first = at;
			else
				++crossings;
			last = at;
		}
	}
	return crossings > 0 ? rate * crossings / (last - first) : 0.0;
}

float peak(const std::vector<float> &samples, UINT32 channels, UINT32 channel)
{
	float result = 0.0f;
	for (size_t i = channel; i < samples.size(); i += channels)
		result = std::max(result, std::fabs(samples[i]));
	return result;
}

size_t soundingFrames(const std::vector<float> &samples, UINT32 channels)
{
	size_t count = 0;
	for (size_t i = 0; i < samples.size(); i += channels)
		if (samples[i] != 0.0f)
			++count;
	return count;
}

// Records the callbacks as text and runs an action on the end of a buffer.
struct Recorder : IXAudio2VoiceCallback
{
	std::string log;
	void (*onEnd)(Recorder &, void *) = nullptr;
	IXAudio2SourceVoice *voice = nullptr;
	std::atomic<int> ends{0};
	std::atomic<bool> destroyed{false};
	std::atomic<bool> calledAfterDestroy{false};

	void add(const char *name, void *context)
	{
		if (destroyed)
			calledAfterDestroy = true;
		log += name + std::to_string(reinterpret_cast<intptr_t>(context)) + " ";
	}
	void OnVoiceProcessingPassStart(UINT32) override {}
	void OnVoiceProcessingPassEnd() override {}
	void OnStreamEnd() override { add("stream", nullptr); }
	void OnBufferStart(void *context) override { add("start", context); }
	void OnBufferEnd(void *context) override
	{
		add("end", context);
		++ends;
		if (onEnd != nullptr)
			onEnd(*this, context);
	}
	void OnLoopEnd(void *context) override { add("loop", context); }
	void OnVoiceError(void *context, HRESULT) override { add("error", context); }
};

void testLevelsAndDefaultMatrix()
{
	g_test = "levels";
	Mixer mixer;
	IXAudio2SourceVoice *voice = mixer.voice();
	const std::vector<int16_t> samples = constant(1000, 16384);
	const XAUDIO2_BUFFER b = buffer(samples);
	CHECK(SUCCEEDED(voice->SubmitSourceBuffer(&b)));
	std::vector<float> out = mixer.run(100);
	CHECK(peak(out, 2, 0) == 0.0f);		// not started
	voice->Start();
	out = mixer.run(441 * 4);
	// Mono goes to both sides at full level.
	CHECK_NEAR(out[2 * 500], 0.5, 1e-6);
	CHECK_NEAR(out[2 * 500 + 1], 0.5, 1e-6);
	CHECK(soundingFrames(out, 2) == 1000);
}

void testResampling()
{
	g_test = "resampling";
	for (const UINT32 sourceRate : { 22050u, 32000u, 48000u })
	{
		Mixer mixer;
		IXAudio2SourceVoice *voice = mixer.voice(1, sourceRate);
		const std::vector<int16_t> samples = sine(sourceRate, 441.0, sourceRate, 0.5);
		const XAUDIO2_BUFFER b = buffer(samples);
		voice->SubmitSourceBuffer(&b);
		voice->Start();
		const std::vector<float> out = mixer.run(RATE + 4410);
		std::vector<float> body(out.begin(), out.begin() + 2 * (RATE - 100));
		CHECK_NEAR(frequencyOf(body, 2, 0, RATE), 441.0, 0.05);
		CHECK_NEAR(peak(body, 2, 0), 0.5, 0.002);
		// One second of input is one second of output.
		size_t last = 0;
		for (size_t i = 0; i < out.size(); i += 2)
			if (out[i] != 0.0f)
				last = i / 2;
		CHECK_NEAR(static_cast<double>(last), RATE - 1.0, 2.0);
	}
}

void testFrequencyRatio()
{
	g_test = "frequency ratio";
	Mixer mixer;
	IXAudio2SourceVoice *voice = mixer.voice();
	const std::vector<int16_t> samples = sine(RATE, 441.0, RATE, 0.5);
	const XAUDIO2_BUFFER b = buffer(samples);
	voice->SubmitSourceBuffer(&b);
	CHECK(SUCCEEDED(voice->SetFrequencyRatio(1.5f)));
	voice->Start();
	std::vector<float> out = mixer.run(RATE / 2);
	CHECK_NEAR(frequencyOf(out, 2, 0, RATE), 661.5, 0.1);
	// Clamped to the maximum the voice was created with.
	voice->SetFrequencyRatio(10.0f);
	out = mixer.run(RATE / 8);
	CHECK_NEAR(frequencyOf(out, 2, 0, RATE), 882.0, 0.5);
}

void testLoops()
{
	g_test = "loops";
	Mixer mixer;
	Recorder recorder;
	IXAudio2SourceVoice *voice = mixer.voice(1, RATE, &recorder);
	const std::vector<int16_t> samples = constant(100, 8000);
	const XAUDIO2_BUFFER b = buffer(samples, XAUDIO2_END_OF_STREAM, number(3), 3);
	voice->SubmitSourceBuffer(&b);
	voice->Start();
	const std::vector<float> out = mixer.run(441 * 5);
	CHECK(soundingFrames(out, 2) == 400);		// the buffer and three loops, to the sample
	CHECK(recorder.log == "start3 loop3 loop3 loop3 end3 stream0 ");

	// An infinite loop runs until the flush and stop.
	Recorder infinite;
	IXAudio2SourceVoice *music = mixer.voice(1, RATE, &infinite);
	const XAUDIO2_BUFFER loop = buffer(samples, XAUDIO2_END_OF_STREAM, number(1), XAUDIO2_LOOP_INFINITE);
	music->SubmitSourceBuffer(&loop);
	music->Start();
	const std::vector<float> long_ = mixer.run(44100);
	CHECK(soundingFrames(long_, 2) == 44100);
	CHECK(infinite.ends == 0);
	music->Stop();
	music->FlushSourceBuffers();
	XAUDIO2_VOICE_STATE state = {};
	music->GetState(&state);
	CHECK(state.BuffersQueued == 1);
	mixer.run(441);
	music->GetState(&state);
	CHECK(state.BuffersQueued == 0);
	CHECK(infinite.ends == 1);

	// A part of the buffer, with its own loop region.
	std::vector<int16_t> ramp(1000);
	for (size_t i = 0; i < ramp.size(); ++i)
		ramp[i] = static_cast<int16_t>(i + 1);
	XAUDIO2_BUFFER part = buffer(ramp, XAUDIO2_END_OF_STREAM, nullptr, 2);
	part.PlayBegin = 10;
	part.PlayLength = 100;
	part.LoopBegin = 50;
	part.LoopLength = 30;
	IXAudio2SourceVoice *partial = mixer.voice();
	CHECK(SUCCEEDED(partial->SubmitSourceBuffer(&part)));
	partial->Start();
	const std::vector<float> heard = mixer.run(441 * 3);
	// 10..79, then 50..79 twice more, then on to 109: 70 + 30 + 60 frames.
	CHECK(soundingFrames(heard, 2) == 160);
	CHECK_NEAR(heard[0] * 32768.0, 11.0, 1e-3);
	CHECK_NEAR(heard[2 * 70] * 32768.0, 51.0, 1e-3);
	CHECK_NEAR(heard[2 * 159] * 32768.0, 110.0, 1e-3);
}

void testQueueAndFlush()
{
	g_test = "queue";
	Mixer mixer;
	Recorder recorder;
	IXAudio2SourceVoice *voice = mixer.voice(1, RATE, &recorder);
	const std::vector<int16_t> first = constant(4410, 1000);
	const std::vector<int16_t> second = constant(4410, 2000);
	const XAUDIO2_BUFFER a = buffer(first, 0, number(4));
	const XAUDIO2_BUFFER b = buffer(second, 0, number(5));
	voice->SubmitSourceBuffer(&a);
	voice->SubmitSourceBuffer(&b);
	// Flushing a stopped voice drops all buffers; they are reported by the audio thread.
	voice->FlushSourceBuffers();
	XAUDIO2_VOICE_STATE state = {};
	voice->GetState(&state);
	CHECK(state.BuffersQueued == 2);
	CHECK(recorder.log.empty());
	mixer.run(441);
	CHECK(recorder.log == "end4 end5 ");

	// A playing voice keeps the buffer it is in.
	recorder.log.clear();
	voice->SubmitSourceBuffer(&a);
	voice->SubmitSourceBuffer(&b);
	voice->Start();
	mixer.run(441);
	voice->FlushSourceBuffers();
	voice->GetState(&state);
	CHECK(state.BuffersQueued == 2);
	mixer.run(441);
	voice->GetState(&state);
	CHECK(state.BuffersQueued == 1);
	CHECK(recorder.log == "start4 end5 ");

	// Buffers follow each other without a gap; a stopped voice keeps its position.
	Mixer other;
	IXAudio2SourceVoice *stream = other.voice();
	stream->SubmitSourceBuffer(&a);
	stream->SubmitSourceBuffer(&b);
	stream->Start();
	std::vector<float> out = other.run(2000);
	stream->Stop();
	const std::vector<float> silence = other.run(441);
	CHECK(peak(silence, 2, 0) <= 1000.0f / 32768.0f);
	other.run(441);
	stream->Start();
	std::vector<float> rest = other.run(10000);
	// Blocks of 441 frames are mixed ahead of the reader, so only the total is exact.
	CHECK(soundingFrames(out, 2) + soundingFrames(silence, 2) + soundingFrames(rest, 2) <= 8820 + 441);
	CHECK(soundingFrames(out, 2) == 2000);

	// The limits of the interface.
	IXAudio2SourceVoice *full = mixer.voice();
	int accepted = 0;
	for (int i = 0; i < 70; ++i)
		accepted += SUCCEEDED(full->SubmitSourceBuffer(&a)) ? 1 : 0;
	CHECK(accepted == XAUDIO2_MAX_QUEUED_BUFFERS);
	XAUDIO2_BUFFER bad = a;
	bad.AudioBytes = 3;
	CHECK(FAILED(mixer.voice()->SubmitSourceBuffer(&bad)));
	bad.AudioBytes = 0;
	CHECK(FAILED(mixer.voice()->SubmitSourceBuffer(&bad)));
	bad = a;
	bad.PlayBegin = 5000;
	CHECK(FAILED(mixer.voice()->SubmitSourceBuffer(&bad)));
	WAVEFORMATEX format = { WAVE_FORMAT_PCM, 1, RATE, RATE * 2, 2, 12, 0 };
	IXAudio2SourceVoice *invalid = nullptr;
	CHECK(FAILED(mixer.engine->CreateSourceVoice(&invalid, &format)));
	format.wBitsPerSample = 16;
	format.nChannels = 0;
	CHECK(FAILED(mixer.engine->CreateSourceVoice(&invalid, &format)));
}

void testRampAndLimit()
{
	g_test = "ramp";
	Mixer mixer;
	IXAudio2SourceVoice *voice = mixer.voice();
	const std::vector<int16_t> samples = constant(RATE, 16384);
	const XAUDIO2_BUFFER b = buffer(samples);
	voice->SubmitSourceBuffer(&b);
	voice->SetVolume(1.0f);
	voice->Start();
	std::vector<float> out = mixer.run(441);
	CHECK_NEAR(out[0], 0.5, 1e-6);		// no ramp at the start
	voice->SetVolume(0.0f);
	out = mixer.run(882);
	// Falls in even steps over one block, no jump.
	float largest = 0.0f;
	float previous = 0.5f;
	for (size_t i = 0; i < out.size(); i += 2)
	{
		largest = std::max(largest, std::fabs(out[i] - previous));
		previous = out[i];
	}
	CHECK(largest <= 0.5f / 441.0f + 1e-6f);
	CHECK_NEAR(out[2 * 440], 0.0, 1e-6);
	CHECK_NEAR(out[2 * 220], 0.25, 0.001);

	// The master volume ramps as well.
	voice->SetVolume(1.0f);
	mixer.run(882);
	mixer.master->SetVolume(0.5f);
	out = mixer.run(882);
	CHECK(out[0] > 0.49f);
	CHECK_NEAR(out[2 * 881], 0.25, 1e-6);

	// Many loud voices: limited to full scale, never wrapped or non-finite.
	mixer.master->SetVolume(1.0f);
	const std::vector<int16_t> loud = constant(RATE, 32767);
	const XAUDIO2_BUFFER l = buffer(loud);
	for (int i = 0; i < 300; ++i)
	{
		IXAudio2SourceVoice *v = mixer.voice();
		v->SubmitSourceBuffer(&l);
		v->Start();
	}
	out = mixer.run(4410);
	for (size_t i = 882; i < out.size(); ++i)
	{
		if (!(out[i] == 1.0f))
		{
			CHECK(out[i] == 1.0f);
			break;
		}
	}
	voice->SetVolume(NAN);
	CHECK(peak(mixer.run(441), 2, 0) == 1.0f);
}

void testSumAndSubmix()
{
	g_test = "submix";
	Mixer mixer;
	IXAudio2SubmixVoice *music = nullptr;
	IXAudio2SubmixVoice *effects = nullptr;
	CHECK(SUCCEEDED(mixer.engine->CreateSubmixVoice(&music, 2, RATE)));
	CHECK(SUCCEEDED(mixer.engine->CreateSubmixVoice(&effects, 2, RATE)));
	const std::vector<int16_t> samples = constant(RATE, 164);	// 0.005
	const XAUDIO2_BUFFER b = buffer(samples);
	std::vector<IXAudio2SourceVoice *> voices;
	for (int i = 0; i < 100; ++i)
	{
		voices.push_back(mixer.voice(1, RATE, nullptr, i < 50 ? static_cast<IXAudio2Voice *>(music) : effects));
		voices.back()->SubmitSourceBuffer(&b);
		voices.back()->Start();
	}
	const float one = 164.0f / 32768.0f;
	CHECK_NEAR(mixer.run(441)[100], 100 * one, 1e-4);
	music->SetVolume(0.5f);
	CHECK_NEAR(mixer.run(882)[2 * 800], 75 * one, 1e-4);
	// A destroyed submix takes its sends with it.
	effects->DestroyVoice();
	CHECK_NEAR(mixer.run(441)[100], 25 * one, 1e-4);
	for (IXAudio2SourceVoice *voice : voices)
		voice->DestroyVoice();
	CHECK(peak(mixer.run(441), 2, 0) == 0.0f);
}

void testDestroyInCallback()
{
	g_test = "destroy";
	Mixer mixer;
	Recorder recorder;
	recorder.voice = mixer.voice(1, RATE, &recorder);
	recorder.onEnd = [](Recorder &r, void *) {
		r.voice->DestroyVoice();
		r.destroyed = true;
	};
	const std::vector<int16_t> samples = constant(100, 1000);
	const XAUDIO2_BUFFER first = buffer(samples, XAUDIO2_END_OF_STREAM, number(1));
	recorder.voice->SubmitSourceBuffer(&first);
	recorder.voice->SubmitSourceBuffer(&first);
	recorder.voice->Start();
	mixer.run(4410);
	CHECK(recorder.ends == 1);
	CHECK(!recorder.calledAfterDestroy);

	// A buffer submitted from the end callback continues the stream.
	Recorder again;
	again.voice = mixer.voice(1, RATE, &again);
	static std::vector<int16_t> chunk;
	chunk = constant(100, 1000);
	again.onEnd = [](Recorder &r, void *) {
		if (r.ends < 10)
		{
			const XAUDIO2_BUFFER next = buffer(chunk, 0, number(2));
			r.voice->SubmitSourceBuffer(&next);
		}
	};
	const XAUDIO2_BUFFER b = buffer(chunk, 0, number(2));
	again.voice->SubmitSourceBuffer(&b);
	again.voice->Start();
	const std::vector<float> out = mixer.run(4410);
	CHECK(again.ends == 10);
	CHECK(soundingFrames(out, 2) == 1000);
}

// One thread mixes, as the audio thread does; the other creates, changes and destroys voices.
void testThreads()
{
	g_test = "threads";
	Mixer mixer;
	std::atomic<bool> stop{false};
	std::thread audio([&] {
		std::vector<float> samples(2 * 512);
		while (!stop)
			SoftwareAudio::render(mixer.engine, samples.data(), 512);
	});
	const std::vector<int16_t> samples = constant(200, 1000);
	int late = 0;
	for (int round = 0; round < 400; ++round)
	{
		Recorder recorder;
		IXAudio2SourceVoice *voice = mixer.voice(1, RATE, &recorder);
		const XAUDIO2_BUFFER b = buffer(samples, XAUDIO2_END_OF_STREAM, number(round));
		voice->SubmitSourceBuffer(&b);
		voice->SubmitSourceBuffer(&b);
		voice->Start();
		voice->SetVolume(0.5f);
		const float matrix[2] = { 0.25f, 0.75f };
		voice->SetOutputMatrix(mixer.master, 1, 2, matrix);
		XAUDIO2_VOICE_STATE state = {};
		do
		{
			voice->GetState(&state);
			if (round % 3 == 1)
				voice->FlushSourceBuffers();
			else
				std::this_thread::yield();
		} while (round % 3 == 0 && state.BuffersQueued != 0);
		voice->Stop();
		voice->DestroyVoice();
		recorder.destroyed = true;	// no callback may run from here on
		std::this_thread::yield();
		late += recorder.calledAfterDestroy ? 1 : 0;
	}
	stop = true;
	audio.join();
	CHECK(late == 0);
}

struct Position
{
	float x, y, z;
};

std::vector<float> positioned(DWORD mask, UINT32 channels, Position emitter, X3DAUDIO_DISTANCE_CURVE *curve,
	float *distance = nullptr)
{
	X3DAUDIO_HANDLE handle;
	X3DAudioInitialize(mask, X3DAUDIO_SPEED_OF_SOUND, handle);
	X3DAUDIO_LISTENER listener = {};
	listener.OrientFront = { 0.0f, 1.0f, 0.0f };
	listener.OrientTop = { 0.0f, 0.0f, 1.0f };
	X3DAUDIO_EMITTER source = {};
	source.ChannelCount = 1;
	source.CurveDistanceScaler = 1.0f;
	source.Position = { emitter.x, emitter.y, emitter.z };
	source.pVolumeCurve = curve;
	std::vector<float> matrix(channels, -1.0f);
	X3DAUDIO_DSP_SETTINGS settings = {};
	settings.SrcChannelCount = 1;
	settings.DstChannelCount = channels;
	settings.pMatrixCoefficients = matrix.data();
	X3DAudioCalculate(handle, &listener, &source, X3DAUDIO_CALCULATE_MATRIX, &settings);
	if (distance != nullptr)
		*distance = settings.EmitterToListenerDistance;
	return matrix;
}

// The emitter in front of the listener turned by azimuth degrees towards +x.
Position at(double azimuth)
{
	return { static_cast<float>(100.0 * std::sin(azimuth * M_PI / 180.0)),
		static_cast<float>(100.0 * std::cos(azimuth * M_PI / 180.0)), 0.0f };
}

void testSpatial()
{
	g_test = "spatial";
	X3DAUDIO_DISTANCE_CURVE_POINT flatPoints[2] = { { 0.0f, 1.0f }, { 1.0f, 1.0f } };
	X3DAUDIO_DISTANCE_CURVE flat = { flatPoints, 2 };
	// Left-handed coordinates: with front +y and top +z the right hand side is -x.
	struct Case
	{
		DWORD mask;
		double azimuth;
		std::vector<float> expected;
	};
	const float third = 1.0f / 3.0f;
	const Case cases[] = {
		{ 0x3, 0, { 0.5f, 0.5f } }, { 0x3, 45, { 0.75f, 0.25f } }, { 0x3, 90, { 1.0f, 0.0f } },
		{ 0x3, -90, { 0.0f, 1.0f } }, { 0x3, 180, { 0.5f, 0.5f } }, { 0x3, 105, { 0.916667f, 0.083333f } },
		{ 0x4, 90, { 1.0f } },
		{ 0x33, 0, { 0.5f, 0.5f, 0, 0 } }, { 0x33, 45, { 1.0f, 0, 0, 0 } }, { 0x33, 90, { 0.5f, 0, 0.5f, 0 } },
		{ 0x33, 180, { 0, 0, 0.5f, 0.5f } },
		{ 0x3F, 0, { 0, 0, 1, 0, 0, 0 } }, { 0x3F, 15, { third, 0, 2 * third, 0, 0, 0 } },
		{ 0x3F, 60, { 5.0f / 6.0f, 0, 0, 0, 1.0f / 6.0f, 0 } }, { 0x3F, 180, { 0, 0, 0, 0, 0.5f, 0.5f } },
		{ 0x60F, 60, { 2 * third, 0, 0, 0, third, 0 } }, { 0x60F, 105, { 0, 0, 0, 0, 11.0f / 12.0f, 1.0f / 12.0f } },
		{ 0x63F, 105, { 0, 0, 0, 0, third, 0, 2 * third, 0 } },
		{ 0x63F, 150, { 0, 0, 0, 0, 5.0f / 6.0f, 1.0f / 6.0f, 0, 0 } },
		{ 0x63F, -90, { 0, 0, 0, 0, 0, 0, 0, 1 } },
	};
	for (const Case &c : cases)
	{
		const UINT32 channels = static_cast<UINT32>(c.expected.size());
		const std::vector<float> matrix = positioned(c.mask, channels, at(c.azimuth), &flat);
		for (UINT32 i = 0; i < channels; ++i)
		{
			char what[96];
			std::snprintf(what, sizeof(what), "mask %x azimuth %g channel %u", static_cast<unsigned>(c.mask), c.azimuth, i);
			checkNear(matrix[i], c.expected[i], 1e-4, what, __LINE__);
		}
	}
	// At the listener or straight above: all speakers alike, the low frequency channel silent.
	std::vector<float> matrix = positioned(0x3F, 6, { 0.0f, 0.0f, 50.0f }, &flat);
	for (UINT32 i = 0; i < 6; ++i)
		CHECK_NEAR(matrix[i], i == 3 ? 0.0 : 0.2, 1e-5);
	// The elevation does not change the direction.
	matrix = positioned(0x3, 2, { 100.0f, 100.0f, 500.0f }, &flat);
	CHECK_NEAR(matrix[0], 0.75, 1e-4);

	// Volume follows the curve over the distance.
	X3DAUDIO_DISTANCE_CURVE_POINT points[3] = { { 0.0f, 1.0f }, { 100.0f, 0.5f }, { 200.0f, 0.0f } };
	X3DAUDIO_DISTANCE_CURVE falling = { points, 3 };
	float distance = 0.0f;
	matrix = positioned(0x3, 2, { 0.0f, 150.0f, 0.0f }, &falling, &distance);
	CHECK_NEAR(distance, 150.0, 1e-4);
	CHECK_NEAR(matrix[0] + matrix[1], 0.25, 1e-5);
	matrix = positioned(0x3, 2, { 0.0f, 1000.0f, 0.0f }, &falling);
	CHECK_NEAR(matrix[0] + matrix[1], 0.0, 1e-6);
	matrix = positioned(0x3, 2, { 0.0f, 10.0f, 0.0f }, nullptr);
	CHECK_NEAR(matrix[0] + matrix[1], 0.1, 1e-5);
}

// The panorama arrives in the mix.
void testPanorama()
{
	g_test = "panorama";
	Mixer mixer;
	IXAudio2SourceVoice *voice = mixer.voice();
	const std::vector<int16_t> samples = constant(RATE, 16384);
	const XAUDIO2_BUFFER b = buffer(samples);
	voice->SubmitSourceBuffer(&b);
	const float matrix[2] = { 0.8f, 0.2f };
	CHECK(SUCCEEDED(voice->SetOutputMatrix(nullptr, 1, 2, matrix)));
	voice->Start();
	const std::vector<float> out = mixer.run(1000);
	CHECK_NEAR(out[200], 0.4, 1e-6);
	CHECK_NEAR(out[201], 0.1, 1e-6);
	float read[2] = {};
	voice->GetOutputMatrix(mixer.master, 1, 2, read);
	CHECK(read[0] == 0.8f && read[1] == 0.2f);
	CHECK(FAILED(voice->SetOutputMatrix(nullptr, 2, 2, matrix)));
}

void testChannelLayouts()
{
	g_test = "layouts";
	const DWORD masks[] = { 0x4, 0x3, 0x33, 0x3F, 0x63F };
	const UINT32 counts[] = { 1, 2, 4, 6, 8 };
	for (int i = 0; i < 5; ++i)
	{
		Mixer mixer(counts[i]);
		DWORD mask = 0;
		mixer.master->GetChannelMask(&mask);
		CHECK(mask == masks[i]);
		XAUDIO2_VOICE_DETAILS details = {};
		mixer.master->GetVoiceDetails(&details);
		CHECK(details.InputChannels == counts[i] && details.InputSampleRate == RATE);
		// A stereo sound without a matrix stays on the front pair.
		IXAudio2SourceVoice *voice = mixer.voice(2);
		std::vector<int16_t> samples(2 * 1000);
		for (size_t f = 0; f < 1000; ++f)
		{
			samples[2 * f] = 16384;
			samples[2 * f + 1] = 8192;
		}
		const XAUDIO2_BUFFER b = buffer(samples);
		voice->SubmitSourceBuffer(&b);
		voice->Start();
		const std::vector<float> out = mixer.run(100);
		if (counts[i] == 1)
			CHECK_NEAR(out[50], 0.375, 1e-6);
		else
		{
			CHECK_NEAR(out[50 * counts[i]], 0.5, 1e-6);
			CHECK_NEAR(out[50 * counts[i] + 1], 0.25, 1e-6);
			for (UINT32 c = 2; c < counts[i]; ++c)
				CHECK(out[50 * counts[i] + c] == 0.0f);
		}
	}
}

// An output whose device cannot be opened, as on a computer without sound.
struct NoDevice : SoftwareAudio::Output
{
	bool hasDefault;
	explicit NoDevice(bool has) : hasDefault(has) {}
	bool defaultChannels(UINT32 &channels) override
	{
		channels = 2;
		return hasDefault;
	}
	bool start(UINT32, UINT32, Render, void *) override { return false; }
	void stop() override {}
};

void testNoDevice()
{
	g_test = "no device";
	for (const bool hasDefault : { false, true })
	{
		IXAudio2 *engine = SoftwareAudio::createEngine(std::make_unique<NoDevice>(hasDefault));
		IXAudio2MasteringVoice *master = nullptr;
		CHECK(FAILED(engine->CreateMasteringVoice(&master, XAUDIO2_DEFAULT_CHANNELS, RATE)));
		CHECK(master == nullptr);
		IXAudio2SourceVoice *voice = nullptr;
		WAVEFORMATEX format = { WAVE_FORMAT_PCM, 1, RATE, RATE * 2, 2, 16, 0 };
		CHECK(FAILED(engine->CreateSourceVoice(&voice, &format)));
		engine->Release();
	}
}

}	// namespace

int main()
{
	testLevelsAndDefaultMatrix();
	testResampling();
	testFrequencyRatio();
	testLoops();
	testQueueAndFlush();
	testRampAndLimit();
	testSumAndSubmix();
	testDestroyInCallback();
	testThreads();
	testSpatial();
	testPanorama();
	testChannelLayouts();
	testNoDevice();
	std::printf("SoftwareAudioTests: %d checks, %d failed\n", g_checks, g_failures);
	return g_failures == 0 ? 0 : 1;
}
