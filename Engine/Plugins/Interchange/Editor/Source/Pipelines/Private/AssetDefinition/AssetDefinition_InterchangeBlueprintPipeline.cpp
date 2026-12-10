// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition_InterchangeBlueprintPipeline.h"
#include "InterchangePipelineFactories.h"

#define LOCTEXT_NAMESPACE "AssetDefinition_InterchangeBlueprintPipeline"

UFactory* UAssetDefinition_InterchangeBlueprintPipeline::GetFactoryForBlueprintType(UBlueprint* InBlueprint) const
{
	UInterchangeBlueprintPipelineBaseFactory* InterchangeBlueprintPipelineBaseFactory = NewObject<UInterchangeBlueprintPipelineBaseFactory>();
	InterchangeBlueprintPipelineBaseFactory->ParentClass = TSubclassOf<UInterchangePipelineBase>(*InBlueprint->GeneratedClass);
	return InterchangeBlueprintPipelineBaseFactory;
}

#undef LOCTEXT_NAMESPACE
