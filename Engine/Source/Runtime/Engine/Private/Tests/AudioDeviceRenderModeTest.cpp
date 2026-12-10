// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AudioDevice.h"
#include "AudioDeviceManager.h"
#include "AudioMixer.h"
#include "AudioThread.h"
#include "Misc/App.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopedCVar.h"

namespace AudioDeviceRenderModeTest
{
	// Waits for any commands queued for the audio thread to run, when there is one.
	void FlushAudioCommands()
	{
		FAudioCommandFence Fence;
		Fence.BeginFence();
		Fence.Wait();
	}

	// A default module that can't create more than one device turns unique requests for it into shared ones, so they
	// get the main device instead of a new one.
	bool IsDefaultModuleMulticlient(FAudioDeviceManager& DeviceManager)
	{
		IAudioDeviceModule* Module = DeviceManager.GetAudioDeviceModule();
		return Module && Module->IsAudioDeviceClassMulticlient();
	}

	// Requests a unique device and checks its render mode.
	void TestUniqueDevice(FAutomationTestBase& Test, FAudioDeviceManager& DeviceManager, const TCHAR* Name, const FAudioDeviceParams& InParams, TOptional<Audio::EDeviceRenderMode> ExpectedMode)
	{
		FAudioDeviceParams Params = InParams;
		Params.Scope = EAudioDeviceScope::Unique;

		FAudioDeviceHandle Device = DeviceManager.RequestAudioDevice(Params);
		if (!Test.TestTrue(*FString::Printf(TEXT("%s: created a device"), Name), Device.IsValid()))
		{
			return;
		}

		Test.TestNotEqual(*FString::Printf(TEXT("%s: got a new device, not the main one"), Name), Device.GetDeviceID(), DeviceManager.GetMainAudioDeviceID());

		// Unset means the default module's mode, reconciled with what the device turned out to be.
		Audio::EDeviceRenderMode Expected = ExpectedMode.Get(DeviceManager.GetDefaultRenderMode());
		if (Device->IsNonRealtime() && Expected == Audio::EDeviceRenderMode::Realtime)
		{
			Expected = Audio::EDeviceRenderMode::NonRealtime;
		}

		Test.TestEqual(*FString::Printf(TEXT("%s: render mode"), Name), Audio::DeviceRenderModeToString(Device->GetRenderMode()), Audio::DeviceRenderModeToString(Expected));
		Test.TestTrue(*FString::Printf(TEXT("%s: IsNonRealtime matches the render mode"), Name), Device->IsNonRealtime() == (Expected != Audio::EDeviceRenderMode::Realtime));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeviceManagerRenderModeTest,
	"Audio.Engine.AudioDeviceManager.RenderMode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioDeviceManagerRenderModeTest::RunTest(const FString& Parameters)
{
	using namespace AudioDeviceRenderModeTest;

	FAudioDeviceManager* DeviceManager = FAudioDeviceManager::Get();
	if (!DeviceManager)
	{
		AddWarning(TEXT("Audio is disabled in this process; skipping."));
		return true;
	}

	if (FParse::Param(FCommandLine::Get(), TEXT("DeterministicAudio")))
	{
		TestEqual(TEXT("Default render mode under -DeterministicAudio"), Audio::DeviceRenderModeToString(DeviceManager->GetDefaultRenderMode()), Audio::DeviceRenderModeToString(Audio::EDeviceRenderMode::Deterministic));
	}
	else if (FParse::Param(FCommandLine::Get(), TEXT("NonRealtimeAudio")))
	{
		TestEqual(TEXT("Default render mode under -NonRealtimeAudio"), Audio::DeviceRenderModeToString(DeviceManager->GetDefaultRenderMode()), Audio::DeviceRenderModeToString(Audio::EDeviceRenderMode::NonRealtime));
	}

	// Unique devices.
	{
		FAudioDeviceParams Params;
		if (IsDefaultModuleMulticlient(*DeviceManager))
		{
			TestUniqueDevice(*this, *DeviceManager, TEXT("Unset mode"), Params, {});

			Params.RenderMode = Audio::EDeviceRenderMode::Realtime;
			TestUniqueDevice(*this, *DeviceManager, TEXT("Realtime mode"), Params, {});
		}
		else
		{
			AddInfo(TEXT("The default audio module can't create more than one device; skipping the unset and Realtime unique cases."));
		}

		Params.RenderMode = Audio::EDeviceRenderMode::NonRealtime;
		TestUniqueDevice(*this, *DeviceManager, TEXT("NonRealtime mode"), Params, Audio::EDeviceRenderMode::NonRealtime);

		Params.RenderMode = Audio::EDeviceRenderMode::Deterministic;
		TestUniqueDevice(*this, *DeviceManager, TEXT("Deterministic mode"), Params, Audio::EDeviceRenderMode::Deterministic);
	}

	{
		FAudioDeviceParams Params;
PRAGMA_DISABLE_DEPRECATION_WARNINGS
		Params.bIsNonRealtime = true;
PRAGMA_ENABLE_DEPRECATION_WARNINGS
		TestUniqueDevice(*this, *DeviceManager, TEXT("Deprecated bIsNonRealtime"), Params, Audio::EDeviceRenderMode::NonRealtime);

		// Realtime counts as no request, so the deprecated flag still applies.
		Params.RenderMode = Audio::EDeviceRenderMode::Realtime;
		TestUniqueDevice(*this, *DeviceManager, TEXT("Deprecated bIsNonRealtime with Realtime mode"), Params, Audio::EDeviceRenderMode::NonRealtime);
	}

	// Shared devices match on the requested mode, not the device's mode: the main device is requested with no mode, so
	// shared requests with no mode get it even when the flags make it non-realtime.
	if (!DeviceManager->GetMainAudioDeviceHandle().IsValid())
	{
		AddWarning(TEXT("There is no main audio device; skipping the shared cases."));
		return true;
	}

	{
		FAudioDeviceParams Params;
		Params.Scope = EAudioDeviceScope::Shared;
		FAudioDeviceHandle Device = DeviceManager->RequestAudioDevice(Params);
		if (TestTrue(TEXT("Shared, unset mode: got a device"), Device.IsValid()))
		{
			TestEqual(TEXT("Shared, unset mode: got the main device"), Device.GetDeviceID(), DeviceManager->GetMainAudioDeviceID());
		}
	}

	{
		FAudioDeviceParams Params;
		Params.Scope = EAudioDeviceScope::Shared;
		Params.RenderMode = Audio::EDeviceRenderMode::NonRealtime;
		FAudioDeviceHandle Device = DeviceManager->RequestAudioDevice(Params);
		if (TestTrue(TEXT("Shared, NonRealtime mode: got a device"), Device.IsValid()))
		{
			TestNotEqual(TEXT("Shared, NonRealtime mode: didn't get the main device"), Device.GetDeviceID(), DeviceManager->GetMainAudioDeviceID());
			TestEqual(TEXT("Shared, NonRealtime mode: render mode"), Audio::DeviceRenderModeToString(Device->GetRenderMode()), Audio::DeviceRenderModeToString(Audio::EDeviceRenderMode::NonRealtime));
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeviceNonRealtimeIgnoresAppVolumeTest,
	"Audio.Engine.AudioDevice.NonRealtimeIgnoresAppVolume",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioDeviceNonRealtimeIgnoresAppVolumeTest::RunTest(const FString& Parameters)
{
	using namespace AudioDeviceRenderModeTest;

	FAudioDeviceManager* DeviceManager = FAudioDeviceManager::Get();
	if (!DeviceManager)
	{
		AddWarning(TEXT("Audio is disabled in this process; skipping."));
		return true;
	}

	FAudioDeviceParams Params;
	Params.Scope = EAudioDeviceScope::Unique;
	Params.RenderMode = Audio::EDeviceRenderMode::NonRealtime;
	FAudioDeviceHandle Device = DeviceManager->RequestAudioDevice(Params);
	if (!TestTrue(TEXT("Created a non-realtime audio device"), Device.IsValid()))
	{
		return false;
	}

	// au.DisableAppVolume=1 would hide the difference this test looks for.
	FScopedCVar<int32> DisableAppVolume(TEXT("au.DisableAppVolume"), 0);

	// An unfocused window sets the app volume to 0. Restore whatever it was; the engine rewrites it every frame anyway.
	const float PreviousAppVolume = FApp::GetVolumeMultiplier();
	ON_SCOPE_EXIT
	{
		FApp::SetVolumeMultiplier(PreviousAppVolume);
	};
	FApp::SetVolumeMultiplier(0.0f);

	// A distinctive transient volume shows that the primary volume comes from it and nothing else.
	constexpr float TransientVolume = 0.5f;
	Device->SetTransientPrimaryVolume(TransientVolume);

	Device->Update(true);
	FlushAudioCommands();
	TestEqual(TEXT("Non-realtime device ignores an app volume of 0"), Device->GetPrimaryVolume(), TransientVolume);

	// With the killswitch off the old behavior returns: the device is muted with the app.
	{
		FScopedCVar<int32> IgnoreAppVolume(TEXT("au.NonRealtime.IgnoreAppVolume"), 0);

		Device->Update(true);
		FlushAudioCommands();
		TestEqual(TEXT("With au.NonRealtime.IgnoreAppVolume=0 the app volume of 0 mutes the device"), Device->GetPrimaryVolume(), 0.0f);
	}

	Device.Reset();

	// Realtime devices still follow the app volume.
	if (DeviceManager->GetDefaultRenderMode() == Audio::EDeviceRenderMode::Realtime && IsDefaultModuleMulticlient(*DeviceManager))
	{
		FAudioDeviceParams RealtimeParams;
		RealtimeParams.Scope = EAudioDeviceScope::Unique;
		FAudioDeviceHandle RealtimeDevice = DeviceManager->RequestAudioDevice(RealtimeParams);
		if (TestTrue(TEXT("Created a realtime audio device"), RealtimeDevice.IsValid()))
		{
			if (RealtimeDevice->IsNonRealtime())
			{
				AddInfo(TEXT("The default audio module renders non-realtime; skipping the realtime case."));
			}
			else
			{
				RealtimeDevice->SetTransientPrimaryVolume(TransientVolume);
				RealtimeDevice->Update(true);
				FlushAudioCommands();
				TestEqual(TEXT("Realtime device is muted by an app volume of 0"), RealtimeDevice->GetPrimaryVolume(), 0.0f);
			}
		}
	}
	else
	{
		AddInfo(TEXT("The default audio module doesn't give a separate realtime device; skipping the realtime case."));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
