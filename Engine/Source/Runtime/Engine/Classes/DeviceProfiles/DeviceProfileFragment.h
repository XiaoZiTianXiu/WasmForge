// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	DeviceProfileFragment.h: Declares the UDeviceProfileFragment class.
=============================================================================*/

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "DeviceProfileFragment.generated.h"

UCLASS(config=DeviceProfiles, perObjectConfig, MinimalAPI)
class UDeviceProfileFragment : public UObject
{
	GENERATED_UCLASS_BODY()
public:
	UPROPERTY()
	TArray<FString> CVars;
};
