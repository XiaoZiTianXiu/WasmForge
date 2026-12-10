// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/DMMaterialStageBlend.h"
#include "DMMSBContrastBase.generated.h"

class UMaterialExpression;
struct FDMMaterialBuildState;

UCLASS(MinimalAPI, BlueprintType, Abstract, ClassGroup = "Material Designer")
class UDMMaterialStageBlendContrastBase : public UDMMaterialStageBlend
{
	GENERATED_BODY()

public:
	DYNAMICMATERIALEDITOR_API UDMMaterialStageBlendContrastBase(const FText& InName, const FText& InDescription);

private:
	UDMMaterialStageBlendContrastBase();
};
