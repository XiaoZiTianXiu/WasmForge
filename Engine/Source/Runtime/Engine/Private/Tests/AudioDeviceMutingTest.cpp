// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AudioDevice.h"
#include "AudioDeviceHandle.h"
#include "AudioDeviceManager.h"
#include "AudioThread.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopedCVar.h"

namespace AudioDeviceMutingTest
{
	static FAudioDeviceHandle RequestUniqueDevice(FAutomationTestBase& Test, FAudioDeviceManager& DeviceManager, Audio::EDeviceRenderMode InRenderMode)
	{
		FAudioDeviceParams Params;
		Params.Scope = EAudioDeviceScope::Unique;
		Params.RenderMode = InRenderMode;
		FAudioDeviceHandle Device = DeviceManager.RequestAudioDevice(Params);

		const FString ModeName = Audio::DeviceRenderModeToString(InRenderMode);
		if (Test.TestTrue(*FString::Printf(TEXT("Created a %s device"), *ModeName), Device.IsValid()))
		{
			Test.TestEqual(*FString::Printf(TEXT("%s device: render mode"), *ModeName), Audio::DeviceRenderModeToString(Device->GetRenderMode()), ModeName);
		}
		return Device;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeviceManagerDeterministicMutingTest,
	"Audio.Engine.AudioDeviceManager.DeterministicDeviceMuting",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAudioDeviceManagerDeterministicMutingTest::RunTest(const FString& Parameters)
{
	using namespace AudioDeviceMutingTest;

	FAudioDeviceManager* DeviceManager = FAudioDeviceManager::Get();
	if (!DeviceManager)
	{
		AddWarning(TEXT("Audio is disabled in this process; skipping."));
		return true;
	}

	if (!TestFalse(TEXT("Play-all-device audio is off (with it on, no device is ever muted)"), DeviceManager->IsPlayAllDeviceAudio()))
	{
		return false;
	}

	// Creating and tearing down devices touches state that belongs to the audio thread, so it stays suspended for as
	// long as this test holds a device. That also runs the mute commands inline, so they can be checked right away.
	FAudioThreadSuspendContext AudioThreadSuspend;

	// The global exemption would hide the per-device one.
	const FScopedCVar<int32> NeverMuteNonRealtime(TEXT("au.NeverMuteNonRealtimeAudioDevices"), 0);
	const FScopedCVar<bool> ExemptDeterministic(TEXT("au.Deterministic.ExemptFromDeviceSwitchMuting"), true);

	FAudioDeviceHandle Deterministic = RequestUniqueDevice(*this, *DeviceManager, Audio::EDeviceRenderMode::Deterministic);
	FAudioDeviceHandle Active = RequestUniqueDevice(*this, *DeviceManager, Audio::EDeviceRenderMode::NonRealtime);
	FAudioDeviceHandle Inactive = RequestUniqueDevice(*this, *DeviceManager, Audio::EDeviceRenderMode::NonRealtime);
	if (!Deterministic.IsValid() || !Active.IsValid() || !Inactive.IsValid())
	{
		return false;
	}

	const FAudioDeviceHandle PreviousActiveDevice = DeviceManager->GetActiveAudioDevice();
	const Audio::FDeviceId PreviousActiveDeviceID = PreviousActiveDevice.IsValid() ? PreviousActiveDevice.GetDeviceID() : INDEX_NONE;
	ON_SCOPE_EXIT
	{
		if (PreviousActiveDeviceID != INDEX_NONE)
		{
			DeviceManager->SetActiveDevice(PreviousActiveDeviceID);
		}
	};

	DeviceManager->SetActiveDevice(Active.GetDeviceID());

	// A solo device (PIE's "Play audio only in the first client") turns SetActiveDevice into a no-op, and this test
	// would clear it, so the test needs none to be set.
	if (!TestTrue(TEXT("SetActiveDevice: an inactive NonRealtime device is muted (a solo device, for example from PIE, prevents it)"), Inactive->IsAudioDeviceMuted()))
	{
		return false;
	}

	TestFalse(TEXT("SetActiveDevice: the active device is unmuted"), Active->IsAudioDeviceMuted());
	TestFalse(TEXT("SetActiveDevice: an inactive Deterministic device stays unmuted"), Deterministic->IsAudioDeviceMuted());

	{
		// Its own tag, so that ending this scope doesn't also drop the override pinned above.
		const FScopedCVar<bool> KillswitchOff(TEXT("au.Deterministic.ExemptFromDeviceSwitchMuting"), false, FName("KillswitchOff"));

		DeviceManager->SetActiveDevice(Active.GetDeviceID());
		TestTrue(TEXT("SetActiveDevice with au.Deterministic.ExemptFromDeviceSwitchMuting=0: an inactive Deterministic device is muted"), Deterministic->IsAudioDeviceMuted());
	}

	// The exemption unmutes rather than skips the device, so one muted by an earlier change doesn't stay muted.
	DeviceManager->SetActiveDevice(Active.GetDeviceID());
	TestFalse(TEXT("SetActiveDevice: a Deterministic device muted by an earlier change is unmuted"), Deterministic->IsAudioDeviceMuted());

	{
		ON_SCOPE_EXIT
		{
			DeviceManager->SetSoloDevice(INDEX_NONE);
		};

		DeviceManager->SetSoloDevice(Active.GetDeviceID());
		TestFalse(TEXT("SetSoloDevice: the solo device is unmuted"), Active->IsAudioDeviceMuted());
		TestTrue(TEXT("SetSoloDevice: another NonRealtime device is muted"), Inactive->IsAudioDeviceMuted());
		TestFalse(TEXT("SetSoloDevice: a Deterministic device stays unmuted"), Deterministic->IsAudioDeviceMuted());

		const FScopedCVar<bool> KillswitchOff(TEXT("au.Deterministic.ExemptFromDeviceSwitchMuting"), false, FName("KillswitchOff"));

		DeviceManager->SetSoloDevice(Active.GetDeviceID());
		TestTrue(TEXT("SetSoloDevice with au.Deterministic.ExemptFromDeviceSwitchMuting=0: a Deterministic device is muted"), Deterministic->IsAudioDeviceMuted());
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
