// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "UObject/Class.h"

#include "RCStatelessEventController.generated.h"

class URCVirtualPropertyBase;

USTRUCT()
struct FRCStatelessEventController
{
	GENERATED_BODY()

	REMOTECONTROLLOGIC_API static bool IsStatelessEventController(const URCVirtualPropertyBase* InController);
};
