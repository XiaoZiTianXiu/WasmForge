// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AudioDevice.h"
#include "AudioDeviceManager.h"
#include "AudioMixer.h"
#include "AudioThread.h"
#include "Misc/ScopeExit.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "UObject/GarbageCollection.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeviceSoundMixClassOverrideTest,
	"Audio.Engine.AudioDevice.SoundMixClassOverrideLifetime",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAudioDeviceSoundMixClassOverrideTest::RunTest(const FString& Parameters)
{
	FAudioDeviceManager* DeviceManager = FAudioDeviceManager::Get();
	if (!DeviceManager)
	{
		AddWarning(TEXT("Audio is disabled in this process; skipping."));
		return true;
	}

	// A module that can't create more than one device answers a Unique request with any device it can share, and this test clears state on the device it gets.
	IAudioDeviceModule* AudioDeviceModule = DeviceManager->GetAudioDeviceModule();
	if (!AudioDeviceModule || !AudioDeviceModule->IsAudioDeviceClassMulticlient())
	{
		AddInfo(TEXT("The default audio module can't create a separate device; skipping."));
		return true;
	}

	// Also runs the commands the device sends to the audio thread inline, so state can be read as soon as they return.
	FAudioThreadSuspendContext AudioThreadSuspend;

	FAudioDeviceParams Params;
	Params.Scope = EAudioDeviceScope::Unique;
	Params.RenderMode = Audio::EDeviceRenderMode::NonRealtime;
	FAudioDeviceHandle Device = DeviceManager->RequestAudioDevice(Params);
	if (!TestTrue(TEXT("Created a non-realtime audio device"), Device.IsValid()))
	{
		return false;
	}

	const TMap<USoundMix*, FSoundMixClassOverrideMap>& Overrides = Device->GetSoundMixClassEffectOverrides();

	// Held so the garbage collection below takes only the objects meant for it.
	TStrongObjectPtr<USoundMix> MixRef(NewObject<USoundMix>(GetTransientPackage()));
	TStrongObjectPtr<USoundClass> UnregisteredRef(NewObject<USoundClass>(GetTransientPackage()));
	TStrongObjectPtr<USoundClass> KeptRef(NewObject<USoundClass>(GetTransientPackage()));
	USoundMix* Mix = MixRef.Get();
	USoundClass* Unregistered = UnregisteredRef.Get();
	USoundClass* Kept = KeptRef.Get();
	Device->RegisterSoundClass(Unregistered);
	Device->RegisterSoundClass(Kept);

	ON_SCOPE_EXIT
	{
		Device->ClearSoundMixModifiers();
	};

	// Unregistering a class while its override is applied.
	Device->SetSoundMixClassOverride(Mix, Unregistered, 0.5f, 1.0f, 0.0f, true);
	Device->SetSoundMixClassOverride(Mix, Kept, 0.25f, 1.0f, 0.0f, true);
	Device->PushSoundMixModifier(Mix);
	Device->Update(true);

	Device->UnregisterSoundClass(Unregistered);
	const FSoundMixClassOverrideMap* MixOverrides = Overrides.Find(Mix);
	if (TestNotNull(TEXT("The mix keeps the overrides of classes still registered"), MixOverrides))
	{
		TestFalse(TEXT("Unregistering a class drops its override"), MixOverrides->Contains(Unregistered));
		TestTrue(TEXT("Other classes keep their overrides"), MixOverrides->Contains(Kept));
	}
	Device->Update(true);

	Device->UnregisterSoundClass(Kept);
	TestFalse(TEXT("A mix left with no overrides is dropped"), Overrides.Contains(Mix));
	Device->Update(true);
	Device->ClearSoundMixModifiers();

	// Garbage collection of the mix, and of the class, must take their overrides with them.
	USoundMix* CollectedMix = NewObject<USoundMix>(GetTransientPackage());
	USoundMix* SurvivingMix = NewObject<USoundMix>(GetTransientPackage());
	USoundClass* CollectedClass = NewObject<USoundClass>(GetTransientPackage());
	Device->RegisterSoundClass(CollectedClass);
	// An override doesn't need its class registered.
	Device->SetSoundMixClassOverride(CollectedMix, Kept, 0.5f, 1.0f, 0.0f, true);
	Device->SetSoundMixClassOverride(SurvivingMix, CollectedClass, 0.5f, 1.0f, 0.0f, true);
	TestTrue(TEXT("The override on the collected mix was set"), Overrides.Contains(CollectedMix));
	TestTrue(TEXT("The override on the collected class was set"), Overrides.Contains(SurvivingMix));

	TStrongObjectPtr<USoundMix> SurvivingMixRef(SurvivingMix);
	CollectedMix->MarkAsGarbage();
	CollectedClass->MarkAsGarbage();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, true);

	// The pointers are only compared, never followed.
	TestFalse(TEXT("Collecting a mix drops its overrides"), Overrides.Contains(CollectedMix));
	TestFalse(TEXT("Collecting a class drops its overrides"), Overrides.Contains(SurvivingMix));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
