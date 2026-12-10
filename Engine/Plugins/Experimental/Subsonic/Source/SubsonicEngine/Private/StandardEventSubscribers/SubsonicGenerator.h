// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DSP/Filter.h"
#include "DSP/RuntimeResampler.h"
#include "MetasoundGenerator.h"
#include "Sound/SoundGenerator.h"
#include "SubsonicGeneratorSourceParameterStore.h"

#include <atomic>

namespace Audio { class IAudioMixerGeneratorSource; }

namespace UE::Subsonic
{
	class FWaveGenerator;
	struct FSubsonicParameterStore;

	// Wrapper ISoundGenerator that owns either a WaveGenerator or MetsoundGenerator inner generator.
	// Applies DSP (volume, pitch shift, highpass, lowpass) after delegating audio
	//  generation to the inner generator.
	//
	// After initialization, these generators are owned by the audio render thread and should be communicated
	//  with only through SubsonicRelay.
	class FSubsonicGenerator : public ISoundGenerator
	{
	public:
		// Wave path: inner generator is an FWaveGenerator (pure wave player).
		explicit FSubsonicGenerator(TSharedRef<FWaveGenerator> InWave, float InSampleRate);

		// MetaSound path: inner generator is an FMetasoundGenerator (returned by UMetaSoundSource).
		explicit FSubsonicGenerator(ISoundGeneratorPtr InMetaSoundGenerator, float InSampleRate);

		virtual ~FSubsonicGenerator() override;

		//~ Begin ISoundGenerator
		virtual int32 OnGenerateAudio(float* OutAudio, int32 InNumSamples) override;
		virtual int32 GetNumChannels() const override;
		virtual bool IsFinished() const override;
		//~ End ISoundGenerator

		// Audio render thread: apply named parameters from the store to the built-in DSP
		// handlers (Volume, PitchShift, HighpassCutoff, LowpassCutoff, FadeOutTime). Names
		// the graph already exposes are filtered out upstream by FInstanceSources::ApplyParameters,
		// so this method only ever sees DSP entries.
		void ApplyParameters(const FGeneratorSourceParameterStore& Store);

		// Game thread: returns true when the inner MetaSound graph exposes an input vertex with
		// the given (unsanitized) name. Used by the subscriber's bag-split logic to decide
		// whether a built-in DSP name should route to the DSP handler or be forwarded as a
		// graph input via the parameter transmitter. Always false on the wave path or when the
		// graph isn't ready yet.
		bool HasGraphInput(FName Name) const;

		// Associate a GeneratorSource with this generator, so the generator can be in charge of source state
		//  (play, stop, pause, etc.)
		void SetSource(TWeakPtr<Audio::IAudioMixerGeneratorSource> InSource);

		// Start playback via the associated GeneratorSource.
		void Play();

		// Stop playback. If FadeOutTime > 0, begins a fade; otherwise calls Source->Stop() immediately.
		void Stop();

		// Game thread: returns the source weak ptr. An invalid (expired or never-set) weak ptr
		// means the generator is done and the subscriber can safely destroy the source.
		TWeakPtr<Audio::IAudioMixerGeneratorSource> GetSource() const;

	private:
		using FBuiltInParamHandler = void (FSubsonicGenerator::*)(float);
		static const TMap<FName, FBuiltInParamHandler>& GetBuiltInParams();

		// Built-in parameter handlers.
		void SetVolume(float dB);
		void SetPitchShift(float Semitones);
		void SetHighpassCutoff(float FreqHz);
		void SetLowpassCutoff(float FreqHz);
		void SetFadeOutTime(float Seconds);

		// Initializes DSP state (filters, resampler) after InnerGenerator is set.
		void InitDSP();

		ISoundGeneratorPtr InnerGenerator;

		// Non-null for MetaSound path only.
		TWeakPtr<Metasound::FMetasoundGenerator, ESPMode::ThreadSafe> MetaSoundGeneratorWeak;

		// True once the MetaSound graph has been built and its inputs are available.
		// Set via AddGraphSetCallback; always true for wave generators.
		std::atomic<bool> bGraphReady{ false };

		// Handle for the graph-set callback so we can unregister in the destructor.
		FDelegateHandle GraphSetCallbackHandle;

		// Holds the most recent SetParameters payload when the MetaSound graph is not yet ready.
		// Applied and cleared once bGraphReady becomes true. Last-writer-wins.
		TSharedPtr<FGeneratorSourceParameterStore> DeferredParams;

		// Current volume as linear gain. Updated from the "Volume" parameter (interpreted as dB).
		// 0 dB = 1.0 linear (unity gain). Render thread only.
		float VolumeLinear = 1.0f;

		// Cached sample rate from the audio device.
		float SampleRate = 0.0f;

		// DSP processors applied in the signal chain after the inner generator.
		Audio::FBiquadFilter HighpassFilter;
		Audio::FBiquadFilter LowpassFilter;

		// Pitch shifting via resampling.
		TUniquePtr<Audio::FRuntimeResampler> Resampler;
		TArray<float> ResampleInputBuffer;
		bool bPitchShiftActive = false;

		// Fade-out envelope state. Render thread only.
		// FadeGainDelta > 0 means a fade is in progress; FadeGain <= 0 means it has completed.
		float FadeOutTimeSec = 0.0f;
		float FadeGain = 1.0f;
		float FadeGainDelta = 0.0f;

		// Non-owning pointer to the associated GeneratorSource. Set on the game thread
		//  at creation, nulled on the render thread when the generator is done.
		TWeakPtr<Audio::IAudioMixerGeneratorSource> Source;
	};

} // namespace UE::Subsonic
