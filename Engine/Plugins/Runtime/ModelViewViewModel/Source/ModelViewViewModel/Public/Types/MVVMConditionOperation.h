// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MVVMConditionOperation.generated.h"


/** */
UENUM(BlueprintType)
enum class EMVVMConditionOperation : uint8
{
	Equal,
	NotEqual,
	MoreThan,
	MoreThanOrEqual,
	LessThan,
	LessThanOrEqual,
	BetweenInclusive,
	BetweenExclusive
};

MODELVIEWVIEWMODEL_API const TCHAR* LexToString(EMVVMConditionOperation Enum);
