// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioSoundRenderer.h"

#include "ActiveSound.h"
#include "Algo/StableSort.h"
#include "Algo/Transform.h"
#include "Audio.h"
#include "AudioDevice.h"
#include "AudioDeviceManager.h"
#include "AudioMixerDevice.h"
#include "AudioMixerPlatformNonRealtime.h"
#include "AudioMixerSubmix.h"
#include "AudioThread.h"
#include "Components/AudioComponent.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformTime.h"
#include "ISubmixBufferListener.h"
#include "Memory/SharedBuffer.h"
#include "Misc/ScopeLock.h"
#include "ObjectTools.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundWave.h"
#include "UObject/Package.h"

namespace Audio::AnalysisSubsystem
{
	namespace Private
	{
		// Frames per render block: the quantum of start and parameter-event times. 5.3 ms at 48 kHz.
		constexpr int32 RenderBlockFrames = 256;

		// The longest a stopped sound is rendered for while its device is released: far more than a stop fade takes.
		constexpr double MaxDrainSeconds = 1.0;
	}

	/** Copies what the device's main submix outputs. Registered on that one submix, so it hears nothing else. */
	class FRenderCapture : public ISubmixBufferListener
	{
	public:
		virtual void OnNewSubmixBuffer(const USoundSubmix* OwningSubmix, float* AudioData, int32 NumSamples, int32 InNumChannels, const int32 InSampleRate, double AudioClock) override
		{
			FScopeLock Lock(&CriticalSection);
			NumChannels = InNumChannels;
			SampleRate = InSampleRate;
			Samples.Append(AudioData, NumSamples);
		}

		// Keeps the submix from disabling itself during silence, which would leave gaps in the render.
		virtual bool IsRenderingAudio() const override
		{
			return true;
		}

		virtual const FString& GetListenerName() const override
		{
			static const FString Name = TEXT("AudioAnalysisSubsystem render capture");
			return Name;
		}

		int64 GetNumFrames() const
		{
			FScopeLock Lock(&CriticalSection);
			return NumChannels > 0 ? Samples.Num() / NumChannels : 0;
		}

		int32 GetNumChannels() const
		{
			FScopeLock Lock(&CriticalSection);
			return NumChannels;
		}

		int32 GetSampleRate() const
		{
			FScopeLock Lock(&CriticalSection);
			return SampleRate;
		}

		Audio::FAlignedFloatBuffer TakeSamples(int64 NumFrames)
		{
			FScopeLock Lock(&CriticalSection);
			Samples.SetNum(FMath::Min<int64>(Samples.Num(), NumFrames * NumChannels), EAllowShrinking::No);
			return MoveTemp(Samples);
		}

	private:
		mutable FCriticalSection CriticalSection;
		Audio::FAlignedFloatBuffer Samples;
		int32 NumChannels = 0;
		int32 SampleRate = 0;
	};

	FSoundRender::FSoundRender(USoundBase& InSound, const FAudioRenderSettings& InSettings)
		: Sound(&InSound)
		, Settings(InSettings)
	{
		AddParameterObjects(Settings, ParameterObjects);
		if (!Start())
		{
			Stop();
		}
	}

	FSoundRender::~FSoundRender()
	{
		Stop();
	}

	bool FSoundRender::Start()
	{
		FAudioDeviceManager* DeviceManager = FAudioDeviceManager::Get();
		if (!DeviceManager)
		{
			Fail(TEXT("couldn't render: audio is disabled"));
			return false;
		}

		FAudioDeviceParams Params;
		Params.Scope = EAudioDeviceScope::Unique;
		Params.RenderMode = Audio::EDeviceRenderMode::Deterministic;
		Params.BufferSizeOverride = Private::RenderBlockFrames;
		DeviceHandle = DeviceManager->RequestAudioDevice(Params);
		if (!DeviceHandle.IsValid() || DeviceHandle->GetRenderMode() != Audio::EDeviceRenderMode::Deterministic)
		{
			Fail(TEXT("couldn't render: no Deterministic audio device could be created"));
			return false;
		}

		// The non-realtime renderer is the only mixer platform that reports itself non-realtime.
		MixerDevice = static_cast<Audio::FMixerDevice*>(DeviceHandle.GetAudioDevice());
		Audio::IAudioMixerPlatformInterface* PlatformInterface = MixerDevice->GetAudioMixerPlatform();
		if (!PlatformInterface || !PlatformInterface->IsNonRealtime())
		{
			Fail(TEXT("couldn't render: the audio device isn't using the non-realtime renderer"));
			return false;
		}
		Platform = static_cast<Audio::FMixerPlatformNonRealtime*>(PlatformInterface);

		// Otherwise the Update the engine runs on every device each tick would render a tick's worth of audio, and would
		// land between this render's own Update and RenderAudio calls, holding back a batch of source commands.
		Platform->SetRenderOnRequestOnly(true);
		DeviceManager->SetDeviceUpdatedByManager(DeviceHandle.GetDeviceID(), false);

		MainSubmix = MixerDevice->GetMainSubmix().Pin();
		if (!MainSubmix.IsValid())
		{
			Fail(TEXT("couldn't render: the audio device has no main submix"));
			return false;
		}

		// Frames are counted at the mixer's rate, which the capture records at. RenderAudio counts time at the platform's
		// rate, which differs from it while au.nrt.UseDeviceSampleRate is 0, so a block's length in seconds uses that rate
		// to render exactly one block per call.
		DeviceSampleRate = static_cast<float>(MixerDevice->GetDeviceSampleRate());
		BlockFrames = MixerDevice->GetNumOutputFrames();
		const int32 PlatformSampleRate = Platform->GetPlatformDeviceInfo().SampleRate;
		BlockSeconds = static_cast<double>(BlockFrames) / (PlatformSampleRate > 0 ? PlatformSampleRate : DeviceSampleRate);

		// A duration under half a frame is still a duration, not the 0 that means "until the sound finishes".
		DurationFrames = Settings.DurationSeconds > 0.f ? FMath::Max<int64>(1, FMath::RoundToInt64(static_cast<double>(Settings.DurationSeconds) * DeviceSampleRate)) : 0;
		TailFrames = FMath::RoundToInt64(static_cast<double>(Settings.TailSeconds) * DeviceSampleRate);
		MaxFrames = FMath::RoundToInt64(static_cast<double>(FAudioRenderSettings::MaxRenderSeconds) * DeviceSampleRate);

		// Sorted by time before the times are rounded to frames, so events in one frame still apply in time order. An event
		// in the last fraction of a frame before DurationSeconds goes in the last frame before the sound stops.
		TArray<const FAudioRenderParameterEvent*> SortedEvents;
		Algo::Transform(Settings.ParameterEvents, SortedEvents, [](const FAudioRenderParameterEvent& Event) { return &Event; });
		Algo::StableSortBy(SortedEvents, [](const FAudioRenderParameterEvent* Event) { return Event->TimeSeconds; });
		for (const FAudioRenderParameterEvent* Event : SortedEvents)
		{
			int64 EventFrame = FMath::FloorToInt64(static_cast<double>(Event->TimeSeconds) * DeviceSampleRate);
			if (DurationFrames > 0)
			{
				EventFrame = FMath::Min(EventFrame, DurationFrames - 1);
			}
			PendingEvents.Emplace(EventFrame, Event->Parameter);
		}

		Capture = MakeShared<FRenderCapture, ESPMode::ThreadSafe>();
		MainSubmix->RegisterBufferListener(Capture.ToSharedRef());

		if (Settings.bBypassMainSubmixEffects)
		{
			// Queued for the render thread, which is this one, so it applies before the first block.
			MixerDevice->ClearSubmixEffects(&MixerDevice->GetMainSubmixObject());
		}

		// A new device's listener is already at the origin facing +X, which is what a spatialized render expects.

		Component.Reset(NewObject<UAudioComponent>(GetTransientPackage()));
		Component->bAutoActivate = false;
		Component->bAllowSpatialization = Settings.bSpatialize;
		if (Settings.bSpatialize)
		{
			Component->SetWorldTransform(Settings.SourceTransform);
		}
		Component->AudioDeviceID = DeviceHandle.GetDeviceID();
		Component->SetSound(Sound.Get());
		if (!Settings.Parameters.IsEmpty())
		{
			Component->SetParameters(CopyTemp(Settings.Parameters));
		}
		Component->Play();
		return true;
	}

	FSoundRender::EState FSoundRender::Render(double DeadlineSeconds)
	{
		while (State == EState::Rendering)
		{
			const int64 Frame = GetNumCapturedFrames();
			if (bSoundStopped && Frame >= EndFrame)
			{
				State = EState::Finished;
				break;
			}

			// Every event before DurationFrames is due in a block that starts before it, so none is left when the sound stops.
			int32 FirstEventAppliedNow = INDEX_NONE;
			if (!bSoundStopped)
			{
				if (DurationFrames > 0 && Frame >= DurationFrames)
				{
					Component->Stop();
					bSoundStopped = true;
					EndFrame = DurationFrames + TailFrames;
				}
				else
				{
					FirstEventAppliedNow = ApplyDueParameterEvents(Frame);
				}
			}

			MixerDevice->Update(true);

			if (!bSoundStopped)
			{
				const bool bIsActive = IsSoundActive();
				bSoundStarted |= bIsActive;
				if (!bSoundStarted)
				{
					// Play adds the active sound before the first Update, so one that isn't there never played.
					Fail(TEXT("didn't play (check its concurrency, and that it has something to play)"));
					break;
				}
				if (!bIsActive)
				{
					// An event applied in this step went to a sound that had already finished in the previous block.
					const int32 MissedEvent = FirstEventAppliedNow != INDEX_NONE ? FirstEventAppliedNow : (NextEvent < PendingEvents.Num() ? NextEvent : INDEX_NONE);
					if (MissedEvent != INDEX_NONE)
					{
						Fail(FString::Printf(TEXT("finished after %.3f s, before its parameter event at %.3f s"),
							Frame / DeviceSampleRate, PendingEvents[MissedEvent].Key / DeviceSampleRate));
						break;
					}
					// With a duration, the render keeps its length and ends in silence.
					if (DurationFrames == 0)
					{
						bSoundStopped = true;
						EndFrame = Frame + TailFrames;
						continue;
					}
				}
				if (DurationFrames == 0 && Frame + TailFrames >= MaxFrames)
				{
					Fail(FString::Printf(TEXT("didn't finish within %g s; set DurationSeconds to render part of it"), FAudioRenderSettings::MaxRenderSeconds - Settings.TailSeconds));
					break;
				}
			}

			Platform->RenderAudio(BlockSeconds);

			if (GetNumCapturedFrames() <= Frame)
			{
				Fail(TEXT("couldn't render: the audio device rendered nothing"));
				break;
			}

			if (FPlatformTime::Seconds() >= DeadlineSeconds)
			{
				break;
			}
		}

		if (State != EState::Rendering)
		{
			// Done with the device; the samples stay with the capture.
			Stop();
		}
		return State;
	}

	int32 FSoundRender::ApplyDueParameterEvents(int64 Frame)
	{
		// Applied at the start of the block that contains the event's time.
		const int32 FirstEvent = NextEvent;
		for (; NextEvent < PendingEvents.Num() && PendingEvents[NextEvent].Key < Frame + BlockFrames; ++NextEvent)
		{
			FAudioParameter& Parameter = PendingEvents[NextEvent].Value;
			if (Parameter.ParamType == EAudioParameterType::Trigger)
			{
				Component->SetTriggerParameter(Parameter.ParamName);
			}
			else
			{
				Component->SetParameter(MoveTemp(Parameter));
			}
		}
		return NextEvent > FirstEvent ? FirstEvent : INDEX_NONE;
	}

	bool FSoundRender::IsSoundActive() const
	{
		// Without an audio thread, this thread owns the device's active sounds.
		const uint64 ComponentID = Component->GetAudioComponentID();
		for (const FActiveSound* ActiveSound : MixerDevice->GetActiveSounds())
		{
			if (ActiveSound && ActiveSound->GetAudioComponentID() == ComponentID)
			{
				return true;
			}
		}
		return false;
	}

	void FSoundRender::Fail(FString&& InProblem)
	{
		State = EState::Failed;
		Problem = MoveTemp(InProblem);
	}

	void FSoundRender::Stop()
	{
		if (Component.IsValid())
		{
			Component->Stop();

			// Releasing the device flushes its source commands, and waits a second for a render thread to do it if any
			// are queued, but only this thread renders the device. So render until the stopped sound and its sources are
			// gone, plus the block that processes their release. The capture keeps these blocks; the render's end frame
			// leaves them out.
			if (MixerDevice && Platform)
			{
				const int32 MaxDrainBlocks = FMath::CeilToInt32(Private::MaxDrainSeconds / BlockSeconds);
				for (int32 Block = 0; Block < MaxDrainBlocks; ++Block)
				{
					MixerDevice->Update(true);
					const bool bIsReleased = !IsSoundActive() && MixerDevice->GetNumActiveSources() == 0;
					Platform->RenderAudio(BlockSeconds);
					if (bIsReleased)
					{
						break;
					}
				}
			}

			Component->MarkAsGarbage();
			Component.Reset();
		}
		if (MainSubmix.IsValid() && Capture.IsValid())
		{
			MainSubmix->UnregisterBufferListener(Capture.ToSharedRef());
		}
		MainSubmix.Reset();
		Platform = nullptr;
		MixerDevice = nullptr;
		DeviceHandle.Reset();
	}

	int64 FSoundRender::GetNumCapturedFrames() const
	{
		return Capture.IsValid() ? Capture->GetNumFrames() : 0;
	}

	Audio::FAlignedFloatBuffer FSoundRender::TakeSamples()
	{
		check(State == EState::Finished);
		return Capture->TakeSamples(EndFrame);
	}

	int32 FSoundRender::GetNumChannels() const
	{
		return Capture.IsValid() ? Capture->GetNumChannels() : 0;
	}

	int32 FSoundRender::GetSampleRate() const
	{
		return Capture.IsValid() ? Capture->GetSampleRate() : 0;
	}

	FString MakeRenderName(const USoundBase& Sound)
	{
		// Leaves room in an FName for a numbered suffix. A transient sound's name can hold characters an asset name can't.
		constexpr int32 MaxNameLength = NAME_SIZE - 16;
		return ObjectTools::SanitizeObjectName(FString::Printf(TEXT("R_%s"), *Sound.GetName())).Left(MaxNameLength);
	}

	void AddParameterObjects(const FAudioRenderSettings& Settings, TArray<TStrongObjectPtr<UObject>>& OutObjects)
	{
		auto AddObjects = [&OutObjects](const FAudioParameter& Parameter)
		{
			if (Parameter.ObjectParam)
			{
				OutObjects.Emplace(Parameter.ObjectParam.Get());
			}
			for (const TObjectPtr<UObject>& Object : Parameter.ArrayObjectParam)
			{
				if (Object)
				{
					OutObjects.Emplace(Object.Get());
				}
			}
		};
		for (const FAudioParameter& Parameter : Settings.Parameters)
		{
			AddObjects(Parameter);
		}
		for (const FAudioRenderParameterEvent& Event : Settings.ParameterEvents)
		{
			AddObjects(Event.Parameter);
		}
	}

	USoundWave* CreateSoundWave(UObject& Outer, FName Name, EObjectFlags Flags, TConstArrayView<float> Samples, int32 NumChannels, int32 SampleRate, FString& OutProblem)
	{
		// Waves with more channels need a speaker layout the render doesn't carry.
		if (NumChannels < 1 || NumChannels > 2)
		{
			OutProblem = FString::Printf(TEXT("rendered %d channels, and Sound Waves can be made only from mono or stereo renders"), NumChannels);
			return nullptr;
		}
		if (SampleRate <= 0)
		{
			OutProblem = FString::Printf(TEXT("rendered at a sample rate of %d"), SampleRate);
			return nullptr;
		}

		const int32 NumFrames = Samples.Num() / NumChannels;
		const int32 NumSamples = NumFrames * NumChannels;
		const int64 NumPcmBytes = static_cast<int64>(NumSamples) * sizeof(int16);
		// SerializeWaveFile's header is 44 bytes, and the file's size is an int32.
		if (NumPcmBytes > MAX_int32 - 44)
		{
			OutProblem = TEXT("rendered more audio than a Sound Wave can hold");
			return nullptr;
		}

		// Clamped before scaling, so a sample far over full scale clips instead of overflowing.
		TArray<int16> Pcm16;
		Pcm16.SetNumUninitialized(NumSamples);
		for (int32 Index = 0; Index < NumSamples; ++Index)
		{
			const float Sample = FMath::IsNaN(Samples[Index]) ? 0.f : FMath::Clamp(Samples[Index], -1.f, 32767.f / 32768.f);
			Pcm16[Index] = static_cast<int16>(FMath::RoundToInt32(Sample * 32768.f));
		}

		TArray<uint8> WaveFile;
		SerializeWaveFile(WaveFile, reinterpret_cast<const uint8*>(Pcm16.GetData()), static_cast<int32>(NumPcmBytes), NumChannels, SampleRate);

		// Set up as the sound factory sets up an imported wave.
		USoundWave* Wave = NewObject<USoundWave>(&Outer, Name, Flags);
		Wave->RawData.UpdatePayload(MakeSharedBufferFromArray(MoveTemp(WaveFile)), Wave);
		Wave->Duration = static_cast<float>(NumFrames) / SampleRate;
		Wave->SetImportedSampleRate(SampleRate);
		Wave->SetSampleRate(SampleRate);
		Wave->NumChannels = NumChannels;
		Wave->TotalSamples = static_cast<float>(NumFrames);
		Wave->InvalidateCompressedData(/*bFreeResources=*/true);
		if (Wave->IsStreaming(nullptr))
		{
			Wave->LoadZerothChunk();
		}
		Wave->PostImport();
		return Wave;
	}
}
