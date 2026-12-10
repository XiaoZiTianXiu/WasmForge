// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UObject/ObjectMacros.h"

#include "CompositeCoreTypes.generated.h"

#define UE_API COMPOSITECORE_API

/* Holdout property management on registered primitives. */
UENUM(BlueprintType)
enum class ECompositeCoreHoldoutManagement : uint8
{
	None,
	Automatic,
};

#undef UE_API
