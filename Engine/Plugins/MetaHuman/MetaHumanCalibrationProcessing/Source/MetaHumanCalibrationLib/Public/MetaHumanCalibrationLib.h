// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "CoreMinimal.h"

#define UE_API METAHUMANCALIBRATIONLIB_API

class FMetaHumanCalibrationLibModule : public IModuleInterface
{
public:

	static UE_API FString GetVersion();
};

#undef UE_API
