// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RuntimeGen/SchedulingPolicies/PCGSchedulingPolicyBase.h"

#include "PCGCommon.h"

#include "Containers/Set.h"
#include "Hash/xxhash.h"
#include "UObject/NameTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGSchedulingPolicyBase)

void UPCGSchedulingPolicyBase::PostLoad()
{
	Super::PostLoad();
	UpdateWorldPartitionTargetGridsHash();
	UpdateWorldPartitionTargetDataLayersHash();
}

#if WITH_EDITOR
void UPCGSchedulingPolicyBase::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName PropertyName = PropertyChangedEvent.GetPropertyName();

	if (PropertyName == GET_MEMBER_NAME_CHECKED(UPCGSchedulingPolicyBase, WorldPartitionTargetGrids))
	{
		UpdateWorldPartitionTargetGridsHash();
	}
	else if (PropertyName == GET_MEMBER_NAME_CHECKED(UPCGSchedulingPolicyBase, WorldPartitionTargetDataLayers))
	{
		UpdateWorldPartitionTargetDataLayersHash();
	}
}
#endif

void UPCGSchedulingPolicyBase::UpdateWorldPartitionTargetGridsHash()
{
	if (WorldPartitionTargetGrids.IsEmpty())
	{
		WorldPartitionTargetGridsHash = 0;
		return;
	}

	// FName::ToUnstableInt gives a process-stable 64-bit identity per name.
	// Sorting these produces a deterministic byte sequence for any ordering of the same set, which XXH3 then hashes to 64 bits.
	TArray<uint64, TInlineAllocator<8>> Packed;
	Packed.Reserve(WorldPartitionTargetGrids.Num());
	for (const FName& Name : WorldPartitionTargetGrids)
	{
		Packed.Add(Name.ToUnstableInt());
	}
	Packed.Sort();

	WorldPartitionTargetGridsHash = FXxHash64::HashBuffer(Packed.GetData(), Packed.Num() * sizeof(uint64)).Hash;
}

void UPCGSchedulingPolicyBase::UpdateWorldPartitionTargetDataLayersHash()
{
	if (WorldPartitionTargetDataLayers.IsEmpty())
	{
		WorldPartitionTargetDataLayersHash = 0;
		return;
	}

	TArray<uint64, TInlineAllocator<8>> Packed;
	Packed.Reserve(WorldPartitionTargetDataLayers.Num());

	for (const TSoftObjectPtr<UDataLayerAsset>& DataLayerAsset : WorldPartitionTargetDataLayers)
	{
		if (!DataLayerAsset.IsNull())
		{
			// Hash the design-time asset identity (soft object paths), not the runtime instance names which are resolved per-world by the scheduler.
			Packed.Add(FName(DataLayerAsset.ToString()).ToUnstableInt());
		}
	}

	Packed.Sort();

	WorldPartitionTargetDataLayersHash = FXxHash64::HashBuffer(Packed.GetData(), Packed.Num() * sizeof(uint64)).Hash;
}

void UPCGSchedulingPolicyBase::SetWorldPartitionTargetDataLayers(const TArray<TSoftObjectPtr<UDataLayerAsset>>& InWorldPartitionTargetDataLayers)
{
	WorldPartitionTargetDataLayers = InWorldPartitionTargetDataLayers;
	UpdateWorldPartitionTargetDataLayersHash();
}

bool UPCGSchedulingPolicyBase::IsEquivalent(const UPCGSchedulingPolicyBase* OtherSchedulingPolicy) const
{
	if (this == OtherSchedulingPolicy)
	{
		return true;
	}

	if (!OtherSchedulingPolicy)
	{
		return false;
	}

	if (GridStreamingDependencyMode != OtherSchedulingPolicy->GridStreamingDependencyMode)
	{
		return false;
	}

	// Order-independent compare for GridsDependentOnWorldStreaming (treated as a set).
	if (GridsDependentOnWorldStreaming.Num() != OtherSchedulingPolicy->GridsDependentOnWorldStreaming.Num())
	{
		return false;
	}

	for (EPCGHiGenGrid Grid : GridsDependentOnWorldStreaming)
	{
		if (!OtherSchedulingPolicy->GridsDependentOnWorldStreaming.Contains(Grid))
		{
			return false;
		}
	}

	if (WorldPartitionTargetGrids.Num() != OtherSchedulingPolicy->WorldPartitionTargetGrids.Num())
	{
		return false;
	}

	for (const FName& GridName : WorldPartitionTargetGrids)
	{
		if (!OtherSchedulingPolicy->WorldPartitionTargetGrids.Contains(GridName))
		{
			return false;
		}
	}

	// Order-independent compare for WorldPartitionTargetDataLayers (treated as a set).
	if (WorldPartitionTargetDataLayers.Num() != OtherSchedulingPolicy->WorldPartitionTargetDataLayers.Num())
	{
		return false;
	}

	for (const TSoftObjectPtr<UDataLayerAsset>& DataLayerAsset : WorldPartitionTargetDataLayers)
	{
		if (!OtherSchedulingPolicy->WorldPartitionTargetDataLayers.Contains(DataLayerAsset))
		{
			return false;
		}
	}

	return true;
}
