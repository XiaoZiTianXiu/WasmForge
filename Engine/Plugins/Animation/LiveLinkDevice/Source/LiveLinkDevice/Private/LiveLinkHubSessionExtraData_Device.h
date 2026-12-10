// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LiveLinkHub/LiveLinkHubSessionExtraData.h"
#include "Templates/SubclassOf.h"
#include "LiveLinkHubSessionExtraData_Device.generated.h"


class ULiveLinkDevice;
class ULiveLinkDeviceSettings;
class ULiveLinkDeviceCapability;

USTRUCT()
struct FLiveLinkDevicePreset
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid DeviceGuid;

	UPROPERTY()
	TSubclassOf<ULiveLinkDevice> DeviceClass;

	UPROPERTY(Instanced)
	TObjectPtr<ULiveLinkDeviceSettings> DeviceSettings;

	UPROPERTY(Instanced)
	TMap<TSubclassOf<ULiveLinkDeviceCapability>, TObjectPtr<UObject>> DeviceCapabilityData;
};


UCLASS()
class ULiveLinkHubSessionExtraData_Device : public ULiveLinkHubSessionExtraData
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TArray<FLiveLinkDevicePreset> Devices;
};
