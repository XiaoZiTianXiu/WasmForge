// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/UnrealString.h"

namespace UE::CaptureManager
{

class FAppleDeviceList
{
public:
	using FDeviceMap = TMap<FString, FString>;

	static const FDeviceMap DeviceMap;
};

}