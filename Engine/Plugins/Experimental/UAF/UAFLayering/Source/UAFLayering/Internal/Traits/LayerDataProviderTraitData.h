// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "UAFLayeringCommonTypes.h"
#include "TraitCore/TraitBinding.h"
#include "TraitCore/TraitSharedData.h"

#include "LayerDataProviderTraitData.generated.h"

/** A trait that provides blend data based the outer layer stack */
USTRUCT(meta = (DisplayName = "Layer Data Provider", ShowTooltip=true, Hidden))
struct FUAFLayerDataProviderTraitSharedData : public FAnimNextTraitSharedData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Layer", meta = (Inline))
	FUAFLayerProperties LayerProperties;
	
	// The index of this layer in its owning layer stack
	UPROPERTY(EditAnywhere, Category = "Layer", meta = (Inline))
	int32 LayerIndex = INDEX_NONE;

	// The layer name of this layer 
	UPROPERTY(EditAnywhere, Category = "Layer", meta = (Inline))
	FName LayerName = NAME_None;
	
	// The soft object path to the owning layer stack
	UPROPERTY(EditAnywhere, Category = "Layer", meta = (Inline))
	FString LayerStackPath;
	
	// If this is true we will allocate the input to allow for update/eval of cache only branches of the tree
	bool bCreateCacheInput = false;

	// This is only used to enqueue Cache Only layers to the graph update without actually blending them in in-place 
	UPROPERTY()
	FAnimNextTraitHandle CacheOnlyInput;

};
