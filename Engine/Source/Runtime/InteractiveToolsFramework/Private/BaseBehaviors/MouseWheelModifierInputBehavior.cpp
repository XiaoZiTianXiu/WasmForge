// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BaseBehaviors/MouseWheelModifierInputBehavior.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MouseWheelModifierInputBehavior)

FInputCaptureRequest UMouseWheelModifierInputBehavior::WantsCapture(const FInputDeviceState& InputState)
{
	if (InputState.Mouse.WheelDelta != 0 && (ModifierCheckFunc == nullptr || ModifierCheckFunc(InputState)))
	{
		if (InputState.Mouse.WheelDelta > 0)
		{
			Target->OnMouseWheelScrollUp(InputState);
		}
		else
		{
			Target->OnMouseWheelScrollDown(InputState);
		}
	}

	return FInputCaptureRequest::Ignore();
}
