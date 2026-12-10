// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#define UE_API METAHUMANPLATFORM_API

class FMetaHumanPhysicalDeviceProvider
{
public:
	static UE_API bool GetLUIDs(FString& OutUEPhysicalDeviceLUID, TArray<FString>& OutAllPhysicalDeviceLUIDs);
	static UE_API int32 GetVRAMInMB();
};

#undef UE_API
