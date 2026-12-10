// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition_InterchangeEditorBlueprintPipeline.h"
#include "InterchangePipelineFactories.h"

#define LOCTEXT_NAMESPACE "AssetDefinition_InterchangeEditorBlueprintPipeline"

UFactory* UAssetDefinition_InterchangeEditorBlueprintPipeline::GetFactoryForBlueprintType(UBlueprint* InBlueprint) const
{
	UInterchangeEditorBlueprintPipelineBaseFactory* InterchangeEditorBlueprintPipelineBaseFactory = NewObject<UInterchangeEditorBlueprintPipelineBaseFactory>();
	InterchangeEditorBlueprintPipelineBaseFactory->ParentClass = TSubclassOf<UInterchangeEditorPipelineBase>(*InBlueprint->GeneratedClass);
	return InterchangeEditorBlueprintPipelineBaseFactory;
}

#undef LOCTEXT_NAMESPACE
