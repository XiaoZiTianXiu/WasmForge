// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AudioDevice.h"
#include "AudioDeviceHandle.h"
#include "AudioDeviceManager.h"
#include "AudioMixerDevice.h"
#include "AudioMixerPlatformNonRealtime.h"
#include "AudioThread.h"
#include "Misc/App.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopedCVar.h"

// A device whose owner renders it by hand (Update, then RenderAudio) must not also render a tick's worth of audio on
// every engine-tick Update.
namespace AudioNonRealtimeRenderOnRequestTest
{
	constexpr int32 NumUpdates = 3;
	constexpr int32 NumRequestedBlocks = 4;
	constexpr double TickSeconds = 0.1;

	struct FNonRealtimeDevice
	{
		FAudioDeviceHandle Handle;
		Audio::FMixerDevice* MixerDevice = nullptr;
		Audio::FMixerPlatformNonRealtime* Platform = nullptr;
	};

	static bool RequestDeterministicDevice(FAutomationTestBase& Test, const TCHAR* InName, FNonRealtimeDevice& OutDevice)
	{
		FAudioDeviceParams Params;
		Params.Scope = EAudioDeviceScope::Unique;
		Params.RenderMode = Audio::EDeviceRenderMode::Deterministic;
		OutDevice.Handle = FAudioDeviceManager::Get()->RequestAudioDevice(Params);
		if (!Test.TestTrue(*FString::Printf(TEXT("%s: created a Deterministic audio device"), InName), OutDevice.Handle.IsValid() && OutDevice.Handle->GetRenderMode() == Audio::EDeviceRenderMode::Deterministic))
		{
			return false;
		}

		// The non-realtime renderer is the only mixer platform that reports itself non-realtime.
		OutDevice.MixerDevice = static_cast<Audio::FMixerDevice*>(OutDevice.Handle.GetAudioDevice());
		Audio::IAudioMixerPlatformInterface* Platform = OutDevice.MixerDevice->GetAudioMixerPlatform();
		if (!Test.TestTrue(*FString::Printf(TEXT("%s: the device uses the non-realtime renderer"), InName), Platform && Platform->IsNonRealtime()))
		{
			return false;
		}
		OutDevice.Platform = static_cast<Audio::FMixerPlatformNonRealtime*>(Platform);
		return true;
	}

	static void UpdateDevice(FAudioDevice& InDevice, int32 InNumUpdates)
	{
		for (int32 UpdateIndex = 0; UpdateIndex < InNumUpdates; ++UpdateIndex)
		{
			InDevice.Update(true);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioNonRealtimeRenderOnRequestTest,
	"Audio.Mixer.NonRealtimeRenderer.RenderOnRequestOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioNonRealtimeRenderOnRequestTest::RunTest(const FString& Parameters)
{
	using namespace AudioNonRealtimeRenderOnRequestTest;

	if (!FAudioDeviceManager::Get())
	{
		AddWarning(TEXT("Audio is disabled in this process; skipping."));
		return true;
	}

	// Creating and tearing down devices touches state that belongs to the audio thread, so it stays suspended for as
	// long as this test holds a device.
	FAudioThreadSuspendContext AudioThreadSuspend;

	// The engine default: every Update renders the tick delta captured when the device was created.
	const FScopedCVar<int32> RenderEveryTick(TEXT("au.nrt.RenderEveryTick"), 1);
	const FScopedCVar<bool> AllowRenderOnRequestOnly(TEXT("au.nrt.AllowRenderOnRequestOnly"), true);

	// A known tick delta when the devices are created, so a free-running device renders a known amount per Update.
	const double PreviousDeltaTime = FApp::GetDeltaTime();
	ON_SCOPE_EXIT
	{
		FApp::SetDeltaTime(PreviousDeltaTime);
	};
	FApp::SetDeltaTime(TickSeconds);

	FNonRealtimeDevice FreeRunning;
	FNonRealtimeDevice OnRequest;
	if (!RequestDeterministicDevice(*this, TEXT("Free-running"), FreeRunning) || !RequestDeterministicDevice(*this, TEXT("Render on request"), OnRequest))
	{
		return false;
	}

	TestFalse(TEXT("A new device renders on every Update"), FreeRunning.Platform->IsRenderOnRequestOnly());

	const double FreeRunningClockBefore = FreeRunning.MixerDevice->GetAudioClock();
	UpdateDevice(*FreeRunning.MixerDevice, NumUpdates);
	TestTrue(TEXT("Updates advance a device that renders on every Update by at least the tick delta each"), FreeRunning.MixerDevice->GetAudioClock() - FreeRunningClockBefore >= NumUpdates * TickSeconds - 1.0e-9);

	OnRequest.Platform->SetRenderOnRequestOnly(true);
	TestTrue(TEXT("SetRenderOnRequestOnly(true) is reported back"), OnRequest.Platform->IsRenderOnRequestOnly());

	const double OnRequestClockBefore = OnRequest.MixerDevice->GetAudioClock();
	UpdateDevice(*OnRequest.MixerDevice, NumUpdates);
	TestEqual(TEXT("Updates don't advance a device that renders on request only"), OnRequest.MixerDevice->GetAudioClock(), OnRequestClockBefore, 0.0);

	// Whole blocks are rendered until the total reaches what was asked for, so only the running total is exact.
	UpdateDevice(*FreeRunning.MixerDevice, NumUpdates);
	TestTrue(TEXT("Another device keeps rendering on every Update"), FreeRunning.MixerDevice->GetAudioClock() - FreeRunningClockBefore >= 2 * NumUpdates * TickSeconds - 1.0e-9);

	// One RenderAudio call per block renders exactly that block, as the owner of a private render device pumps it.
	const double BlockSeconds = static_cast<double>(OnRequest.MixerDevice->GetNumOutputFrames()) / OnRequest.MixerDevice->GetDeviceSampleRate();
	for (int32 BlockIndex = 0; BlockIndex < NumRequestedBlocks; ++BlockIndex)
	{
		OnRequest.MixerDevice->Update(true);
		OnRequest.Platform->RenderAudio(BlockSeconds);
	}
	TestEqual(TEXT("RenderAudio advances a device that renders on request only by exactly the blocks requested"), OnRequest.MixerDevice->GetAudioClock(), OnRequestClockBefore + NumRequestedBlocks * BlockSeconds, 1.0e-9);

	{
		// Its own tag, so that ending this scope doesn't also drop the override pinned above.
		const FScopedCVar<bool> KillswitchOff(TEXT("au.nrt.AllowRenderOnRequestOnly"), false, FName("KillswitchOff"));

		const double ClockBefore = OnRequest.MixerDevice->GetAudioClock();
		UpdateDevice(*OnRequest.MixerDevice, NumUpdates);
		TestTrue(TEXT("With au.nrt.AllowRenderOnRequestOnly=0, Updates advance the device again"), OnRequest.MixerDevice->GetAudioClock() > ClockBefore);
	}

	const double ClockAfterKillswitch = OnRequest.MixerDevice->GetAudioClock();
	UpdateDevice(*OnRequest.MixerDevice, NumUpdates);
	TestEqual(TEXT("Once the killswitch override ends, Updates don't advance the device again"), OnRequest.MixerDevice->GetAudioClock(), ClockAfterKillswitch, 0.0);

	OnRequest.Platform->SetRenderOnRequestOnly(false);
	const double ClockBefore = OnRequest.MixerDevice->GetAudioClock();
	UpdateDevice(*OnRequest.MixerDevice, NumUpdates);
	TestTrue(TEXT("SetRenderOnRequestOnly(false) makes Updates advance the device again"), OnRequest.MixerDevice->GetAudioClock() > ClockBefore);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
