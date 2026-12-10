// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BaseBehaviors/DoubleClickBehavior.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DoubleClickBehavior)


UDoubleClickInputBehavior::UDoubleClickInputBehavior()
{
	HitTestOnRelease = true;
}


FInputCaptureRequest UDoubleClickInputBehavior::WantsCapture(const FInputDeviceState& Input)
{
	if (IsDoubleClicked(Input) && (ModifierCheckFunc == nullptr || ModifierCheckFunc(Input)) )
	{
		FInputRayHit HitResult = Target->IsHitByClick(GetDeviceRay(Input));
		if (HitResult.bHit)
		{
			Modifiers.CacheModifierState(Input);
			return FInputCaptureRequest::Begin(this, EInputCaptureSide::Any, HitResult.HitDepth);
		}
	}
	return FInputCaptureRequest::Ignore();
}


