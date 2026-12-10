// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Models/SphericalLensModel.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SphericalLensModel)

UScriptStruct* USphericalLensModel::GetParameterStruct() const
{
	return FSphericalDistortionParameters::StaticStruct();
}

FName USphericalLensModel::GetModelName() const 
{ 
	return FName("Spherical Lens Model"); 
}

FName USphericalLensModel::GetShortModelName() const
{
	return TEXT("Spherical");
}
