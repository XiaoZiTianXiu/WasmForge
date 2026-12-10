// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AudioDevice.h"
#include "AudioDeviceManager.h"
#include "AudioThread.h"
#include "Misc/ScopeExit.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioDeviceSoundClassLoopTest,
	"Audio.Engine.AudioDevice.SoundClassLoop",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAudioDeviceSoundClassLoopTest::RunTest(const FString& Parameters)
{
	FAudioDeviceManager* DeviceManager = FAudioDeviceManager::Get();
	if (!DeviceManager)
	{
		AddWarning(TEXT("Audio is disabled in this process; skipping."));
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

	// A module that can't create more than one device hands back the main one, which this test shouldn't touch.
	if (Device.GetDeviceID() == DeviceManager->GetMainAudioDeviceID())
	{
		AddWarning(TEXT("The default audio module can't create a separate device; skipping."));
		return true;
	}

	// Root -> A -> B, and B lists A as a child as well.
	USoundClass* Root = NewObject<USoundClass>(GetTransientPackage());
	USoundClass* A = NewObject<USoundClass>(GetTransientPackage());
	USoundClass* B = NewObject<USoundClass>(GetTransientPackage());
	Root->ChildClasses.Add(A);
	A->ParentClass = Root;
	A->ChildClasses.Add(B);
	B->ParentClass = A;
	B->ChildClasses.Add(A);
	for (USoundClass* SoundClass : { Root, A, B })
	{
		SoundClass->Properties.Volume = 0.5f;
		Device->RegisterSoundClass(SoundClass);
	}

	ON_SCOPE_EXIT
	{
		// Devices created later register every Sound Class still in memory, so leave none of them looping.
		for (USoundClass* SoundClass : { Root, A, B })
		{
			Device->UnregisterSoundClass(SoundClass);
			SoundClass->ChildClasses.Reset();
			SoundClass->ParentClass = nullptr;
			SoundClass->MarkAsGarbage();
		}
	};

	AddExpectedMessagePlain(FString::Printf(TEXT("Sound Class '%s' lists its ancestor '%s' as a child."), *B->GetPathName(), *A->GetPathName()),
		ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);

	Device->Update(true);

	const FSoundClassProperties* AProperties = Device->GetSoundClassCurrentProperties(A);
	const FSoundClassProperties* BProperties = Device->GetSoundClassCurrentProperties(B);
	if (!AProperties || !BProperties)
	{
		AddError(TEXT("The classes aren't registered with the device."));
	}
	else
	{
		TestEqual(TEXT("A takes Root's volume"), AProperties->Volume, 0.25f);
		TestEqual(TEXT("B takes A's volume once"), BProperties->Volume, 0.125f);
	}

	// Sound Mix adjusters walk the children too.
	USoundMix* Mix = NewObject<USoundMix>(GetTransientPackage());
	Mix->FadeInTime = 0.0f;
	FSoundClassAdjuster& Adjuster = Mix->SoundClassEffects.AddDefaulted_GetRef();
	Adjuster.SoundClassObject = A;
	Adjuster.VolumeAdjuster = 0.5f;
	Adjuster.bApplyToChildren = true;
	Device->PushSoundMixModifier(Mix);
	Device->Update(true);
	Device->ClearSoundMixModifiers();

	if (AProperties && BProperties)
	{
		TestEqual(TEXT("The mix scales A once"), AProperties->Volume, 0.125f);
		TestEqual(TEXT("The mix scales B once"), BProperties->Volume, 0.0625f);
	}

	// B's loop-closing edge mustn't carry a mix on B up to its parent.
	Adjuster.SoundClassObject = B;
	Device->PushSoundMixModifier(Mix);
	Device->Update(true);
	Device->ClearSoundMixModifiers();

	if (AProperties && BProperties)
	{
		TestEqual(TEXT("A mix on B leaves A alone"), AProperties->Volume, 0.25f);
		TestEqual(TEXT("A mix on B scales B"), BProperties->Volume, 0.0625f);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
