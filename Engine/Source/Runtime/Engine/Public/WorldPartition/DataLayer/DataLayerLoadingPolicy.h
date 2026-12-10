// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "WorldPartition/WorldPartition.h"
#include "DataLayerLoadingPolicy.generated.h"

#define UE_API ENGINE_API

class UDataLayerInstance;

UCLASS(MinimalAPI, Within = DataLayerManager)
class UDataLayerLoadingPolicy : public UObject
{
	GENERATED_BODY()
#if WITH_EDITOR
public:
	UE_API virtual bool ResolveIsLoadedInEditor(TArray<const UDataLayerInstance*>& InDataLayers) const;

protected:
	UE_API EWorldPartitionDataLayersLogicOperator GetDataLayersLogicOperator() const;
#endif
};

#undef UE_API
