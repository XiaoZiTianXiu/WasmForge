// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"

#include "Containers/Queue.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AbstractSkeletonSetCollection)

void FUAFSetGuid::Regenerate()
{
	Guid = FGuid::NewGuid();
}

bool FUAFSetGuid::IsValid() const
{
	return Guid.IsValid();
}

#if WITH_EDITOR

void UAbstractSkeletonSetCollection::PostLoad()
{
	Super::PostLoad();

#if WITH_EDITORONLY_DATA
	if (!SetHierarchy_DEPRECATED.IsEmpty())
	{
		TMap<FName, FUAFSetGuid> SetNameToGuid;
		
		check(Sets.IsEmpty());
		for (const FUAFSet& OldSet : SetHierarchy_DEPRECATED)
		{
			FUAFSet NewSet;
			NewSet.SetName = OldSet.SetName;
			NewSet.Guid.Regenerate();
			if (!OldSet.ParentSetName_DEPRECATED.IsNone())
			{
				NewSet.ParentGuid = SetNameToGuid.FindChecked(OldSet.ParentSetName_DEPRECATED);
			}

			Sets.Add(NewSet);
			SetNameToGuid.Add(NewSet.SetName, NewSet.Guid);
		}

		SetHierarchy_DEPRECATED.Empty();
		(void)MarkPackageDirty();
	}
#endif // WITH_EDITORONLY_DATA
}

void UAbstractSkeletonSetCollection::PostEditUndo()
{
	Super::PostEditUndo();

	OnSetsChanged.Broadcast();
}

#endif // WITH_EDITOR

void UAbstractSkeletonSetCollection::PostDuplicate(bool bDuplicateForPIE)
{
	Super::PostDuplicate(bDuplicateForPIE);
	
#if WITH_EDITOR
	if (!bDuplicateForPIE)
	{
		TMap<FUAFSetGuid, FUAFSetGuid> OldToNewGuid;
		
		for (FUAFSet& Set : Sets)
		{
			FUAFSetGuid OldGuid = Set.Guid;
			
			Set.Guid.Regenerate();

			OldToNewGuid.Add(OldGuid, Set.Guid);
		}

		for (FUAFSet& Set : Sets)
		{
			if (Set.ParentGuid.IsValid())
			{
				Set.ParentGuid = OldToNewGuid.FindChecked(Set.ParentGuid);
			}
		}
	}
#endif
}

FUAFSetGuid UAbstractSkeletonSetCollection::AddSet(const FName InSetName, const FUAFSetGuid& InParentSet)
{
	if (!IsValidSetName(InSetName))
	{
		return FUAFSetGuid();
	}

	if (HasSet(InSetName))
	{
		return FUAFSetGuid(); // Set with this name already exists
	}

	if (InParentSet.IsValid() && !HasSet(InParentSet))
	{
		return FUAFSetGuid(); // Attempting to add to parent set that we don't own
	}

	Modify();

	FUAFSet& NewSet = Sets.AddDefaulted_GetRef();
	NewSet.SetName = InSetName;
	NewSet.Guid.Regenerate();
	NewSet.ParentGuid = InParentSet;
	
	SortSetHierarchy();

#if WITH_EDITOR
	OnSetsChanged.Broadcast();
#endif

	return NewSet.Guid;
}

bool UAbstractSkeletonSetCollection::HasSet(const FName InSetName) const
{
	return GetSetIndex(InSetName) != INDEX_NONE;
}

bool UAbstractSkeletonSetCollection::HasSet(const FUAFSetGuid& InSetGuid) const
{
	return GetSetIndex(InSetGuid) != INDEX_NONE;
}

bool UAbstractSkeletonSetCollection::RenameSet(const FUAFSetGuid& InSetGuid, const FName NewSetName)
{
	if (!IsValidSetName(NewSetName))
	{
		return false;
	}

	if (HasSet(NewSetName))
	{
		return false; // Set with this name already exists
	}

	FUAFSet* Set = FindSet(InSetGuid);
	if (!Set)
	{
		return false;
	}

	Modify();

	Set->SetName = NewSetName;

#if WITH_EDITOR
	OnSetsChanged.Broadcast();
#endif

	return true;
}

bool UAbstractSkeletonSetCollection::RemoveSet(const FUAFSetGuid& SetGuid)
{
	const int32 SetIndex = GetSetIndex(SetGuid);
	if (SetIndex == INDEX_NONE)
	{
		return false;
	}

	const FUAFSet& SetToRemove = Sets[SetIndex]; 

	Modify();
	
	// Reparent all children of the set we're removing
	for (FUAFSet& Set : Sets)
	{
		if (Set.ParentGuid == SetToRemove.Guid)
		{
			Set.ParentGuid = SetToRemove.ParentGuid;
		}
	}

	Sets.RemoveAt(SetIndex);

#if WITH_EDITOR
	OnSetsChanged.Broadcast();
#endif

	return true;
}

bool UAbstractSkeletonSetCollection::ReparentSet(const FUAFSetGuid& SetGuid, const FUAFSetGuid& NewParentSetGuid)
{
	if (NewParentSetGuid.IsValid() && !HasSet(NewParentSetGuid))
	{
		return false; // Attempting to reparent to set we don't own
	}
	
	FUAFSet* Set = FindSet(SetGuid);
	if (!Set)
	{
		return false;
	}
	
	if (SetGuid == NewParentSetGuid || IsDescendantOf(NewParentSetGuid, SetGuid))
	{
		return false;
	}

	Modify();
	
	Set->ParentGuid = NewParentSetGuid;
	SortSetHierarchy();

#if WITH_EDITOR
		OnSetsChanged.Broadcast();
#endif
		
	return true;
}

bool UAbstractSkeletonSetCollection::ReorderSiblingSets(const FUAFSetGuid& SetA, EOrdering Ordering, const FUAFSetGuid& SetB)
{
	if (!HasSet(SetA) || !HasSet(SetB))
	{
		return false;
	}

	if (!IsSiblingOf(SetA, SetB))
	{
		return false;
	}

	const int32 IndexA = GetSetIndex(SetA);
	const int32 IndexB = GetSetIndex(SetB);

	Modify();

	// Remove SetA from its current position, adjusting SetB's index if needed
	const FUAFSet SetACopy = Sets[IndexA];
	Sets.RemoveAt(IndexA);

	const int32 AdjustedIndexB = (IndexA < IndexB) ? IndexB - 1 : IndexB;

	if (Ordering == EOrdering::Before)
	{
		Sets.Insert(SetACopy, AdjustedIndexB);
	}
	else
	{
		Sets.Insert(SetACopy, AdjustedIndexB + 1);
	}

	// SortSetHierarchy uses the relative order of siblings in Sets to determine
	// children order, so this will correctly rebuild the full topological order
	SortSetHierarchy();

#if WITH_EDITOR
	OnSetsChanged.Broadcast();
#endif

	return true;
}

const TArrayView<const FUAFSet> UAbstractSkeletonSetCollection::GetSetHierarchy() const
{
	return Sets;
}

bool UAbstractSkeletonSetCollection::IsValidSetName(const FName SetName) const
{
	return !SetName.IsNone();
}

int32 UAbstractSkeletonSetCollection::GetSetIndex(const FName SetName) const
{
	for (int32 SetIndex = 0; SetIndex < Sets.Num(); ++SetIndex)
	{
		const FUAFSet Set = Sets[SetIndex];

		if (Set.SetName == SetName)
		{
			return SetIndex;
		}
	}

	return INDEX_NONE;
}

int32 UAbstractSkeletonSetCollection::GetSetIndex(const FUAFSetGuid& InSetGuid) const
{
	return Sets.IndexOfByPredicate([InSetGuid](const FUAFSet& Set)
	{
		return Set.Guid == InSetGuid;
	});
}

FUAFSet* UAbstractSkeletonSetCollection::FindSet(const FUAFSetGuid& InSetGuid)
{
	return Sets.FindByPredicate([InSetGuid](const FUAFSet& Set)
	{
		return Set.Guid == InSetGuid;
	});
}

const FUAFSet* UAbstractSkeletonSetCollection::FindSet(const FUAFSetGuid& InSetGuid) const
{
	return Sets.FindByPredicate([InSetGuid](const FUAFSet& Set)
	{
		return Set.Guid == InSetGuid;
	});
}

bool UAbstractSkeletonSetCollection::IsDescendantOf(const FUAFSetGuid& SetGuid, const FUAFSetGuid& AncestorSetGuid) const
{
	if (!SetGuid.IsValid())
	{
		return false;
	}
	
	const FUAFSet* Set = FindSet(SetGuid);
	check(Set);

	FUAFSetGuid ParentSetGuid = Set->ParentGuid;
	
	while (ParentSetGuid.IsValid())
	{
		if (ParentSetGuid == AncestorSetGuid)
		{
			return true;
		}

		const FUAFSet* ParentSet = FindSet(ParentSetGuid);
		check(ParentSet);
		
		ParentSetGuid = ParentSet->ParentGuid;
	}

	return false;
}

bool UAbstractSkeletonSetCollection::IsSiblingOf(const FUAFSetGuid& SetGuid, const FUAFSetGuid& SiblingSetGuid) const
{
	if (SetGuid == SiblingSetGuid)
	{
		return false;
	}

	const FUAFSet* Set = FindSet(SetGuid);
	const FUAFSet* SiblingSet = FindSet(SiblingSetGuid);
	check(Set && SiblingSet); // Guids are not owned by this set collection

	return Set->ParentGuid == SiblingSet->ParentGuid;
}

FName UAbstractSkeletonSetCollection::FindSetName(const FUAFSetGuid& SetGuid) const
{
	const FUAFSet* Set = FindSet(SetGuid);
	return Set ? Set->SetName : NAME_None;
}

FUAFSetGuid UAbstractSkeletonSetCollection::FindSetGuid(const FName SetName) const
{
	const int32 SetIndex = GetSetIndex(SetName);
	return SetIndex == INDEX_NONE ? FUAFSetGuid() : Sets[SetIndex].Guid;
}

void UAbstractSkeletonSetCollection::SortSetHierarchy()
{
	struct FNode
	{
		FUAFSetGuid SetGuid;
		TArray<FUAFSetGuid> Children;
		int32 InDegree = 0;
	};

	TMap<FUAFSetGuid, FNode> Graph;

	for (const FUAFSet& Set : Sets)
	{
		FNode Node;
		Node.SetGuid = Set.Guid;
		
		Graph.Add(Set.Guid, Node);
	}

	for (const FUAFSet& Set : Sets)
	{
		if (Set.ParentGuid.IsValid())
		{
			Graph[Set.ParentGuid].Children.Add(Set.Guid);
			++Graph[Set.Guid].InDegree;
		}
	}

	TQueue<FUAFSetGuid> NodeQueue;
	for (const FUAFSet& Set : Sets)
	{
		const FNode& ItemNode = Graph[Set.Guid];
		if (ItemNode.InDegree == 0)
		{
			NodeQueue.Enqueue(ItemNode.SetGuid);
		}
	}

	TArray<FUAFSet> SortedArray;

	while (!NodeQueue.IsEmpty())
	{
		FUAFSetGuid SetGuid;
		NodeQueue.Dequeue(SetGuid);

		if (SetGuid.IsValid())
		{
			SortedArray.Add(*FindSet(SetGuid));
		}

		for (const FUAFSetGuid& Child : Graph[SetGuid].Children)
		{
			--Graph[Child].InDegree;
			if (Graph[Child].InDegree == 0)
			{
				NodeQueue.Enqueue(Child);
			}
		}
	}

	ensureMsgf(Sets.Num() == SortedArray.Num(), TEXT("Cycle found in the DAG"));
	Sets = SortedArray;
}

#if WITH_EDITOR

FDelegateHandle UAbstractSkeletonSetCollection::RegisterOnSetsChanged(FSimpleMulticastDelegate::FDelegate&& InDelegate)
{
	return OnSetsChanged.Add(InDelegate);
}

bool UAbstractSkeletonSetCollection::UnregisterOnSetsChanged(const FDelegateHandle InHandle)
{
	return OnSetsChanged.Remove(InHandle);
}

#endif // WITH_EDITOR