// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AudioMixerBlueprintLibrary.h"
#include "Templates/Function.h"
#include "UObject/Object.h"
#include "AudioOutputDeviceTestReceiver.generated.h"

/** Lets automation tests receive the output device library's dynamic delegates. */
UCLASS(Transient)
class UAudioOutputDeviceTestReceiver : public UObject
{
	GENERATED_BODY()

public:
	TFunction<void(const TArray<FAudioOutputDeviceInfo>&)> OnDevicesObtained;
	TFunction<void(const FSwapAudioOutputResult&)> OnDeviceSwapCompleted;
	TFunction<void(const FString&)> OnCurrentDeviceNameObtained;

	UFUNCTION()
	void HandleDevicesObtained(const TArray<FAudioOutputDeviceInfo>& Devices)
	{
		if (OnDevicesObtained)
		{
			OnDevicesObtained(Devices);
		}
	}

	UFUNCTION()
	void HandleCurrentDeviceNameObtained(const FString& CurrentDevice)
	{
		if (OnCurrentDeviceNameObtained)
		{
			OnCurrentDeviceNameObtained(CurrentDevice);
		}
	}

	UFUNCTION()
	void HandleDeviceSwapCompleted(const FSwapAudioOutputResult& SwapResult)
	{
		if (OnDeviceSwapCompleted)
		{
			OnDeviceSwapCompleted(SwapResult);
		}
	}
};
