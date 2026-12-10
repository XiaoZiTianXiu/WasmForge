// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ImportTestFunctions/PointLightImportTestFunctions.h"
#include "Engine/PointLight.h"
#include "Components/PointLightComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PointLightImportTestFunctions)

UClass* UPointLightImportTestFunctions::GetAssociatedAssetType() const
{
	return APointLight::StaticClass();
}

FInterchangeTestFunctionResult UPointLightImportTestFunctions::CheckLightFalloffExponent(APointLight* Light, float ExpectedLightFalloff)
{
	FInterchangeTestFunctionResult Result;

	if(Light->PointLightComponent)
	{
		if(!FMath::IsNearlyEqual(Light->PointLightComponent->LightFalloffExponent, ExpectedLightFalloff))
		{
			Result.AddError(FString::Printf(TEXT("Expected %g light falloff exponent, imported %g."), Light->PointLightComponent->LightFalloffExponent, ExpectedLightFalloff));
		}
	}
	else
	{
		Result.AddError(FString::Printf(TEXT("LightComponent is null for %s."),	*Light->GetName()));
	}

	return Result;
}
