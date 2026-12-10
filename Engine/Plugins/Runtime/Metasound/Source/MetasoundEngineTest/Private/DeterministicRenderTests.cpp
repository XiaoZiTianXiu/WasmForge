// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITORONLY_DATA

#include "ActiveSound.h"
#include "Audio.h"
#include "AudioDevice.h"
#include "AudioDeviceHandle.h"
#include "AudioDeviceManager.h"
#include "AudioDynamicParameter.h"
#include "AudioMixerDevice.h"
#include "AudioMixerPlatformNonRealtime.h"
#include "AudioMixerSubmix.h"
#include "AudioStreamingCache.h"
#include "Components/AudioComponent.h"
#include "ContentStreaming.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Interfaces/MetasoundOutputFormatInterfaces.h"
#include "Memory/SharedBuffer.h"
#include "MetasoundBuilderSubsystem.h"
#include "MetasoundEngineNodesNames.h"
#include "MetasoundSource.h"
#include "Misc/App.h"
#include "Misc/IQueuedWork.h"
#include "Misc/QueuedThreadPool.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopedCVar.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundCue.h"
#include "Sound/SoundNodeDelay.h"
#include "Sound/SoundNodeDoppler.h"
#include "Sound/SoundNodeWavePlayer.h"
#include "Sound/SoundWave.h"
#include "UObject/StrongObjectPtr.h"

#include <atomic>

// A Deterministic device promises the same samples for the same input, with each sound starting on the block it was
// played in. These tests render a sound twice, each time on a fresh device pumped by hand the way Movie Render Queue
// pumps its own, and check both promises.
namespace AudioDeterministicRenderTest
{
	constexpr int32 BlocksBeforePlay = 2;
	constexpr double SecondsAfterPlay = 1.5;

	// The non-realtime renderer runs at 48 kHz, so a tone at that rate needs no sample rate conversion.
	constexpr int32 ToneSampleRate = 48000;
	constexpr int32 ToneSeconds = 2;

	// Uncompressed, so the default 256 KB stream chunks split it into several, and a play from LongToneStartSeconds
	// seeks to a chunk that nothing has requested yet.
	constexpr int32 LongToneSeconds = 12;
	constexpr float LongToneStartSeconds = 10.0f;
	constexpr uint32 LongToneMinNumChunks = 4;

	// Far from any whole number of blocks, so a device that advances its sounds by the app's delta time instead of
	// the audio it rendered stands out.
	constexpr float UnrelatedAppDeltaSeconds = 0.1f;

	struct FRender
	{
		// Interleaved, recorded from the device's main submix.
		TArray<float> Samples;
		int32 NumChannels = 0;
		int32 BlockFrames = 0;
	};

	struct FDeterministicDevice
	{
		FAudioDeviceHandle Handle;
		Audio::FMixerDevice* MixerDevice = nullptr;
		Audio::FMixerPlatformNonRealtime* Platform = nullptr;
		int32 BlockFrames = 0;
		double BlockSeconds = 0.0;
	};

	static bool RequestDeterministicDevice(FAutomationTestBase& Test, const FString& InName, FDeterministicDevice& OutDevice)
	{
		// The tests update the device and read its sounds on this thread, which only works without an audio thread, as
		// in the editor.
		if (FAudioThread::IsUsingThreadedAudio())
		{
			Test.AddWarning(TEXT("This process runs an audio thread; skipping."));
			return false;
		}

		FAudioDeviceParams Params;
		Params.Scope = EAudioDeviceScope::Unique;
		Params.RenderMode = Audio::EDeviceRenderMode::Deterministic;
		OutDevice.Handle = FAudioDeviceManager::Get()->RequestAudioDevice(Params);
		if (!Test.TestTrue(FString::Printf(TEXT("%s: created a Deterministic audio device"), *InName), OutDevice.Handle.IsValid() && OutDevice.Handle->GetRenderMode() == Audio::EDeviceRenderMode::Deterministic))
		{
			return false;
		}

		// The non-realtime renderer is the only mixer platform that reports itself non-realtime.
		OutDevice.MixerDevice = static_cast<Audio::FMixerDevice*>(OutDevice.Handle.GetAudioDevice());
		Audio::IAudioMixerPlatformInterface* Platform = OutDevice.MixerDevice->GetAudioMixerPlatform();
		if (!Test.TestTrue(FString::Printf(TEXT("%s: the device uses the non-realtime renderer"), *InName), Platform && Platform->IsNonRealtime()))
		{
			return false;
		}
		OutDevice.Platform = static_cast<Audio::FMixerPlatformNonRealtime*>(Platform);

		OutDevice.BlockFrames = OutDevice.MixerDevice->GetNumOutputFrames();
		OutDevice.BlockSeconds = static_cast<double>(OutDevice.BlockFrames) / OutDevice.MixerDevice->GetDeviceSampleRate();
		return true;
	}

	static const FActiveSound* FindActiveSound(const FAudioDevice& InDevice, uint64 InAudioComponentID)
	{
		for (const FActiveSound* ActiveSound : InDevice.GetActiveSounds())
		{
			if (ActiveSound && ActiveSound->GetAudioComponentID() == InAudioComponentID)
			{
				return ActiveSound;
			}
		}
		return nullptr;
	}

	// Built without the cue editor's graph, which playback doesn't need.
	static USoundCue* CreateDelayedWaveCue(USoundWave& InWave, float InDelaySeconds)
	{
		USoundCue* Cue = NewObject<USoundCue>();

		USoundNodeWavePlayer* WavePlayer = NewObject<USoundNodeWavePlayer>(Cue);
		WavePlayer->SetSoundWave(&InWave);

		USoundNodeDelay* Delay = NewObject<USoundNodeDelay>(Cue);
		Delay->DelayMin = InDelaySeconds;
		Delay->DelayMax = InDelaySeconds;
		Delay->ChildNodes.Add(WavePlayer);

		Cue->FirstNode = Delay;
		Cue->AllNodes.Add(Delay);
		Cue->AllNodes.Add(WavePlayer);
		Cue->CacheAggregateValues();
		return Cue;
	}

	// Returns INDEX_NONE if the render is silent.
	int32 FindFirstNonZeroFrame(const FRender& InRender)
	{
		for (int32 SampleIndex = 0; SampleIndex < InRender.Samples.Num(); ++SampleIndex)
		{
			if (InRender.Samples[SampleIndex] != 0.0f)
			{
				return SampleIndex / InRender.NumChannels;
			}
		}
		return INDEX_NONE;
	}

	// With bInEngineTicks, the engine's per-tick update of every device also runs after each block, as it does between
	// the editor ticks a long render spans.
	void RenderBlocks(FAudioDevice& InDevice, Audio::FMixerPlatformNonRealtime& InPlatform, int32 InNumBlocks, double InBlockSeconds, bool bInEngineTicks = false)
	{
		for (int32 BlockIndex = 0; BlockIndex < InNumBlocks; ++BlockIndex)
		{
			InDevice.Update(true);
			InPlatform.RenderAudio(InBlockSeconds);
			if (bInEngineTicks)
			{
				FAudioDeviceManager::Get()->UpdateActiveAudioDevices(true);
			}
		}
	}

	// With bInEngineTicks, the device is left out of the device manager's update, and the engine's per-tick device update
	// runs between blocks (see RenderBlocks).
	bool RenderOnFreshDevice(FAutomationTestBase& Test, const FString& InName, USoundBase& InSound, float InStartSeconds, FRender& OutRender, bool bInEngineTicks = false)
	{
		FDeterministicDevice DeterministicDevice;
		if (!RequestDeterministicDevice(Test, InName, DeterministicDevice))
		{
			return false;
		}
		const FAudioDeviceHandle& Device = DeterministicDevice.Handle;
		Audio::FMixerDevice* MixerDevice = DeterministicDevice.MixerDevice;
		Audio::FMixerPlatformNonRealtime& NonRealtimePlatform = *DeterministicDevice.Platform;

		// Otherwise every Update would also render a tick's worth of audio by itself.
		const FScopedCVar<int32> RenderEveryTick(TEXT("au.nrt.RenderEveryTick"), 0);

		const int32 BlockFrames = DeterministicDevice.BlockFrames;
		const double BlockSeconds = DeterministicDevice.BlockSeconds;
		const int32 BlocksAfterPlay = FMath::CeilToInt32(SecondsAfterPlay / BlockSeconds);

		// A Deterministic device advances its sounds by the audio it rendered, so the editor's frame rate stays out of
		// the render. An app delta time unrelated to the block length checks that.
		const double PreviousDeltaTime = FApp::GetDeltaTime();
		ON_SCOPE_EXIT
		{
			FApp::SetDeltaTime(PreviousDeltaTime);
		};
		FApp::SetDeltaTime(UnrelatedAppDeltaSeconds);

		Audio::FMixerSubmixPtr MainSubmix = MixerDevice->GetMainSubmix().Pin();
		if (!Test.TestTrue(FString::Printf(TEXT("%s: found the device's main submix"), *InName), MainSubmix.IsValid()))
		{
			return false;
		}

		FAudioDeviceManager::Get()->SetDeviceUpdatedByManager(Device.GetDeviceID(), !bInEngineTicks);

		MainSubmix->OnStartRecordingOutput(static_cast<float>((BlocksBeforePlay + BlocksAfterPlay) * BlockSeconds));
		RenderBlocks(*MixerDevice, NonRealtimePlatform, BlocksBeforePlay, BlockSeconds, bInEngineTicks);

		TStrongObjectPtr<UAudioComponent> Component(NewObject<UAudioComponent>());
		Component->bAutoActivate = false;
		Component->bAllowSpatialization = false;
		Component->AudioDeviceID = Device.GetDeviceID();
		Component->SetSound(&InSound);
		Component->Play(InStartSeconds);

		RenderBlocks(*MixerDevice, NonRealtimePlatform, BlocksAfterPlay, BlockSeconds, bInEngineTicks);

		float RecordedNumChannels = 0.0f;
		float RecordedSampleRate = 0.0f;
		const Audio::FAlignedFloatBuffer& Recording = MainSubmix->OnStopRecordingOutput(RecordedNumChannels, RecordedSampleRate);
		OutRender.Samples = TArray<float>(Recording.GetData(), Recording.Num());
		OutRender.NumChannels = static_cast<int32>(RecordedNumChannels);
		OutRender.BlockFrames = BlockFrames;

		Component->Stop();

		const int32 ExpectedNumFrames = (BlocksBeforePlay + BlocksAfterPlay) * BlockFrames;
		const int32 RecordedNumFrames = OutRender.NumChannels > 0 ? OutRender.Samples.Num() / OutRender.NumChannels : 0;
		return Test.TestEqual(FString::Printf(TEXT("%s: recorded one block per render call"), *InName), RecordedNumFrames, ExpectedNumFrames);
	}

	void TestRendersRepeatably(FAutomationTestBase& Test, USoundBase& InSound, float InStartSeconds = 0.0f)
	{
		constexpr int32 NumRenders = 2;
		FRender Renders[NumRenders];
		for (int32 RenderIndex = 0; RenderIndex < NumRenders; ++RenderIndex)
		{
			const FString Name = FString::Printf(TEXT("Render %d"), RenderIndex + 1);
			FRender& Render = Renders[RenderIndex];
			if (!RenderOnFreshDevice(Test, Name, InSound, InStartSeconds, Render))
			{
				return;
			}

			const int32 PlayFrame = BlocksBeforePlay * Render.BlockFrames;
			const int32 FirstNonZeroFrame = FindFirstNonZeroFrame(Render);
			Test.TestTrue(
				FString::Printf(TEXT("%s: the sound starts in the block it was played in, frames %d to %d (first non-zero frame: %d; -1 means silent)"),
					*Name, PlayFrame, PlayFrame + Render.BlockFrames - 1, FirstNonZeroFrame),
				FirstNonZeroFrame >= PlayFrame && FirstNonZeroFrame < PlayFrame + Render.BlockFrames);
		}

		const FRender& First = Renders[0];
		const FRender& Second = Renders[1];
		if (!Test.TestEqual(TEXT("Both renders have the same length"), First.Samples.Num(), Second.Samples.Num()))
		{
			return;
		}

		int32 FirstDifferentFrame = INDEX_NONE;
		for (int32 SampleIndex = 0; SampleIndex < First.Samples.Num(); ++SampleIndex)
		{
			if (FMemory::Memcmp(&First.Samples[SampleIndex], &Second.Samples[SampleIndex], sizeof(float)) != 0)
			{
				FirstDifferentFrame = SampleIndex / First.NumChannels;
				break;
			}
		}
		Test.TestEqual(TEXT("The renders are bit-identical (first differing frame; -1 means none)"), FirstDifferentFrame, INDEX_NONE);
	}

	struct FMonoSourceBuilder
	{
		UMetaSoundSourceBuilder* Builder = nullptr;
		FMetaSoundBuilderNodeOutputHandle OnPlayOutput;
		FMetaSoundBuilderNodeInputHandle AudioOutInput;
	};

	// Not one-shot, so the MetaSound plays for the whole render.
	bool CreateMonoSourceBuilder(FAutomationTestBase& Test, FName InBuilderName, FMonoSourceBuilder& OutSource)
	{
		FMetaSoundBuilderNodeInputHandle OnFinishedInput;
		TArray<FMetaSoundBuilderNodeInputHandle> AudioOutNodeInputs;
		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		constexpr bool bIsOneShot = false;
		OutSource.Builder = UMetaSoundBuilderSubsystem::GetChecked().CreateSourceBuilder(
			InBuilderName,
			OutSource.OnPlayOutput,
			OnFinishedInput,
			AudioOutNodeInputs,
			Result,
			EMetaSoundOutputAudioFormat::Mono,
			bIsOneShot);
		if (!OutSource.Builder)
		{
			Test.AddError(TEXT("Failed to create a MetaSound source builder"));
			return false;
		}

		if (!Test.TestTrue(TEXT("Created a mono MetaSound source builder"), Result == EMetaSoundBuilderResult::Succeeded && AudioOutNodeInputs.Num() == 1))
		{
			return false;
		}

		OutSource.AudioOutInput = AudioOutNodeInputs[0];
		return true;
	}

	UMetaSoundSource* CreateSineMetaSound(FAutomationTestBase& Test)
	{
		FMonoSourceBuilder Source;
		if (!CreateMonoSourceBuilder(Test, "Deterministic Render Test", Source))
		{
			return nullptr;
		}
		UMetaSoundSourceBuilder* Builder = Source.Builder;
		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;

		const FMetaSoundNodeHandle Oscillator = Builder->AddNodeByClassName({ "UE", "Sine", "Audio" }, Result);
		if (!Test.TestTrue(TEXT("Added a sine oscillator"), Result == EMetaSoundBuilderResult::Succeeded))
		{
			return nullptr;
		}

		const FMetaSoundBuilderNodeOutputHandle OscillatorAudio = Builder->FindNodeOutputByName(Oscillator, "Audio", Result);
		if (!Test.TestTrue(TEXT("Found the oscillator's audio output"), Result == EMetaSoundBuilderResult::Succeeded))
		{
			return nullptr;
		}

		Builder->ConnectNodes(OscillatorAudio, Source.AudioOutInput, Result);
		if (!Test.TestTrue(TEXT("Connected the oscillator to the MetaSound's output"), Result == EMetaSoundBuilderResult::Succeeded))
		{
			return nullptr;
		}

		return Cast<UMetaSoundSource>(Builder->BuildNewMetaSound("DeterministicRenderTestSine").GetObject());
	}

	// A wave player decodes inside the MetaSound's own render, not in the source's decode task.
	UMetaSoundSource* CreateWavePlayerMetaSound(FAutomationTestBase& Test, USoundWave& InWave, float InStartSeconds)
	{
		FMonoSourceBuilder Source;
		if (!CreateMonoSourceBuilder(Test, "Deterministic Render Test Wave Player", Source))
		{
			return nullptr;
		}
		UMetaSoundSourceBuilder* Builder = Source.Builder;
		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;

		const FMetaSoundNodeHandle Player = Builder->AddNodeByClassName({ Metasound::EngineNodes::Namespace, "Wave Player", Metasound::EngineNodes::MonoVariant }, Result);
		if (!Test.TestTrue(TEXT("Added a mono wave player"), Result == EMetaSoundBuilderResult::Succeeded))
		{
			return nullptr;
		}

		Builder->SetNodeInputDefault(Player, "Wave Asset", static_cast<UObject*>(&InWave), Result);
		if (!Test.TestTrue(TEXT("Set the wave player's wave"), Result == EMetaSoundBuilderResult::Succeeded))
		{
			return nullptr;
		}

		Builder->SetNodeInputDefault(Player, "Start Time", InStartSeconds, Result);
		if (!Test.TestTrue(TEXT("Set the wave player's start time"), Result == EMetaSoundBuilderResult::Succeeded))
		{
			return nullptr;
		}

		const FMetaSoundBuilderNodeInputHandle PlayInput = Builder->FindNodeInputByName(Player, "Play", Result);
		if (!Test.TestTrue(TEXT("Found the wave player's play input"), Result == EMetaSoundBuilderResult::Succeeded))
		{
			return nullptr;
		}

		Builder->ConnectNodes(Source.OnPlayOutput, PlayInput, Result);
		if (!Test.TestTrue(TEXT("Connected the MetaSound's On Play to the wave player"), Result == EMetaSoundBuilderResult::Succeeded))
		{
			return nullptr;
		}

		const FMetaSoundBuilderNodeOutputHandle PlayerAudio = Builder->FindNodeOutputByName(Player, "Out Mono", Result);
		if (!Test.TestTrue(TEXT("Found the wave player's audio output"), Result == EMetaSoundBuilderResult::Succeeded))
		{
			return nullptr;
		}

		Builder->ConnectNodes(PlayerAudio, Source.AudioOutInput, Result);
		if (!Test.TestTrue(TEXT("Connected the wave player to the MetaSound's output"), Result == EMetaSoundBuilderResult::Succeeded))
		{
			return nullptr;
		}

		return Cast<UMetaSoundSource>(Builder->BuildNewMetaSound("DeterministicRenderTestWavePlayer").GetObject());
	}

	// A cosine, so the first sample is already non-zero.
	USoundWave* CreateToneWave(ESoundWaveLoadingBehavior InLoadingBehavior, int32 InSeconds = ToneSeconds, bool bInUncompressed = false)
	{
		const int32 NumFrames = ToneSampleRate * InSeconds;
		TArray<int16> Samples;
		Samples.SetNumUninitialized(NumFrames);
		for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
		{
			Samples[FrameIndex] = static_cast<int16>(8192.0f * FMath::Cos(UE_TWO_PI * 440.0f * static_cast<float>(FrameIndex) / ToneSampleRate));
		}

		TArray<uint8> WaveFile;
		SerializeWaveFile(WaveFile, reinterpret_cast<const uint8*>(Samples.GetData()), Samples.Num() * static_cast<int32>(sizeof(int16)), 1, ToneSampleRate);

		USoundWave* Wave = NewObject<USoundWave>();
		Wave->LoadingBehavior = InLoadingBehavior;
		Wave->RawData.UpdatePayload(FSharedBuffer::Clone(WaveFile.GetData(), WaveFile.Num()));
		Wave->SetImportedSampleRate(ToneSampleRate);
		Wave->SetSampleRate(ToneSampleRate);
		Wave->NumChannels = 1;
		Wave->TotalSamples = NumFrames;
		Wave->Duration = InSeconds;
		if (bInUncompressed)
		{
			Wave->SetSoundAssetCompressionType(ESoundAssetCompressionType::PCM);
		}
		Wave->InvalidateCompressedData();

		// Leaves the wave as a loaded asset would be: platform data built, nothing of it in the stream cache yet.
		Wave->CachePlatformData();

		return Wave;
	}

	bool IsAudioEnabled(FAutomationTestBase& Test)
	{
		if (!FAudioDeviceManager::Get())
		{
			Test.AddWarning(TEXT("Audio is disabled in this process; skipping."));
			return false;
		}
		return true;
	}

	constexpr uint32 BlockerTimeoutMs = 10000;
	constexpr double BlockerStartTimeoutSeconds = 2.0;

	// Holds a thread pool worker until released. It gives up after BlockerTimeoutMs, so a wait that needs a free
	// worker fails the test instead of hanging it.
	class FThreadPoolWorkerBlocker final : public IQueuedWork
	{
	public:
		FThreadPoolWorkerBlocker(FEvent& InRelease, std::atomic<int32>& InNumStarted, std::atomic<int32>& InNumGaveUp)
			: Release(InRelease)
			, NumStarted(InNumStarted)
			, NumGaveUp(InNumGaveUp)
		{
		}

		virtual void DoThreadedWork() override
		{
			++NumStarted;
			if (!Release.Wait(BlockerTimeoutMs))
			{
				++NumGaveUp;
			}
			Finished->Trigger();
		}

		virtual void Abandon() override
		{
			Finished->Trigger();
		}

		void WaitUntilFinished()
		{
			Finished->Wait();
		}

	private:
		FEvent& Release;
		std::atomic<int32>& NumStarted;
		std::atomic<int32>& NumGaveUp;
		FEventRef Finished{ EEventMode::ManualReset };
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeterministicRenderMetaSoundSourceTest,
	"Audio.Mixer.DeterministicRender.MetaSoundSource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioDeterministicRenderMetaSoundSourceTest::RunTest(const FString& Parameters)
{
	using namespace AudioDeterministicRenderTest;

	if (!IsAudioEnabled(*this))
	{
		return true;
	}

	TStrongObjectPtr<UMetaSoundSource> MetaSound(CreateSineMetaSound(*this));
	if (!TestNotNull(TEXT("Built a MetaSound source"), MetaSound.Get()))
	{
		return false;
	}

	TestRendersRepeatably(*this, *MetaSound);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeterministicRenderSoundWaveTest,
	"Audio.Mixer.DeterministicRender.SoundWave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioDeterministicRenderSoundWaveTest::RunTest(const FString& Parameters)
{
	using namespace AudioDeterministicRenderTest;

	if (!IsAudioEnabled(*this))
	{
		return true;
	}

	TStrongObjectPtr<USoundWave> Wave(CreateToneWave(ESoundWaveLoadingBehavior::ForceInline));
	TestRendersRepeatably(*this, *Wave);
	return true;
}

namespace AudioDeterministicRenderTest
{
	// Renders the tone once as one tick would, and once with the engine's per-tick device update after every block, as a
	// render spread over many editor ticks gets. Returns false if either render failed.
	bool RenderWithAndWithoutEngineTicks(FAutomationTestBase& Test, FRender& OutPlain, FRender& OutWithEngineTicks)
	{
		TStrongObjectPtr<USoundWave> Wave(CreateToneWave(ESoundWaveLoadingBehavior::ForceInline));
		constexpr bool bEngineTicks = true;
		return RenderOnFreshDevice(Test, TEXT("Without engine ticks"), *Wave, 0.0f, OutPlain)
			&& Test.TestTrue(TEXT("The render without engine ticks has the tone"), FindFirstNonZeroFrame(OutPlain) != INDEX_NONE)
			&& RenderOnFreshDevice(Test, TEXT("With engine ticks"), *Wave, 0.0f, OutWithEngineTicks, bEngineTicks)
			&& Test.TestEqual(TEXT("Both renders have the same length"), OutWithEngineTicks.Samples.Num(), OutPlain.Samples.Num());
	}
}

// A device the device manager doesn't update renders the same whether or not engine ticks fall between its holder's
// renders.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeterministicRenderNotUpdatedByManagerTest,
	"Audio.Mixer.DeterministicRender.NotUpdatedByManager",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioDeterministicRenderNotUpdatedByManagerTest::RunTest(const FString& Parameters)
{
	using namespace AudioDeterministicRenderTest;

	if (!IsAudioEnabled(*this))
	{
		return true;
	}

	const FScopedCVar<bool> AllowNotUpdatedByManager(TEXT("au.AllowDevicesNotUpdatedByManager"), true);
	FRender Plain;
	FRender WithEngineTicks;
	if (RenderWithAndWithoutEngineTicks(*this, Plain, WithEngineTicks))
	{
		TestTrue(TEXT("Engine ticks between the holder's renders don't change the render"), Plain.Samples == WithEngineTicks.Samples);
	}
	return true;
}

// The killswitch's case: with the engine updating the device between its holder's renders as well, a batch of source
// commands is held back, so the render changes.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeterministicRenderEngineTicksChangeRenderWhenManagerUpdatesAllTest,
	"Audio.Mixer.DeterministicRender.EngineTicksChangeRenderWhenManagerUpdatesAll",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioDeterministicRenderEngineTicksChangeRenderWhenManagerUpdatesAllTest::RunTest(const FString& Parameters)
{
	using namespace AudioDeterministicRenderTest;

	if (!IsAudioEnabled(*this))
	{
		return true;
	}

	const FScopedCVar<bool> AllowNotUpdatedByManager(TEXT("au.AllowDevicesNotUpdatedByManager"), false);
	FRender Plain;
	FRender WithEngineTicks;
	if (RenderWithAndWithoutEngineTicks(*this, Plain, WithEngineTicks))
	{
		TestTrue(TEXT("Engine ticks between the holder's renders change the render"), Plain.Samples != WithEngineTicks.Samples);
	}
	return true;
}

// The manager's list of devices its per-tick update covers: a new device is on it, it can be taken off and put back, the
// killswitch puts every device back, and a released device is gone from the manager.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeterministicRenderUpdatedByManagerListTest,
	"Audio.Mixer.DeterministicRender.UpdatedByManagerList",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioDeterministicRenderUpdatedByManagerListTest::RunTest(const FString& Parameters)
{
	using namespace AudioDeterministicRenderTest;

	if (!IsAudioEnabled(*this))
	{
		return true;
	}

	FDeterministicDevice DeterministicDevice;
	if (!RequestDeterministicDevice(*this, TEXT("Updated-by-manager list"), DeterministicDevice))
	{
		return true;
	}

	const FScopedCVar<bool> AllowNotUpdatedByManager(TEXT("au.AllowDevicesNotUpdatedByManager"), true, TEXT("UpdatedByManagerList"));
	FAudioDeviceManager& DeviceManager = *FAudioDeviceManager::Get();
	const Audio::FDeviceId DeviceID = DeterministicDevice.Handle.GetDeviceID();
	TestTrue(TEXT("A new device is updated by the manager"), DeviceManager.IsDeviceUpdatedByManager(DeviceID));

	DeviceManager.SetDeviceUpdatedByManager(DeviceID, false);
	TestFalse(TEXT("Left out, the device isn't updated by the manager"), DeviceManager.IsDeviceUpdatedByManager(DeviceID));

	{
		const FScopedCVar<bool> Killswitch(TEXT("au.AllowDevicesNotUpdatedByManager"), false, TEXT("UpdatedByManagerListKillswitch"));
		TestTrue(TEXT("With the killswitch at 0, the manager updates every device"), DeviceManager.IsDeviceUpdatedByManager(DeviceID));
	}

	DeviceManager.SetDeviceUpdatedByManager(DeviceID, true);
	TestTrue(TEXT("Put back, the device is updated by the manager again"), DeviceManager.IsDeviceUpdatedByManager(DeviceID));

	DeviceManager.SetDeviceUpdatedByManager(DeviceID, false);
	DeterministicDevice.Handle.Reset();
	TestFalse(TEXT("A released device isn't updated by the manager"), DeviceManager.IsDeviceUpdatedByManager(DeviceID));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeterministicRenderStreamedSoundWaveTest,
	"Audio.Mixer.DeterministicRender.StreamedSoundWave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioDeterministicRenderStreamedSoundWaveTest::RunTest(const FString& Parameters)
{
	using namespace AudioDeterministicRenderTest;

	if (!IsAudioEnabled(*this))
	{
		return true;
	}

	TStrongObjectPtr<USoundWave> Wave(CreateToneWave(ESoundWaveLoadingBehavior::LoadOnDemand));
	if (!TestTrue(TEXT("The wave streams (au.editor.ForceAudioNonStreaming=1 prevents it)"), Wave->IsStreaming()))
	{
		return false;
	}

	TestRendersRepeatably(*this, *Wave);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeterministicRenderStreamedSoundWaveFromStartTimeTest,
	"Audio.Mixer.DeterministicRender.StreamedSoundWaveFromStartTime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioDeterministicRenderStreamedSoundWaveFromStartTimeTest::RunTest(const FString& Parameters)
{
	using namespace AudioDeterministicRenderTest;

	if (!IsAudioEnabled(*this))
	{
		return true;
	}

	constexpr bool bUncompressed = true;
	TStrongObjectPtr<USoundWave> Wave(CreateToneWave(ESoundWaveLoadingBehavior::LoadOnDemand, LongToneSeconds, bUncompressed));
	if (!TestTrue(TEXT("The wave streams (au.editor.ForceAudioNonStreaming=1 prevents it)"), Wave->IsStreaming()))
	{
		return false;
	}
	if (!TestTrue(TEXT("The wave can seek while streaming"), Wave->IsSeekable()))
	{
		return false;
	}
	if (!TestTrue(FString::Printf(TEXT("The wave has at least %u chunks (it has %u)"), LongToneMinNumChunks, Wave->GetNumChunks()), Wave->GetNumChunks() >= LongToneMinNumChunks))
	{
		return false;
	}

	TestRendersRepeatably(*this, *Wave, LongToneStartSeconds);
	return true;
}

// Played from the start, the wave's first chunk is already resident by the time the wave player asks for it, so only a
// seek reliably misses the cache here.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeterministicRenderMetaSoundWavePlayerFromStartTimeTest,
	"Audio.Mixer.DeterministicRender.MetaSoundWavePlayerFromStartTime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioDeterministicRenderMetaSoundWavePlayerFromStartTimeTest::RunTest(const FString& Parameters)
{
	using namespace AudioDeterministicRenderTest;

	if (!IsAudioEnabled(*this))
	{
		return true;
	}

	constexpr bool bUncompressed = true;
	TStrongObjectPtr<USoundWave> Wave(CreateToneWave(ESoundWaveLoadingBehavior::LoadOnDemand, LongToneSeconds, bUncompressed));
	if (!TestTrue(TEXT("The wave streams (au.editor.ForceAudioNonStreaming=1 prevents it)"), Wave->IsStreaming()))
	{
		return false;
	}
	if (!TestTrue(FString::Printf(TEXT("The wave has at least %u chunks (it has %u)"), LongToneMinNumChunks, Wave->GetNumChunks()), Wave->GetNumChunks() >= LongToneMinNumChunks))
	{
		return false;
	}

	TStrongObjectPtr<UMetaSoundSource> MetaSound(CreateWavePlayerMetaSound(*this, *Wave, LongToneStartSeconds));
	if (!TestNotNull(TEXT("Built a wave player MetaSound source"), MetaSound.Get()))
	{
		return false;
	}

	TestRendersRepeatably(*this, *MetaSound);
	return true;
}
namespace AudioDeterministicRenderTest
{
	// Longer than the test renders, so the fade is still running at the end.
	constexpr float FadeSeconds = 10.0f;

	// Pumps a fresh device by hand with a different amount of audio before each Update, including none, and checks how
	// far each Update moves a playing sound: the device delta, the sound's playback time and its component's fade, and the
	// device's global pitch ramp. With bInExpectRenderedTime false, each Update should move it by the app's delta time instead.
	static void TestSoundAdvancesPerUpdate(FAutomationTestBase& Test, bool bInExpectRenderedTime)
	{
		FDeterministicDevice Device;
		if (!RequestDeterministicDevice(Test, TEXT("Device"), Device))
		{
			return;
		}

		const FScopedCVar<int32> RenderEveryTick(TEXT("au.nrt.RenderEveryTick"), 0);

		const double PreviousDeltaTime = FApp::GetDeltaTime();
		ON_SCOPE_EXIT
		{
			FApp::SetDeltaTime(PreviousDeltaTime);
		};
		FApp::SetDeltaTime(UnrelatedAppDeltaSeconds);

		// Looping, so it keeps playing however long the device's blocks are.
		TStrongObjectPtr<USoundWave> Wave(CreateToneWave(ESoundWaveLoadingBehavior::ForceInline));
		Wave->bLooping = true;

		TStrongObjectPtr<UAudioComponent> Component(NewObject<UAudioComponent>());
		Component->bAutoActivate = false;
		Component->bAllowSpatialization = false;
		Component->AudioDeviceID = Device.Handle.GetDeviceID();
		Component->SetSound(Wave.Get());
		Component->Play();
		ON_SCOPE_EXIT
		{
			Component->Stop();
		};

		RenderBlocks(*Device.MixerDevice, *Device.Platform, 1, Device.BlockSeconds);
		Device.MixerDevice->Update(true);

		const uint64 AudioComponentID = Component->GetAudioComponentID();
		if (!Test.TestNotNull(TEXT("The sound is playing on the device"), FindActiveSound(*Device.MixerDevice, AudioComponentID)))
		{
			return;
		}

		Component->AdjustVolume(FadeSeconds, 0.0f, EAudioFaderCurve::Linear);
		Device.MixerDevice->SetGlobalPitchModulation(2.0f, FadeSeconds);
		ON_SCOPE_EXIT
		{
			Device.MixerDevice->SetGlobalPitchModulation(1.0f, 0.0f);
		};
		Device.MixerDevice->Update(true);

		constexpr int32 BlocksPerUpdate[] = { 3, 1, 0, 5 };
		for (const int32 NumBlocks : BlocksPerUpdate)
		{
			const double ClockBefore = Device.MixerDevice->GetAudioClock();
			for (int32 BlockIndex = 0; BlockIndex < NumBlocks; ++BlockIndex)
			{
				Device.Platform->RenderAudio(Device.BlockSeconds);
			}
			const double RenderedSeconds = Device.MixerDevice->GetAudioClock() - ClockBefore;
			Test.TestEqual(FString::Printf(TEXT("%d blocks: rendered %d blocks of audio"), NumBlocks, NumBlocks), RenderedSeconds, NumBlocks * Device.BlockSeconds, 1.0e-9);

			const float ExpectedDelta = bInExpectRenderedTime ? static_cast<float>(RenderedSeconds) : UnrelatedAppDeltaSeconds;

			// Looked up around each update rather than kept, since an update may delete the device's sounds.
			const FActiveSound* ActiveSound = FindActiveSound(*Device.MixerDevice, AudioComponentID);
			if (ActiveSound == nullptr)
			{
				Test.AddError(FString::Printf(TEXT("%d blocks: the sound stopped playing before the update"), NumBlocks));
				return;
			}

			Test.TestTrue(FString::Printf(TEXT("%d blocks: the component's fade is running"), NumBlocks), ActiveSound->ComponentVolumeFader.IsFading());

			// The fade's step depends on how much of it is left, so the expected volume comes from a copy of the fader
			// advanced by the expected delta.
			const float PlaybackTimeBefore = ActiveSound->PlaybackTimeUnscaled;
			Audio::FVolumeFader ExpectedFader = ActiveSound->ComponentVolumeFader;
			ExpectedFader.Update(ExpectedDelta);
			const float GlobalPitchBefore = Device.MixerDevice->GetGlobalPitchScale().GetValue();
			FDynamicParameter ExpectedGlobalPitch = Device.MixerDevice->GetGlobalPitchScale();
			ExpectedGlobalPitch.Update(ExpectedDelta);

			Device.MixerDevice->Update(true);

			ActiveSound = FindActiveSound(*Device.MixerDevice, AudioComponentID);
			if (ActiveSound == nullptr)
			{
				Test.AddError(FString::Printf(TEXT("%d blocks: the sound stopped playing during the update"), NumBlocks));
				return;
			}

			constexpr float Tolerance = 1.0e-5f;
			Test.TestEqual(FString::Printf(TEXT("%d blocks: the device delta time"), NumBlocks), Device.MixerDevice->GetDeviceDeltaTime(), ExpectedDelta, Tolerance);
			Test.TestEqual(FString::Printf(TEXT("%d blocks: how far the sound's playback time moved"), NumBlocks), ActiveSound->PlaybackTimeUnscaled - PlaybackTimeBefore, ExpectedDelta, Tolerance);
			Test.TestEqual(FString::Printf(TEXT("%d blocks: the component's fade volume"), NumBlocks), ActiveSound->ComponentVolumeFader.GetVolume(), ExpectedFader.GetVolume(), 1.0e-6f);

			const float GlobalPitchAfter = Device.MixerDevice->GetGlobalPitchScale().GetValue();
			Test.TestEqual(FString::Printf(TEXT("%d blocks: the global pitch"), NumBlocks), GlobalPitchAfter, ExpectedGlobalPitch.GetValue(), 1.0e-6f);

			if (ExpectedDelta == 0.0f)
			{
				Test.TestEqual(FString::Printf(TEXT("%d blocks: the global pitch ramp holds"), NumBlocks), GlobalPitchAfter, GlobalPitchBefore, 0.0f);
			}
		}

		Test.TestTrue(TEXT("The global pitch ramp ran"), Device.MixerDevice->GetGlobalPitchScale().GetValue() > 1.0f);
	}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeterministicRenderSoundsAdvanceByRenderedTimeTest,
	"Audio.Mixer.DeterministicRender.SoundsAdvanceByRenderedTime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioDeterministicRenderSoundsAdvanceByRenderedTimeTest::RunTest(const FString& Parameters)
{
	using namespace AudioDeterministicRenderTest;

	if (!IsAudioEnabled(*this))
	{
		return true;
	}

	const FScopedCVar<int32> DeltaFromRenderedTime(TEXT("au.Deterministic.DeltaFromRenderedTime"), 1);
	constexpr bool bExpectRenderedTime = true;
	TestSoundAdvancesPerUpdate(*this, bExpectRenderedTime);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeterministicRenderSoundsAdvanceByAppDeltaWhenDisabledTest,
	"Audio.Mixer.DeterministicRender.SoundsAdvanceByAppDeltaWhenDisabled",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioDeterministicRenderSoundsAdvanceByAppDeltaWhenDisabledTest::RunTest(const FString& Parameters)
{
	using namespace AudioDeterministicRenderTest;

	if (!IsAudioEnabled(*this))
	{
		return true;
	}

	const FScopedCVar<int32> DeltaFromRenderedTime(TEXT("au.Deterministic.DeltaFromRenderedTime"), 0);
	constexpr bool bExpectRenderedTime = false;
	TestSoundAdvancesPerUpdate(*this, bExpectRenderedTime);
	return true;
}

// A Sound Cue Delay node waits on the sound's playback time, so the delay lands at the same point in the render at any
// frame rate.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeterministicRenderSoundCueDelayTest,
	"Audio.Mixer.DeterministicRender.SoundCueDelay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioDeterministicRenderSoundCueDelayTest::RunTest(const FString& Parameters)
{
	using namespace AudioDeterministicRenderTest;

	if (!IsAudioEnabled(*this))
	{
		return true;
	}

	const FScopedCVar<int32> DeltaFromRenderedTime(TEXT("au.Deterministic.DeltaFromRenderedTime"), 1);
	constexpr float DelaySeconds = 0.5f;
	TStrongObjectPtr<USoundWave> Wave(CreateToneWave(ESoundWaveLoadingBehavior::ForceInline));
	TStrongObjectPtr<USoundCue> Cue(CreateDelayedWaveCue(*Wave, DelaySeconds));

	FRender Render;
	if (!RenderOnFreshDevice(*this, TEXT("Render"), *Cue, 0.0f, Render))
	{
		return true;
	}

	// Updates only see the delay end to within a block, and the wave plays from the block after the Update that starts
	// it, so it starts between one block before and two blocks after the end of the delay.
	const int32 PlayFrame = BlocksBeforePlay * Render.BlockFrames;
	const int32 DelayEndFrame = PlayFrame + FMath::CeilToInt32(DelaySeconds * ToneSampleRate);
	const int32 FirstNonZeroFrame = FindFirstNonZeroFrame(Render);
	TestTrue(
		FString::Printf(TEXT("The wave starts within a block or two of the end of the delay, frames %d to %d (first non-zero frame: %d; -1 means silent)"),
			DelayEndFrame - Render.BlockFrames, DelayEndFrame + 2 * Render.BlockFrames - 1, FirstNonZeroFrame),
		FirstNonZeroFrame >= DelayEndFrame - Render.BlockFrames && FirstNonZeroFrame < DelayEndFrame + 2 * Render.BlockFrames);
	return true;
}

namespace AudioDeterministicRenderTest
{
	// Unsmoothed, so each update's pitch follows that update's velocity alone.
	static USoundCue* CreateDopplerWaveCue(USoundWave& InWave)
	{
		USoundCue* Cue = NewObject<USoundCue>();

		// Looping, so it keeps playing however long the device's blocks are. A cue's wave player loops by its own flag, not the wave's.
		USoundNodeWavePlayer* WavePlayer = NewObject<USoundNodeWavePlayer>(Cue);
		WavePlayer->SetSoundWave(&InWave);
		WavePlayer->bLooping = true;

		USoundNodeDoppler* Doppler = NewObject<USoundNodeDoppler>(Cue);
		Doppler->DopplerIntensity = 1.0f;
		Doppler->bUseSmoothing = false;
		Doppler->ChildNodes.Add(WavePlayer);

		Cue->FirstNode = Doppler;
		Cue->AllNodes.Add(Doppler);
		Cue->AllNodes.Add(WavePlayer);
		Cue->CacheAggregateValues();
		return Cue;
	}

	// Moves the playing sound directly: an unregistered component doesn't pass its own moves on to its sound.
	static void SetActiveSoundLocation(FAudioDevice& InDevice, uint64 InAudioComponentID, const FVector& InLocation)
	{
		InDevice.SendCommandToActiveSounds(InAudioComponentID, [InLocation](FActiveSound& ActiveSound)
		{
			ActiveSound.Transform.SetTranslation(InLocation);
		});
	}

	static const FWaveInstance* FindFirstWaveInstance(const FActiveSound& InActiveSound)
	{
		for (const TPair<UPTRINT, FWaveInstance*>& Pair : InActiveSound.GetWaveInstances())
		{
			if (Pair.Value)
			{
				return Pair.Value;
			}
		}
		return nullptr;
	}
}

namespace AudioDeterministicRenderTest
{
	// Plays a sound approaching the still listener at a steady game speed, one frame per entry of InBlocksPerFrame: each
	// frame the app's delta time passes, the sound moves as far as it travels in that time, and the device renders that
	// many blocks before updating. Velocity is game motion over the frame time, so the Doppler pitch should be the same
	// whatever a frame renders.
	static void TestDopplerPerFrame(FAutomationTestBase& Test, TConstArrayView<int32> InBlocksPerFrame)
	{
		FDeterministicDevice Device;
		if (!RequestDeterministicDevice(Test, TEXT("Device"), Device))
		{
			return;
		}

		const FScopedCVar<int32> RenderEveryTick(TEXT("au.nrt.RenderEveryTick"), 0);

		// A block and a half, so frames that render whole blocks render one or two of them, as Movie Render Queue's do.
		const float FrameSeconds = static_cast<float>(1.5 * Device.BlockSeconds);
		const double PreviousDeltaTime = FApp::GetDeltaTime();
		ON_SCOPE_EXIT
		{
			FApp::SetDeltaTime(PreviousDeltaTime);
		};
		FApp::SetDeltaTime(FrameSeconds);

		TStrongObjectPtr<USoundWave> Wave(CreateToneWave(ESoundWaveLoadingBehavior::ForceInline));
		TStrongObjectPtr<USoundCue> Cue(CreateDopplerWaveCue(*Wave));

		// Against the Doppler node's speed of sound of 33000 units per second, a sound approaching at 3000 plays at
		// 1 / (1 - 3000 / 33000) = 1.10 times its pitch.
		constexpr double StartDistance = 10000.0;
		constexpr double SpeedTowardListener = 3000.0;
		constexpr float ExpectedPitch = 1.0f / (1.0f - static_cast<float>(SpeedTowardListener) / 33000.0f);

		TStrongObjectPtr<UAudioComponent> Component(NewObject<UAudioComponent>());
		Component->bAutoActivate = false;
		Component->bAllowSpatialization = false;
		Component->AudioDeviceID = Device.Handle.GetDeviceID();
		Component->SetSound(Cue.Get());
		Component->SetWorldLocation(FVector(StartDistance, 0.0, 0.0));
		Component->Play();
		ON_SCOPE_EXIT
		{
			Component->Stop();
		};

		const uint64 AudioComponentID = Component->GetAudioComponentID();
		FVector SoundLocation(StartDistance, 0.0, 0.0);
		const auto RunFrame = [&Device, AudioComponentID, &SoundLocation, FrameSeconds](int32 InNumBlocks)
		{
			SoundLocation.X -= SpeedTowardListener * FrameSeconds;
			SetActiveSoundLocation(*Device.MixerDevice, AudioComponentID, SoundLocation);
			for (int32 BlockIndex = 0; BlockIndex < InNumBlocks; ++BlockIndex)
			{
				Device.Platform->RenderAudio(Device.BlockSeconds);
			}
			Device.MixerDevice->Update(true);
		};

		// The first update measures the sound's velocity from the origin; the next one measures its real speed.
		Device.MixerDevice->Update(true);
		RunFrame(1);

		for (const int32 NumBlocks : InBlocksPerFrame)
		{
			RunFrame(NumBlocks);

			const FActiveSound* ActiveSound = FindActiveSound(*Device.MixerDevice, AudioComponentID);
			const FWaveInstance* WaveInstance = ActiveSound ? FindFirstWaveInstance(*ActiveSound) : nullptr;
			if (WaveInstance == nullptr)
			{
				Test.AddError(FString::Printf(TEXT("A frame rendering %d blocks: the sound isn't playing a wave"), NumBlocks));
				return;
			}
			Test.TestEqual(FString::Printf(TEXT("A frame rendering %d blocks: the Doppler pitch"), NumBlocks), WaveInstance->Pitch, ExpectedPitch, 1.0e-3f);
		}
	}
}

// Movie Render Queue frames render a varying number of whole blocks. A sound moving at a steady speed keeps the same
// Doppler shift through them.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeterministicRenderDopplerOneOrTwoBlocksTest,
	"Audio.Mixer.DeterministicRender.DopplerSameForOneOrTwoBlockFrames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioDeterministicRenderDopplerOneOrTwoBlocksTest::RunTest(const FString& Parameters)
{
	using namespace AudioDeterministicRenderTest;

	if (!IsAudioEnabled(*this))
	{
		return true;
	}

	const FScopedCVar<int32> DeltaFromRenderedTime(TEXT("au.Deterministic.DeltaFromRenderedTime"), 1);
	constexpr int32 BlocksPerFrame[] = { 1, 2, 1, 2 };
	TestDopplerPerFrame(*this, BlocksPerFrame);
	return true;
}

// A frame that renders nothing still measures the sound's motion over the frame, so it doesn't drop the Doppler shift.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeterministicRenderDopplerWithoutRenderTest,
	"Audio.Mixer.DeterministicRender.DopplerAcrossUpdateWithoutRender",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioDeterministicRenderDopplerWithoutRenderTest::RunTest(const FString& Parameters)
{
	using namespace AudioDeterministicRenderTest;

	if (!IsAudioEnabled(*this))
	{
		return true;
	}

	const FScopedCVar<int32> DeltaFromRenderedTime(TEXT("au.Deterministic.DeltaFromRenderedTime"), 1);
	constexpr int32 BlocksPerFrame[] = { 1, 0, 2, 0, 1 };
	TestDopplerPerFrame(*this, BlocksPerFrame);
	return true;
}

// A Deterministic device's chunk wait holds the stream cache's lock, so it mustn't need a free GThreadPool worker to
// run the chunk's DDC read: the workers could all be blocked on that same lock.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeterministicRenderChunkLoadWithBusyThreadPoolTest,
	"Audio.Mixer.DeterministicRender.ChunkLoadWithBusyThreadPool",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioDeterministicRenderChunkLoadWithBusyThreadPoolTest::RunTest(const FString& Parameters)
{
	using namespace AudioDeterministicRenderTest;

	if (!IsAudioEnabled(*this))
	{
		return true;
	}

	constexpr bool bUncompressed = true;
	TStrongObjectPtr<USoundWave> Wave(CreateToneWave(ESoundWaveLoadingBehavior::LoadOnDemand, LongToneSeconds, bUncompressed));
	if (!TestTrue(TEXT("The wave streams (au.editor.ForceAudioNonStreaming=1 prevents it)"), Wave->IsStreaming()))
	{
		return false;
	}
	if (!TestTrue(FString::Printf(TEXT("The wave has at least %u chunks (it has %u)"), LongToneMinNumChunks, Wave->GetNumChunks()), Wave->GetNumChunks() >= LongToneMinNumChunks))
	{
		return false;
	}

	// The last chunk, so the request doesn't also queue a look-ahead load of the next one.
	const uint32 ChunkIndex = Wave->GetNumChunks() - 1;
	const TSharedRef<const FSoundWaveData> WaveData = Wave->GetSoundWaveProxy()->GetSoundWaveDataRef();

	FEventRef ReleaseBlockers(EEventMode::ManualReset);
	std::atomic<int32> NumBlockersStarted = 0;
	std::atomic<int32> NumBlockersGaveUp = 0;
	const int32 NumWorkers = GThreadPool->GetNumThreads();
	TArray<TUniquePtr<FThreadPoolWorkerBlocker>> Blockers;
	for (int32 WorkerIndex = 0; WorkerIndex < NumWorkers; ++WorkerIndex)
	{
		Blockers.Add(MakeUnique<FThreadPoolWorkerBlocker>(*ReleaseBlockers.Get(), NumBlockersStarted, NumBlockersGaveUp));
		GThreadPool->AddQueuedWork(Blockers.Last().Get());
	}
	ON_SCOPE_EXIT
	{
		ReleaseBlockers->Trigger();
		for (const TUniquePtr<FThreadPoolWorkerBlocker>& Blocker : Blockers)
		{
			if (!GThreadPool->RetractQueuedWork(Blocker.Get()))
			{
				Blocker->WaitUntilFinished();
			}
		}
	};

	const double StartDeadline = FPlatformTime::Seconds() + BlockerStartTimeoutSeconds;
	while (NumBlockersStarted.load() < NumWorkers && FPlatformTime::Seconds() < StartDeadline)
	{
		FPlatformProcess::Sleep(0.001f);
	}
	if (NumBlockersStarted.load() < NumWorkers)
	{
		AddWarning(FString::Printf(TEXT("Only %d of %d GThreadPool workers could be occupied (other work is running); skipping."), NumBlockersStarted.load(), NumWorkers));
		return true;
	}

	FAudioChunkHandle Chunk;
	{
		Audio::FScopedBlockForChunkLoads BlockForChunkLoads(true);
		constexpr bool bBlockForLoad = true;
		constexpr bool bForImmediatePlayback = true;
		Chunk = IStreamingManager::Get().GetAudioStreamingManager().GetLoadedChunk(WaveData, ChunkIndex, bBlockForLoad, bForImmediatePlayback);
	}

	TestEqual(TEXT("The chunk loaded before any GThreadPool worker was free (workers that gave up waiting first)"), NumBlockersGaveUp.load(), 0);
	TestTrue(FString::Printf(TEXT("A scoped request returned chunk %u"), ChunkIndex), Chunk.IsValid() && Chunk.Num() > 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITORONLY_DATA
