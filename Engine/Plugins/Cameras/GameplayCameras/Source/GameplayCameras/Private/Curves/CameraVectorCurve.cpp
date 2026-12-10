// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Curves/CameraVectorCurve.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CameraVectorCurve)

FVector FCameraVectorCurve::GetValue(float InTime) const
{
	FVector Result;
	Result.X = Curves[0].Eval(InTime);
	Result.Y = Curves[1].Eval(InTime);
	Result.Z = Curves[2].Eval(InTime);
	return Result;
}

bool FCameraVectorCurve::HasAnyData() const
{
	return Curves[0].HasAnyData() || Curves[1].HasAnyData() || Curves[2].HasAnyData();
}

