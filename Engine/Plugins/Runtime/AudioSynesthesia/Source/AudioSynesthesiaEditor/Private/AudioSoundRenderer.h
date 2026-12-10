// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AudioAnalysisTypes.h"
#include "AudioDeviceHandle.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "DSP/AlignedBuffer.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "UObject/StrongObjectPtr.h"

class UAudioComponent;
class UObject;
class USoundBase;
class USoundWave;

namespace Audio
{
	class FMixerDevice;
	class FMixerPlatformNonRealtime;
	class FMixerSubmix;
}

namespace Audio::AnalysisSubsystem
{
	class FRenderCapture;

	/**
	 * Renders one sound offline on its own Deterministic audio device, which nothing else updates, renders or plays on.
	 * The device is pumped by hand on the game thread, one Update and one block per step, so the render doesn't depend on
	 * the editor's frame rate and is the same every time. Needs a process with no audio thread, as the editor runs.
	 */
	class FSoundRender
	{
	public:
		enum class EState : uint8
		{
			Rendering,
			Finished,
			Failed,
		};

		/** Settings must already be valid for Sound (see the subsystem's checks). */
		FSoundRender(USoundBase& InSound, const FAudioRenderSettings& InSettings);
		~FSoundRender();

		FSoundRender(const FSoundRender&) = delete;
		FSoundRender& operator=(const FSoundRender&) = delete;

		/** Renders blocks until the render ends or FPlatformTime::Seconds() passes DeadlineSeconds. Always renders at least one block. */
		EState Render(double DeadlineSeconds);

		EState GetState() const
		{
			return State;
		}

		/** Why the render failed, as a clause that follows the sound's name. */
		const FString& GetProblem() const
		{
			return Problem;
		}

		/** The interleaved render, once finished. */
		Audio::FAlignedFloatBuffer TakeSamples();
		int32 GetNumChannels() const;
		int32 GetSampleRate() const;

	private:
		bool Start();
		void Fail(FString&& InProblem);
		// Returns the index of the first event it applied, or INDEX_NONE.
		int32 ApplyDueParameterEvents(int64 Frame);
		bool IsSoundActive() const;
		void Stop();
		int64 GetNumCapturedFrames() const;

		TStrongObjectPtr<USoundBase> Sound;
		FAudioRenderSettings Settings;
		// The objects Settings' parameters refer to, which nothing the collector sees would otherwise keep.
		TArray<TStrongObjectPtr<UObject>> ParameterObjects;

		FAudioDeviceHandle DeviceHandle;
		Audio::FMixerDevice* MixerDevice = nullptr;
		Audio::FMixerPlatformNonRealtime* Platform = nullptr;
		TSharedPtr<Audio::FMixerSubmix, ESPMode::ThreadSafe> MainSubmix;
		TSharedPtr<FRenderCapture, ESPMode::ThreadSafe> Capture;
		TStrongObjectPtr<UAudioComponent> Component;

		EState State = EState::Rendering;
		FString Problem;

		int32 BlockFrames = 0;
		double BlockSeconds = 0.0;
		float DeviceSampleRate = 0.f;

		// Sorted by time, with each event's first frame.
		TArray<TPair<int64, FAudioParameter>> PendingEvents;
		int32 NextEvent = 0;

		bool bSoundStarted = false;
		bool bSoundStopped = false;
		int64 DurationFrames = 0;
		int64 TailFrames = 0;
		int64 MaxFrames = 0;
		int64 EndFrame = 0;
	};

	/** The name a render of Sound gets: R_ and the sound's name, shortened if it's too long for a name. */
	FString MakeRenderName(const USoundBase& Sound);

	/** Adds the objects Settings' parameters and parameter events refer to, for a holder to keep them from collection. */
	void AddParameterObjects(const FAudioRenderSettings& Settings, TArray<TStrongObjectPtr<UObject>>& OutObjects);

	/**
	 * Makes a Sound Wave of interleaved float Samples, stored as 16-bit PCM (clipping anything over full scale) as an import
	 * would store it. Outer is a new package for an asset, or the transient package. Returns nullptr, with the reason in
	 * OutProblem, if the samples can't make a wave.
	 */
	USoundWave* CreateSoundWave(UObject& Outer, FName Name, EObjectFlags Flags, TConstArrayView<float> Samples, int32 NumChannels, int32 SampleRate, FString& OutProblem);
}
