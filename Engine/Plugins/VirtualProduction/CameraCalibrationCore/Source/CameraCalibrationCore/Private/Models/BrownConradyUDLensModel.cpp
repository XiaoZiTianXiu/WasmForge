// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Models/BrownConradyUDLensModel.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(BrownConradyUDLensModel)

UScriptStruct* UBrownConradyUDLensModel::GetParameterStruct() const
{
	return FBrownConradyUDDistortionParameters::StaticStruct();
}

FName UBrownConradyUDLensModel::GetModelName() const 
{ 
	return FName("Brown-Conrady U-D"); 
}

FName UBrownConradyUDLensModel::GetShortModelName() const
{
	return TEXT("Brown-Conrady U-D");
}