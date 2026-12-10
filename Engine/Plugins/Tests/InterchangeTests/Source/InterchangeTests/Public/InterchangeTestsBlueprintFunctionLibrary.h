// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "InterchangePipelineBase.h"
#include "InterchangeTestsBlueprintFunctionLibrary.generated.h"

UCLASS(MinimalAPI)
class UInterchangeTestsBlueprintFunctionLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:

	UFUNCTION(BlueprintCallable, Category="Tests")
	static FString GetPipelinePropertiesAsJSON(UInterchangePipelineBase* Pipeline);
};