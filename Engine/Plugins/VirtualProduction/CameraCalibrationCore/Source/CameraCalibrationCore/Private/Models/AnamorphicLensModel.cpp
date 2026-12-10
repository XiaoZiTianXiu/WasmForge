// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Models/AnamorphicLensModel.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnamorphicLensModel)

UScriptStruct* UAnamorphicLensModel::GetParameterStruct() const
{
	return FAnamorphicDistortionParameters::StaticStruct();
}

FName UAnamorphicLensModel::GetModelName() const
{
	return FName("3DE4 Anamorphic Standard Degree 4");
}

FName UAnamorphicLensModel::GetShortModelName() const
{
	return TEXT("3DE4 Anamorphic Standard Degree 4");
}
