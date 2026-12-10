// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AudioMixer.h"
#include "AudioMixerBlueprintLibrary.h"
#include "AudioMixerDevice.h"
#include "AudioMixerOutputDevicePrivate.h"
#include "AudioOutputDeviceTestReceiver.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

BEGIN_DEFINE_SPEC(
	FAudioOutputDeviceSpec,
	TEXT("Audio.Mixer.OutputDevice"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	static FAudioOutputDeviceInfo MakeDevice(const FString& DeviceId)
	{
		FAudioOutputDeviceInfo Device;
		Device.DeviceId = DeviceId;
		return Device;
	}

	static Audio::FAudioPlatformDeviceInfo MakePlatformDevice(const FString& DeviceId, bool bIsSystemDefault)
	{
		Audio::FAudioPlatformDeviceInfo Device;
		Device.DeviceId = DeviceId;
		Device.bIsSystemDefault = bIsSystemDefault;
		return Device;
	}

	TStrongObjectPtr<UAudioOutputDeviceTestReceiver> Receiver;
	TStrongObjectPtr<UWorld> WorldWithoutAudio;

	static UWorld* FindWorldWithAudio()
	{
		if (GEngine)
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				UWorld* World = Context.World();
				if (World && World->bAllowAudioPlayback && World->GetAudioDeviceRaw())
				{
					return World;
				}
			}
		}
		return nullptr;
	}

	static Audio::IAudioMixerPlatformInterface* GetMixerPlatform(UWorld* World)
	{
		Audio::FMixerDevice* MixerDevice = World ? static_cast<Audio::FMixerDevice*>(World->GetAudioDeviceRaw()) : nullptr;
		return MixerDevice ? MixerDevice->GetAudioMixerPlatform() : nullptr;
	}

END_DEFINE_SPEC(FAudioOutputDeviceSpec)

void FAudioOutputDeviceSpec::Define()
{
	using namespace UE::Audio::OutputDevicePrivate;

	Describe(TEXT("MarkCurrentOutputDevice"), [this]()
	{
		It(TEXT("marks only the device with the current id"), [this]()
		{
			TArray<FAudioOutputDeviceInfo> Devices = { MakeDevice(TEXT("Speakers")), MakeDevice(TEXT("Headphones")), MakeDevice(TEXT("Monitor")) };
			Devices[0].bIsCurrentDevice = true;

			MarkCurrentOutputDevice(Devices, TEXT("Headphones"));

			TestFalse(TEXT("Speakers"), Devices[0].bIsCurrentDevice);
			TestTrue(TEXT("Headphones"), Devices[1].bIsCurrentDevice);
			TestFalse(TEXT("Monitor"), Devices[2].bIsCurrentDevice);
		});

		It(TEXT("marks nothing when the current device isn't listed"), [this]()
		{
			TArray<FAudioOutputDeviceInfo> Devices = { MakeDevice(TEXT("Speakers")), MakeDevice(TEXT("Headphones")) };

			MarkCurrentOutputDevice(Devices, TEXT("Unplugged"));

			TestFalse(TEXT("Speakers"), Devices[0].bIsCurrentDevice);
			TestFalse(TEXT("Headphones"), Devices[1].bIsCurrentDevice);
		});
	});

	Describe(TEXT("IsOnRequestedOutputDevice"), [this]()
	{
		It(TEXT("is true once the platform is on an accepted device"), [this]()
		{
			const TArray<FString> Headphones = { TEXT("Headphones") };
			TestTrue(TEXT("Same id"), IsOnRequestedOutputDevice(Headphones, MakePlatformDevice(TEXT("Headphones"), false)));
			TestFalse(TEXT("Other id"), IsOnRequestedOutputDevice(Headphones, MakePlatformDevice(TEXT("Speakers"), true)));
		});

		It(TEXT("accepts any logical device of an aggregate"), [this]()
		{
			const TArray<FString> Aggregate = { TEXT("Front"), TEXT("Rear") };
			TestTrue(TEXT("Second logical device"), IsOnRequestedOutputDevice(Aggregate, MakePlatformDevice(TEXT("Rear"), false)));
			TestFalse(TEXT("Unrelated device"), IsOnRequestedOutputDevice(Aggregate, MakePlatformDevice(TEXT("Headphones"), false)));
		});

		It(TEXT("treats no accepted ids as the system default device"), [this]()
		{
			TestTrue(TEXT("On the default"), IsOnRequestedOutputDevice({}, MakePlatformDevice(TEXT("Speakers"), true)));
			TestFalse(TEXT("Not on the default"), IsOnRequestedOutputDevice({}, MakePlatformDevice(TEXT("Headphones"), false)));
		});
	});

	// Editor only: there is no separate audio thread there, so the platform is safe to read from the test.
	Describe(TEXT("Library"), [this]()
	{
		BeforeEach([this]()
		{
			Receiver.Reset(NewObject<UAudioOutputDeviceTestReceiver>());
		});

		AfterEach([this]()
		{
			// A latent test that timed out must not run its checks if the result arrives later.
			Receiver->OnDevicesObtained = nullptr;
			Receiver->OnDeviceSwapCompleted = nullptr;
			Receiver->OnCurrentDeviceNameObtained = nullptr;
			Receiver.Reset();
			WorldWithoutAudio.Reset();
		});

		LatentIt(TEXT("GetAvailableAudioOutputDevices marks the device the mixer is using"), FTimespan::FromSeconds(10.0), [this](const FDoneDelegate& Done)
		{
			UWorld* World = FindWorldWithAudio();
			Audio::IAudioMixerPlatformInterface* MixerPlatform = GetMixerPlatform(World);
			if (!TestNotNull(TEXT("Audio mixer platform"), MixerPlatform))
			{
				Done.Execute();
				return;
			}

			const FString CurrentDeviceId = MixerPlatform->GetPlatformDeviceInfo().DeviceId;
			Receiver->OnDevicesObtained = [this, Done, CurrentDeviceId](const TArray<FAudioOutputDeviceInfo>& Devices)
			{
				int32 NumMarkedCurrent = 0;
				for (const FAudioOutputDeviceInfo& Device : Devices)
				{
					NumMarkedCurrent += Device.bIsCurrentDevice ? 1 : 0;
					if (Device.DeviceId == CurrentDeviceId)
					{
						TestTrue(FString::Printf(TEXT("'%s' is marked current"), *Device.Name), Device.bIsCurrentDevice);
					}
				}
				TestTrue(FString::Printf(TEXT("%d devices marked current"), NumMarkedCurrent), NumMarkedCurrent <= 1);
				Done.Execute();
			};

			FOnAudioOutputDevicesObtained OnObtained;
			OnObtained.BindUFunction(Receiver.Get(), GET_FUNCTION_NAME_CHECKED(UAudioOutputDeviceTestReceiver, HandleDevicesObtained));
			UAudioMixerBlueprintLibrary::GetAvailableAudioOutputDevices(World, OnObtained);
		});

		// Never reaches the platform: backends with a device cache reject an unknown id up front, and the rest can't swap.
		LatentIt(TEXT("SwapAudioOutputDevice reports Failure for an unknown device"), FTimespan::FromSeconds(10.0), [this](const FDoneDelegate& Done)
		{
			UWorld* World = FindWorldWithAudio();
			if (!TestNotNull(TEXT("Audio mixer platform"), GetMixerPlatform(World)))
			{
				Done.Execute();
				return;
			}

			AddExpectedMessagePlain(TEXT("SwapAudioOutputDevice:"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);

			const FString RequestedDeviceId = TEXT("AudioOutputDeviceSpec.NoSuchDevice");
			Receiver->OnDeviceSwapCompleted = [this, Done, RequestedDeviceId](const FSwapAudioOutputResult& SwapResult)
			{
				TestTrue(TEXT("Result is Failure"), SwapResult.Result == ESwapAudioOutputDeviceResultState::Failure);
				TestEqual(TEXT("Requested device"), SwapResult.RequestedDeviceId, RequestedDeviceId);
				TestNotEqual(TEXT("Current device"), SwapResult.CurrentDeviceId, RequestedDeviceId);
				Done.Execute();
			};

			FOnCompletedDeviceSwap OnCompleted;
			OnCompleted.BindUFunction(Receiver.Get(), GET_FUNCTION_NAME_CHECKED(UAudioOutputDeviceTestReceiver, HandleDeviceSwapCompleted));
			UAudioMixerBlueprintLibrary::SwapAudioOutputDevice(World, RequestedDeviceId, OnCompleted);
		});

		LatentIt(TEXT("GetCurrentAudioOutputDeviceName reports the mixer's device"), FTimespan::FromSeconds(10.0), [this](const FDoneDelegate& Done)
		{
			UWorld* World = FindWorldWithAudio();
			Audio::IAudioMixerPlatformInterface* MixerPlatform = GetMixerPlatform(World);
			if (!TestNotNull(TEXT("Audio mixer platform"), MixerPlatform))
			{
				Done.Execute();
				return;
			}

			const FString ExpectedName = MixerPlatform->GetCurrentDeviceName();
			Receiver->OnCurrentDeviceNameObtained = [this, Done, ExpectedName](const FString& CurrentDevice)
			{
				TestEqual(TEXT("Current device name"), CurrentDevice, ExpectedName);
				Done.Execute();
			};

			FOnMainAudioOutputDeviceObtained OnObtained;
			OnObtained.BindUFunction(Receiver.Get(), GET_FUNCTION_NAME_CHECKED(UAudioOutputDeviceTestReceiver, HandleCurrentDeviceNameObtained));
			UAudioMixerBlueprintLibrary::GetCurrentAudioOutputDeviceName(World, OnObtained);
		});

		Describe(TEXT("with no audio device"), [this]()
		{
			BeforeEach([this]()
			{
				WorldWithoutAudio.Reset(NewObject<UWorld>(GetTransientPackage()));
				WorldWithoutAudio->bAllowAudioPlayback = false;
			});

			LatentIt(TEXT("GetAvailableAudioOutputDevices reports no devices"), FTimespan::FromSeconds(10.0), [this](const FDoneDelegate& Done)
			{
				AddExpectedMessagePlain(TEXT("GetAvailableAudioOutputDevices: no audio mixer device"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

				Receiver->OnDevicesObtained = [this, Done](const TArray<FAudioOutputDeviceInfo>& Devices)
				{
					TestEqual(TEXT("Number of devices"), Devices.Num(), 0);
					Done.Execute();
				};

				FOnAudioOutputDevicesObtained OnObtained;
				OnObtained.BindUFunction(Receiver.Get(), GET_FUNCTION_NAME_CHECKED(UAudioOutputDeviceTestReceiver, HandleDevicesObtained));
				UAudioMixerBlueprintLibrary::GetAvailableAudioOutputDevices(WorldWithoutAudio.Get(), OnObtained);
			});

			LatentIt(TEXT("GetCurrentAudioOutputDeviceName reports an empty name"), FTimespan::FromSeconds(10.0), [this](const FDoneDelegate& Done)
			{
				AddExpectedMessagePlain(TEXT("GetCurrentAudioOutputDeviceName: no audio mixer device"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

				Receiver->OnCurrentDeviceNameObtained = [this, Done](const FString& CurrentDevice)
				{
					TestTrue(TEXT("Current device name is empty"), CurrentDevice.IsEmpty());
					Done.Execute();
				};

				FOnMainAudioOutputDeviceObtained OnObtained;
				OnObtained.BindUFunction(Receiver.Get(), GET_FUNCTION_NAME_CHECKED(UAudioOutputDeviceTestReceiver, HandleCurrentDeviceNameObtained));
				UAudioMixerBlueprintLibrary::GetCurrentAudioOutputDeviceName(WorldWithoutAudio.Get(), OnObtained);
			});

			LatentIt(TEXT("SwapAudioOutputDevice reports Failure"), FTimespan::FromSeconds(10.0), [this](const FDoneDelegate& Done)
			{
				AddExpectedMessagePlain(TEXT("SwapAudioOutputDevice: no audio mixer device"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

				Receiver->OnDeviceSwapCompleted = [this, Done](const FSwapAudioOutputResult& SwapResult)
				{
					TestTrue(TEXT("Result is Failure"), SwapResult.Result == ESwapAudioOutputDeviceResultState::Failure);
					TestTrue(TEXT("Current device is empty"), SwapResult.CurrentDeviceId.IsEmpty());
					Done.Execute();
				};

				FOnCompletedDeviceSwap OnCompleted;
				OnCompleted.BindUFunction(Receiver.Get(), GET_FUNCTION_NAME_CHECKED(UAudioOutputDeviceTestReceiver, HandleDeviceSwapCompleted));
				UAudioMixerBlueprintLibrary::SwapAudioOutputDevice(WorldWithoutAudio.Get(), FString(), OnCompleted);
			});
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
