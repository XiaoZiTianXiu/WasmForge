// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/Blueprint.h"
#include "InterchangePipelineBase.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"


#include "InterchangeBlueprintPipelineBase.generated.h"

UCLASS(BlueprintType, MinimalAPI)
class UInterchangeBlueprintPipelineBase : public UBlueprint
{
	GENERATED_BODY()

public:
	UInterchangeBlueprintPipelineBase()
	{
		ParentClass = UInterchangePipelineBase::StaticClass();
		//We must make sure the GeneratedClass is generated after the blueprint is loaded
		bRecompileOnLoad = true;
	}
};
