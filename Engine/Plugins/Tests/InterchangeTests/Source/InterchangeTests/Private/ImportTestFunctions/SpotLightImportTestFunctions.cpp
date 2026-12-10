// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ImportTestFunctions/SpotLightImportTestFunctions.h"
#include "Engine/SpotLight.h"
#include "Components/SpotLightComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SpotLightImportTestFunctions)

UClass* USpotLightImportTestFunctions::GetAssociatedAssetType() const
{
	return ASpotLight::StaticClass();
}

FInterchangeTestFunctionResult USpotLightImportTestFunctions::CheckLightInnerConeAngle(ASpotLight* Light, float ExpectedLightInnerConeAngle)
{
	FInterchangeTestFunctionResult Result;

	if(Light->SpotLightComponent)
	{
		if(!FMath::IsNearlyEqual(Light->SpotLightComponent->InnerConeAngle, ExpectedLightInnerConeAngle))
		{
			Result.AddError(FString::Printf(TEXT("Expected %g light inner cone angle, imported %g."), Light->SpotLightComponent->InnerConeAngle, ExpectedLightInnerConeAngle));
		}
	}
	else
	{
		Result.AddError(FString::Printf(TEXT("LightComponent is null for %s."), *Light->GetName()));
	}

	return Result;
}

FInterchangeTestFunctionResult USpotLightImportTestFunctions::CheckLightOuterConeAngle(ASpotLight* Light, float ExpectedLightOuterConeAngle)
{
	FInterchangeTestFunctionResult Result;

	if(Light->SpotLightComponent && !FMath::IsNearlyEqual(Light->SpotLightComponent->OuterConeAngle, ExpectedLightOuterConeAngle))
	{
		Result.AddError(FString::Printf(TEXT("Expected %g light outer cone angle, imported %g."), Light->SpotLightComponent->OuterConeAngle, ExpectedLightOuterConeAngle));
	}

	return Result;
}
