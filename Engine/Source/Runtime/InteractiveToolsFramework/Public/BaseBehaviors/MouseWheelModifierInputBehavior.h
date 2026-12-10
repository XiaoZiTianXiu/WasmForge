// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MouseWheelBehavior.h"
#include "MouseWheelModifierInputBehavior.generated.h"

#define UE_API INTERACTIVETOOLSFRAMEWORK_API

/**
 * 
 */
UCLASS(MinimalAPI)
class UMouseWheelModifierInputBehavior : public UMouseWheelInputBehavior
{
	GENERATED_BODY()

public:
	UE_API virtual FInputCaptureRequest WantsCapture(const FInputDeviceState& InputState) override;
};

#undef UE_API
