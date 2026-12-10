// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Curves/CameraRotatorCurve.h"

#include "Math/Rotator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CameraRotatorCurve)

FRotator FCameraRotatorCurve::GetValue(float InTime) const
{
	FRotator Result;
	Result.Pitch = Curves[0].Eval(InTime);
	Result.Yaw = Curves[1].Eval(InTime);
	Result.Roll = Curves[2].Eval(InTime);
	return Result;
}

bool FCameraRotatorCurve::HasAnyData() const
{
	return Curves[0].HasAnyData() || Curves[1].HasAnyData() || Curves[2].HasAnyData();
}

