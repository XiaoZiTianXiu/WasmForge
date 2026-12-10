// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldPartition/DataLayer/DataLayerLoadingPolicy.h"
#include "WorldPartition/DataLayer/DataLayerInstance.h"
#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DataLayerLoadingPolicy)

#if WITH_EDITOR
EWorldPartitionDataLayersLogicOperator UDataLayerLoadingPolicy::GetDataLayersLogicOperator() const
{
	return GetOuterUDataLayerManager()->GetWorld()->GetWorldPartition()->GetDataLayersLogicOperator();
}

bool UDataLayerLoadingPolicy::ResolveIsLoadedInEditor(TArray<const UDataLayerInstance*>& InDataLayerInstances) const
{
	check(!InDataLayerInstances.IsEmpty());
	switch (GetDataLayersLogicOperator())
	{
		case EWorldPartitionDataLayersLogicOperator::Or:
			return Algo::AnyOf(InDataLayerInstances, [](const UDataLayerInstance* DataLayerInstance) { return DataLayerInstance->IsEffectiveLoadedInEditor(); });
		case EWorldPartitionDataLayersLogicOperator::And:
			return Algo::AllOf(InDataLayerInstances, [](const UDataLayerInstance* DataLayerInstance) { return DataLayerInstance->IsEffectiveLoadedInEditor(); });
	}
	return false;
}
#endif
