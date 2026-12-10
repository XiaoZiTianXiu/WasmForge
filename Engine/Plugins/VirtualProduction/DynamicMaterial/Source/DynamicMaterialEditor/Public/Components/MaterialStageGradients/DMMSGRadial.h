// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/DMMaterialStageGradient.h"
#include "DMMSGRadial.generated.h"

struct FDMMaterialBuildState;
class UMaterialExpression;

UCLASS(MinimalAPI, BlueprintType, ClassGroup = "Material Designer")
class UDMMaterialStageGradientRadial : public UDMMaterialStageGradient
{
	GENERATED_BODY()

	UDMMaterialStageGradientRadial();

public:
	static TSoftObjectPtr<UMaterialFunctionInterface> RadialGradientFunction;
};
