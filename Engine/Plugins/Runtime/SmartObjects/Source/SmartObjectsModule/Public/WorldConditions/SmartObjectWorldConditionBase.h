// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorldConditionBase.h"
#include "SmartObjectWorldConditionBase.generated.h"

/**
 * Base struct for all conditions accepted by Smart Objects.
 */
USTRUCT(meta=(Hidden))
struct FSmartObjectWorldConditionBase : public FWorldConditionBase
{
	GENERATED_BODY()
};
