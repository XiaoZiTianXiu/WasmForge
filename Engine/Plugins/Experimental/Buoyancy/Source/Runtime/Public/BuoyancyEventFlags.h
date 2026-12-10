// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreMinimal.h"
#include "Misc/EnumClassFlags.h"
#include "BuoyancyEventFlags.generated.h"

UENUM(BlueprintType, meta=(Bitflags, UseEnumValuesAsMaskValuesInEditor="true"))
enum class EBuoyancyEventFlags : uint8
{
	None		= 0 UMETA(Hidden),
	Begin		= 1 << 0,
	Continue	= 1 << 1,
	End			= 1 << 2,
};
ENUM_CLASS_FLAGS(EBuoyancyEventFlags);
