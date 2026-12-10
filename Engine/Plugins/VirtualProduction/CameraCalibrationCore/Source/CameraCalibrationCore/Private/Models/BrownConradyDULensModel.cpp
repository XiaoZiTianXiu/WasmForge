// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Models/BrownConradyDULensModel.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(BrownConradyDULensModel)

UScriptStruct* UBrownConradyDULensModel::GetParameterStruct() const
{
	// Use the same parameter struct as UD model
	return FBrownConradyUDDistortionParameters::StaticStruct();
}

FName UBrownConradyDULensModel::GetModelName() const
{
	return FName("Brown-Conrady D-U");
}

FName UBrownConradyDULensModel::GetShortModelName() const
{
	return FName("Brown-Conrady D-U");
}