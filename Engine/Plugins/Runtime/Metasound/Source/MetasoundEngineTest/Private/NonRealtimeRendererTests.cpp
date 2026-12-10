// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITORONLY_DATA

#include "AudioDevice.h"
#include "AudioDeviceHandle.h"
#include "AudioDeviceManager.h"
#include "AudioMixerDevice.h"
#include "AudioMixerPlatformNonRealtime.h"
#include "AudioThread.h"
#include "HAL/PlatformProperties.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopedCVar.h"

// The non-realtime renderer has to run at the rate its device asks for, or every render made at any rate but its
// default is the wrong length.
namespace AudioNonRealtimeRendererTest
{
	// Anything but the renderer's default of 48 kHz.
	constexpr int32 RequestedSampleRate = 44100;
	constexpr int32 DefaultPlatformSampleRate = 48000;
	constexpr double SecondsToRender = 1.0;

	// Rendered time is a sum of block lengths, so a render that is exactly a block boundary can land either side of it.
	constexpr double RenderedSecondsTolerance = 1.0e-6;

	struct FRenderedRate
	{
		int32 DeviceSampleRate = 0;
		int32 PlatformSampleRate = 0;
		double RenderedSeconds = 0.0;
		double BlockSeconds = 0.0;
	};

	// Opens a Deterministic device while the platform's AudioSampleRate setting is RequestedSampleRate, then renders
	// SecondsToRender on it.
	bool RenderAtRequestedSampleRate(FAutomationTestBase& Test, FRenderedRate& OutRate)
	{
		if (!FAudioDeviceManager::Get())
		{
			Test.AddWarning(TEXT("Audio is disabled in this process; skipping."));
			return false;
		}

		const TCHAR* SettingsSection = FPlatformProperties::GetRuntimeSettingsClassName();
		FString PreviousSampleRate;
		const bool bHadSampleRate = GConfig->GetString(SettingsSection, TEXT("AudioSampleRate"), PreviousSampleRate, GEngineIni);
		ON_SCOPE_EXIT
		{
			if (bHadSampleRate)
			{
				GConfig->SetString(SettingsSection, TEXT("AudioSampleRate"), *PreviousSampleRate, GEngineIni);
			}
			else
			{
				GConfig->RemoveKey(SettingsSection, TEXT("AudioSampleRate"), GEngineIni);
			}
		};
		GConfig->SetString(SettingsSection, TEXT("AudioSampleRate"), *FString::FromInt(RequestedSampleRate), GEngineIni);

		// Creating and tearing down a device touches state that belongs to the audio thread, so it stays suspended for
		// as long as this holds the device.
		FAudioThreadSuspendContext AudioThreadSuspend;

		FAudioDeviceParams Params;
		Params.Scope = EAudioDeviceScope::Unique;
		Params.RenderMode = Audio::EDeviceRenderMode::Deterministic;
		FAudioDeviceHandle Device = FAudioDeviceManager::Get()->RequestAudioDevice(Params);
		if (!Test.TestTrue(TEXT("Created a Deterministic audio device"), Device.IsValid() && Device->GetRenderMode() == Audio::EDeviceRenderMode::Deterministic))
		{
			return false;
		}

		Audio::FMixerDevice* MixerDevice = static_cast<Audio::FMixerDevice*>(Device.GetAudioDevice());
		Audio::IAudioMixerPlatformInterface* Platform = MixerDevice->GetAudioMixerPlatform();
		if (!Test.TestTrue(TEXT("The device uses the non-realtime renderer"), Platform && Platform->IsNonRealtime()))
		{
			return false;
		}
		Audio::FMixerPlatformNonRealtime& NonRealtimePlatform = *static_cast<Audio::FMixerPlatformNonRealtime*>(Platform);

		OutRate.DeviceSampleRate = MixerDevice->GetDeviceSampleRate();
		if (!Test.TestEqual(TEXT("The device asks for the platform's AudioSampleRate setting"), OutRate.DeviceSampleRate, RequestedSampleRate))
		{
			return false;
		}
		OutRate.PlatformSampleRate = NonRealtimePlatform.GetPlatformDeviceInfo().SampleRate;
		OutRate.BlockSeconds = static_cast<double>(MixerDevice->GetNumOutputFrames()) / OutRate.DeviceSampleRate;

		// Otherwise every Update would also render a tick's worth of audio by itself.
		const FScopedCVar<int32> RenderEveryTick(TEXT("au.nrt.RenderEveryTick"), 0);

		// The mixer's clock advances by one block of the device's frames at the device's rate per block rendered.
		const double ClockBefore = MixerDevice->GetAudioClock();
		NonRealtimePlatform.RenderAudio(SecondsToRender);
		OutRate.RenderedSeconds = MixerDevice->GetAudioClock() - ClockBefore;
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioNonRealtimeRendererDeviceSampleRateTest,
	"Audio.Mixer.NonRealtimeRenderer.UsesDeviceSampleRate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioNonRealtimeRendererDeviceSampleRateTest::RunTest(const FString& Parameters)
{
	using namespace AudioNonRealtimeRendererTest;

	const FScopedCVar<int32> UseDeviceSampleRate(TEXT("au.nrt.UseDeviceSampleRate"), 1);

	FRenderedRate Rate;
	if (!RenderAtRequestedSampleRate(*this, Rate))
	{
		return true;
	}

	TestEqual(TEXT("The renderer reports the device's sample rate"), Rate.PlatformSampleRate, Rate.DeviceSampleRate);

	// RenderAudio renders whole blocks until it reaches the requested time, so it can go over by up to one block.
	TestTrue(FString::Printf(TEXT("Rendering %.3f s rendered %.4f s (at most one %.4f s block over)"), SecondsToRender, Rate.RenderedSeconds, Rate.BlockSeconds),
		Rate.RenderedSeconds >= SecondsToRender - RenderedSecondsTolerance && Rate.RenderedSeconds <= SecondsToRender + Rate.BlockSeconds + RenderedSecondsTolerance);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioNonRealtimeRendererDeviceSampleRateDisabledTest,
	"Audio.Mixer.NonRealtimeRenderer.UsesDeviceSampleRateDisabled",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAudioNonRealtimeRendererDeviceSampleRateDisabledTest::RunTest(const FString& Parameters)
{
	using namespace AudioNonRealtimeRendererTest;

	const FScopedCVar<int32> UseDeviceSampleRate(TEXT("au.nrt.UseDeviceSampleRate"), 0);

	FRenderedRate Rate;
	if (!RenderAtRequestedSampleRate(*this, Rate))
	{
		return true;
	}

	TestEqual(TEXT("With the killswitch off, the renderer reports its default sample rate"), Rate.PlatformSampleRate, DefaultPlatformSampleRate);

	// It counts time at 48 kHz while the mixer renders at the device's rate, so it renders more than was asked for.
	const double ExpectedSeconds = SecondsToRender * DefaultPlatformSampleRate / Rate.DeviceSampleRate;
	TestTrue(FString::Printf(TEXT("Rendering %.3f s rendered %.4f s, about %.4f s"), SecondsToRender, Rate.RenderedSeconds, ExpectedSeconds),
		FMath::Abs(Rate.RenderedSeconds - ExpectedSeconds) <= Rate.BlockSeconds + RenderedSecondsTolerance);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITORONLY_DATA
