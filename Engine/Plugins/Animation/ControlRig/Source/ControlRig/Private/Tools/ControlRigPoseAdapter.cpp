// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/ControlRigPoseAdapter.h"
#include "Rigs/RigHierarchy.h"
#include "ControlRig.h"
#include "BoneContainer.h"
#include "Animation/NodeMappingContainer.h"
#include "Algo/Sort.h"

/*
 * Call order and index/mapping contract
 * ======================================
 *
 * INITIALIZATION (once, inside CacheBones_AnyThread)
 *   FControlRigHierarchyMappings::InitializeInstance()
 *     -- creates the FControlRigPoseAdapter instance
 *
 * PER-LOD / MAPPING REBUILD (CacheBones_AnyThread, or ExecuteControlRig when topology changes)
 *   1. InHierarchy->UnlinkPoseAdapter()
 *        -- detaches the adapter; PostLinked state is cleared
 *   2. UpdateInputOutputMappingIfRequired(NodeNames, Hierarchy, BoneContainer, ...)
 *        -- resets all maps; builds ElementIndexToPoseIndex and PoseIndexToElementIndex
 *           by matching compact-pose bone names against rig hierarchy bone names
 *        -- checks parent-hierarchy mismatch to determine bTransferInLocalSpace
 *        -- CommitBoneMappings():
 *             LocalPoseIndices[i]  = storage slot of local  transform for compact pose bone i
 *             GlobalPoseIndices[i] = storage slot of global transform for compact pose bone i
 *             MappedPoseBoneIndices / SortedLocal/GlobalStorageIndices are parallel sorted arrays
 *             (sorted by local storage index) used by the hot-path copy loops
 *             LastStorageLayoutVersion is snapshotted here
 *        -- UpdateDirtyStates(): marks local=dirty / global=not-dirty (global is primary after
 *           a mapping rebuild because no input pose has been written yet)
 *   3. InHierarchy->LinkPoseAdapter(PoseAdapter)
 *        -> PostLinked():
 *             forces compute of InitialLocal + CurrentLocal for all transform elements
 *             builds the Dependents list (non-bone elements whose global depends on mapped bones)
 *             calls UpdateDirtyStates(bLocalIsPrimary=true): local=not-dirty / global=dirty
 *
 * PER-FRAME (ExecuteControlRig, called from Evaluate_AnyThread)
 *   UpdateInput():
 *     a. reset unmapped bones to their initial local transforms (BonesToResetToInitial)
 *     b. MarkDependentsDirty()  -- ensures dependent controls recompute from updated locals
 *     c. CopyLocalBonesFrom()   -- bulk-copies compact pose locals into hierarchy storage slots
 *     d. UpdateDirtyStates(bLocalIsPrimary=true)
 *          -- local=not-dirty / global=dirty for all mapped bones
 *          -- rig FK evaluator sees clean locals and propagates globals
 *
 *   ControlRig->Evaluate_AnyThread()
 *     -- FK solve runs; writes global transforms; leaves globals=not-dirty / locals=dirty
 *     -- Construction event may fire inside Evaluate_AnyThread (e.g. Sequencer parent-space
 *        change requested via RequestConstruction after CacheBones). PostConstruction can
 *        rebuild the hierarchy, changing topology. If IsUpdateToDate() is false afterward,
 *        PerformUpdateToDate() re-commits mappings and UpdateDirtyStatesAfterEvaluate()
 *        flips to global=not-dirty/local=dirty so ConvertToLocalPose reads FK-solved globals.
 *
 *   UpdateOutput():
 *     a. ConvertToLocalPose() / ConvertToGlobalPose() -- derives missing space from dirty slots
 *     b. CopyLocalBonesTo()  -- bulk-copies hierarchy locals back into the compact pose
 */

void FControlRigPoseAdapter::PostLinked(URigHierarchy* InHierarchy)
{
	LLM_SCOPE_BYTAG(ControlRig_PoseAdapter);
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_FUNC()

	FRigHierarchyPoseAdapter::PostLinked(InHierarchy);

	// Sync version so UpdateDirtyStates (called at the end of PostLinked) doesn't fire the
	// stale ensure before CommitBoneMappings has had a chance to run.
	LastStorageLayoutVersion = InHierarchy->GetStorageLayoutVersion();

	// Make sure to compute all local transforms in initial and local
	const TArray<FRigTransformElement*> TransformElements = InHierarchy->GetElementsOfType<FRigTransformElement>();
	for (FRigTransformElement* TransformElement : TransformElements)
	{
		(void)InHierarchy->GetTransform(TransformElement, ERigTransformType::InitialLocal);
		(void)InHierarchy->GetTransform(TransformElement, ERigTransformType::CurrentLocal);
	}

	// Set up a list of dependents in the hierarchy of the rig to be reset to initial on execute
	TArray<FRigTransformElement*> DependentTransformElements;

	struct Local
	{
		static bool ProcessTransformElement(FControlRigPoseAdapter* InPoseAdapter, TArray<FRigTransformElement*>& InDependentTransformElements, FRigTransformElement* InTransformElement)
		{
			if (InTransformElement == nullptr)
			{
				return false;
			}

			if (InPoseAdapter->ElementIndexToPoseIndex.Contains((uint16)InTransformElement->GetIndex()))
			{
				return true;
			}

			if (InDependentTransformElements.Contains(InTransformElement))
			{
				return true;
			}

			const FRigBaseElementParentArray& ParentElements = InPoseAdapter->GetHierarchy()->GetParents(InTransformElement);
			for (const FRigBaseElement* ParentElement : ParentElements)
			{
				if (ProcessTransformElement(InPoseAdapter, InDependentTransformElements, Cast<FRigTransformElement>(const_cast<FRigBaseElement*>(ParentElement))))
				{
					InDependentTransformElements.AddUnique(InTransformElement);
					return true;
				}
			}

			return false;
		}
	};

	for (FRigTransformElement* TransformElement : TransformElements)
	{
		Local::ProcessTransformElement(this, DependentTransformElements, TransformElement);
	}

	Dependents.Reset();
	Dependents.Reserve(DependentTransformElements.Num() * 3);

	for (FRigTransformElement* DependentTransformElement : DependentTransformElements)
	{
		// skip bones - since they are taking care of by BonesToResetToInitial
		if (const FRigBoneElement* BoneElement = Cast<FRigBoneElement>(DependentTransformElement))
		{
			// skip bones if they are not user defined - and if the parent of the bone is not a dependent as well
			if (BoneElement->BoneType == ERigBoneType::Imported &&
				!DependentTransformElements.Contains(BoneElement->GetParent()))
			{
				continue;
			}
		}

		FRigControlElement* DependentControlElement = Cast<FRigControlElement>(DependentTransformElement);
		if (DependentControlElement && DependentControlElement->IsAnimationChannel())
		{
			continue;
		}

		const TStaticArray<int32, ERigTransformType::NumTransformTypes>& PoseIndices = DependentTransformElement->GetDirtyState().GetIndices();
		Dependents.Emplace(DependentTransformElement->GetKeyAndIndex(), ERigTransformStorageType::Pose,
			PoseIndices[ERigTransformType::CurrentLocal], PoseIndices[ERigTransformType::CurrentGlobal]);
		if (DependentControlElement)
		{
			const TStaticArray<int32, ERigTransformType::NumTransformTypes>& OffsetIndices = DependentControlElement->GetOffsetDirtyState().GetIndices();
			Dependents.Emplace(DependentTransformElement->GetKeyAndIndex(), ERigTransformStorageType::Offset,
				OffsetIndices[ERigTransformType::CurrentLocal], OffsetIndices[ERigTransformType::CurrentGlobal]);
			const TStaticArray<int32, ERigTransformType::NumTransformTypes>& ShapeIndices = DependentControlElement->GetShapeDirtyState().GetIndices();
			Dependents.Emplace(DependentTransformElement->GetKeyAndIndex(), ERigTransformStorageType::Shape,
				ShapeIndices[ERigTransformType::CurrentLocal], ShapeIndices[ERigTransformType::CurrentGlobal]);
		}
	}

	// Update dirty states
	static constexpr bool bLocalIsPrimary = true;
	UpdateDirtyStates(InHierarchy, bLocalIsPrimary);

}

void FControlRigPoseAdapter::PreUnlinked(URigHierarchy* InHierarchy)
{
	LLM_SCOPE_BYTAG(ControlRig_PoseAdapter);
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_FUNC()

	// All cached storage indices reference the hierarchy we are about to unlink from.
	// Clearing them ensures IsUpdateToDate returns false on relink, forcing the next
	// UpdateInputOutputMappingIfRequired to rebuild against the new hierarchy. Without
	// this, a fresh URigHierarchy (e.g. after Blueprint reinstance) inherits the old
	// hierarchy's storage indices and CopyLocalBones* reads/writes the wrong slots.
	// Pre-refactor PreUnlinked cleared ElementIndexToPoseIndex/PoseIndexToElementIndex
	// via UnlinkTransformStorage; the storage-index caches below are new post CL 54137747.
	Dependents.Reset();
	LocalPoseIndices.Reset();
	GlobalPoseIndices.Reset();
	MappedPoseBoneIndices.Reset();
	SortedLocalStorageIndices.Reset();
	SortedGlobalStorageIndices.Reset();
	ElementIndexToPoseIndex.Reset();
	PoseIndexToElementIndex.Reset();

	// These two are per-bone rather than per-storage-slot, so they do not reference the hierarchy.
	// Clear them anyway: ConvertToLocalPose and ConvertToGlobalPose assert that all four per-bone
	// arrays agree in length. Leaving these populated while the storage-index arrays are empty
	// breaks that invariant, and any convert before the next mapping rebuild asserts.
	ParentPoseIndices.Reset();
	RequiresHierarchyForSpaceConversion.Reset();

	FRigHierarchyPoseAdapter::PreUnlinked(InHierarchy);
}

bool FControlRigPoseAdapter::IsUpdateToDate(const URigHierarchy* InHierarchy) const
{
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_FUNC()

	if (!IsLinkedTo(InHierarchy))
	{
		return false;
	}
	if (LastStorageLayoutVersion != InHierarchy->GetStorageLayoutVersion())
	{
		return false;
	}
	return !LocalPoseIndices.IsEmpty() && !GlobalPoseIndices.IsEmpty();
}

void FControlRigPoseAdapter::UpdateInputOutputMappingIfRequired(const TArray<FName>& NodeNames
	, URigHierarchy* InHierarchy
	, const FBoneContainer& InRequiredBones
	, const TWeakObjectPtr<UNodeMappingContainer>& InNodeMappingContainer
	, bool bInTransferPoseInGlobalSpace
	, bool bInResetInputPoseToInitial)
{
	LLM_SCOPE_BYTAG(ControlRig_PoseAdapter);
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_FUNC()

	if (InHierarchy == nullptr)
	{
		return;
	}

	ParentPoseIndices.Reset();
	RequiresHierarchyForSpaceConversion.Reset();
	ElementIndexToPoseIndex.Reset();
	PoseIndexToElementIndex.Reset();

	const int32 NumBonesInPose = InRequiredBones.GetCompactPoseNumBones();
	LocalPoseIndices.Reset(NumBonesInPose);
	GlobalPoseIndices.Reset(NumBonesInPose);
	MappedPoseBoneIndices.Reset(NumBonesInPose);
	HierarchyCurveLookup.Reset();

	ParentPoseIndices.Reserve(NumBonesInPose);
	RequiresHierarchyForSpaceConversion.Reserve(NumBonesInPose);
	
	LocalPoseIndices.Init(INDEX_NONE, NumBonesInPose);
	GlobalPoseIndices.Init(INDEX_NONE, NumBonesInPose);

	bTransferInLocalSpace = !(bInTransferPoseInGlobalSpace || InNodeMappingContainer.IsValid());

	for (int32 Index = 0; Index < NumBonesInPose; Index++)
	{
		ParentPoseIndices.AddDefaulted();

		const FCompactPoseBoneIndex ParentBoneIndex = InRequiredBones.GetParentBoneIndex(FCompactPoseBoneIndex(Index));
		if (ParentBoneIndex.IsValid())
		{
			ParentPoseIndices[Index] = ParentBoneIndex;
		}
		RequiresHierarchyForSpaceConversion.Add(false);
	}

	TArray<int32> MappedBoneElementIndices;
	if (InRequiredBones.IsValid())
	{
		ElementIndexToPoseIndex.Reserve(NumBonesInPose);
		PoseIndexToElementIndex.Reserve(NumBonesInPose);

		// Use the mesh's reference skeleton to resolve bone names, not the skeleton asset --
		// they can differ for retargeted/custom-skeleton characters and would zero the mapping.
		const FReferenceSkeleton& MeshRefSkeleton = InRequiredBones.GetReferenceSkeleton();
		const TArray<FBoneIndexType>& BoneIndicesArray = InRequiredBones.GetBoneIndicesArray();

		// @todo: thread-safe? probably not in editor, but it may not be a big issue in editor
		if (InNodeMappingContainer.IsValid())
		{
			// get target to source mapping table - this is reversed mapping table
			TMap<FName, FName> TargetToSourceMappingTable;
			InNodeMappingContainer->GetTargetToSourceMappingTable(TargetToSourceMappingTable);

			// now fill up node name
			for (uint16 Index = 0; Index < NumBonesInPose; ++Index)
			{
				// get bone name, and find reverse mapping
				const FName TargetNodeName = MeshRefSkeleton.GetBoneName(BoneIndicesArray[Index]);
				const FName* BoneName = TargetToSourceMappingTable.Find(TargetNodeName);
				if (BoneName)
				{
					if (AddBoneMapping(InHierarchy, NodeNames, MappedBoneElementIndices, *BoneName, Index))
					{
						continue;
					}
				}
				PoseIndexToElementIndex.Add(INDEX_NONE);
			}
		}
		else
		{
			// even if not mapped, we map only node that exists in the Control Rig
			TSet<FName, DefaultKeyFuncs<FName>, TInlineSetAllocator<256>> NodeNamesSet(NodeNames);
			for (uint16 Index = 0; Index < NumBonesInPose; ++Index)
			{
				const FName& BoneName = MeshRefSkeleton.GetBoneName(BoneIndicesArray[Index]);
				if (NodeNamesSet.Contains(BoneName))
				{
					if (AddBoneMapping(InHierarchy, NodeNames, MappedBoneElementIndices, BoneName, Index))
					{
						continue;
					}
				}
				PoseIndexToElementIndex.Add(INDEX_NONE);
			}
		}

		// once we know all of the bones we are going to transfer - we can check if any of these bones has a different parenting
		// relationship in the skeleton used in the anim graph vs the hierarchy in the rig. in that case we have to transfer in global
		if (bTransferInLocalSpace)
		{
			for (const int32& BoneElementIndex : MappedBoneElementIndices)
			{
				const int32 HierarchyParentIndex = InHierarchy->GetFirstParent(BoneElementIndex);
				const int16 PoseIndex = ElementIndexToPoseIndex.FindChecked(BoneElementIndex);
				const FCompactPoseBoneIndex CompactPoseParentIndex(ParentPoseIndices[PoseIndex]);

				FName HierarchyParentName(NAME_None);
				FName PoseParentName(NAME_None);

				if (HierarchyParentIndex != INDEX_NONE)
				{
					HierarchyParentName = InHierarchy->Get(HierarchyParentIndex)->GetFName();
				}
				if (CompactPoseParentIndex.IsValid())
				{
					const FBoneIndexType ParentMeshBoneIndex = BoneIndicesArray[CompactPoseParentIndex.GetInt()];
					if (MeshRefSkeleton.IsValidIndex(ParentMeshBoneIndex))
					{
						PoseParentName = MeshRefSkeleton.GetBoneName(ParentMeshBoneIndex);
					}
				}

				if (HierarchyParentName.IsEqual(PoseParentName, ENameCase::CaseSensitive))
				{
					continue;
				}

				RequiresHierarchyForSpaceConversion[PoseIndex] = true;
				check(PoseIndexToElementIndex[PoseIndex] != INDEX_NONE);
				bTransferInLocalSpace = false;
			}
		}

		// only reset the full pose if we are not mapping all bones
		const TArray<FRigBoneElement*>& HierarchyBones = InHierarchy->GetBoneElements();
		const bool bMapsAllBones = MappedBoneElementIndices.Num() == HierarchyBones.Num();
		BonesToResetToInitial.Reset();
		bRequiresResetPoseToInitial = bInResetInputPoseToInitial && !bMapsAllBones;

		if (bRequiresResetPoseToInitial)
		{
			BonesToResetToInitial.Reserve(HierarchyBones.Num() - MappedBoneElementIndices.Num());

			// bone is mapped stores sub indices (bone index within the list of bones)
			TArray<bool> BoneIsMapped;
			BoneIsMapped.AddZeroed(HierarchyBones.Num());
			for (const int32& MappedTransformIndex : MappedBoneElementIndices)
			{
				const FRigBaseElement* MappedElement = InHierarchy->Get(MappedTransformIndex);
				check(MappedElement);
				BoneIsMapped[MappedElement->GetSubIndex()] = true;
			}

			// when we want to know which bones to reset we want to convert back to a global index
			for (int32 UnmappedBoneIndex = 0; UnmappedBoneIndex < BoneIsMapped.Num(); UnmappedBoneIndex++)
			{
				if (!BoneIsMapped[UnmappedBoneIndex])
				{
					BonesToResetToInitial.Add(HierarchyBones[UnmappedBoneIndex]->GetIndex());
				}
			}
		}

		CommitBoneMappings(InHierarchy);
		UpdateDirtyStates(InHierarchy);
	}
}

PRAGMA_DISABLE_DEPRECATION_WARNINGS
void FControlRigPoseAdapter::UpdateInputOutputMappingIfRequired(UControlRig* InControlRig
	, URigHierarchy* InHierarchy
	, const FBoneContainer& InRequiredBones
	, const TWeakObjectPtr<UNodeMappingContainer>& InNodeMappingContainer
	, bool bInTransferPoseInGlobalSpace
	, bool bInResetInputPoseToInitial)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FControlRigPoseAdapter::UpdateInputOutputMappingIfRequired);
	TArray<FName> NodeNames;
	TArray<FNodeItem> NodeItems;
	if (InControlRig)
	{
		InControlRig->GetMappableNodeData(NodeNames, NodeItems);
	}
	UpdateInputOutputMappingIfRequired(NodeNames, InHierarchy, InRequiredBones, InNodeMappingContainer, bInTransferPoseInGlobalSpace, bInResetInputPoseToInitial);
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

void FControlRigPoseAdapter::CopyLocalBonesFrom(const FCompactPose& InPose)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FControlRigPoseAdapter::CopyLocalBonesFrom);
	URigHierarchy* Hierarchy = GetHierarchy();
	if (!Hierarchy)
	{
		return;
	}

	FRigHierarchyStorage& HierarchyStorage = Hierarchy->GetRigHierarchyStorage();
	FRigHierarchyStorage::FTransformsStorage& TransformsStorage = HierarchyStorage.GetTransformsStorage();

	TArrayView<const FTransform> Bones(InPose.GetBones());
	check(Bones.Num() == LocalPoseIndices.Num());

	// ExecuteControlRig re-runs PerformUpdateToDate after Evaluate_AnyThread() if topology changed,
	// so by the time we reach here LastStorageLayoutVersion should match the current version.
	// The if is the security guard; the ensure inside is diagnostic for the failure case only.
	{
		const uint32 CurrentVersion = Hierarchy->GetStorageLayoutVersion();
		if (LastStorageLayoutVersion != CurrentVersion)
		{
			ensureMsgf(false,
				TEXT("FControlRigPoseAdapter::CopyLocalBonesFrom: topology changed since CommitBoneMappings "
					 "(version cached=%u current=%u). Mapping is stale."),
				LastStorageLayoutVersion, CurrentVersion);
			return;
		}
	}

	const int32 NumMapped = MappedPoseBoneIndices.Num();
	for (int32 J = 0; J < NumMapped; J++)
	{
		TransformsStorage[SortedLocalStorageIndices[J]] = Bones[MappedPoseBoneIndices[J]];
	}
}

void FControlRigPoseAdapter::CopyLocalBonesTo(FCompactPose& InPose) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FControlRigPoseAdapter::CopyLocalBonesTo);
	URigHierarchy* Hierarchy = GetHierarchy();
	if (!Hierarchy)
	{
		return;
	}

	FRigHierarchyStorage& HierarchyStorage = Hierarchy->GetRigHierarchyStorage();
	FRigHierarchyStorage::FTransformsStorage& TransformsStorage = HierarchyStorage.GetTransformsStorage();

	TArrayView<FTransform> Bones = InPose.GetMutableBones();
	check(LocalPoseIndices.Num() == Bones.Num());

	// Same invariant as CopyLocalBonesFrom.
	{
		const uint32 CurrentVersion = Hierarchy->GetStorageLayoutVersion();
		if (LastStorageLayoutVersion != CurrentVersion)
		{
			ensureMsgf(false,
				TEXT("FControlRigPoseAdapter::CopyLocalBonesTo: topology changed since CommitBoneMappings "
					 "(version cached=%u current=%u). Mapping is stale."),
				LastStorageLayoutVersion, CurrentVersion);
			return;
		}
	}

	// Iterate pose-monotonic to keep Bones[] writes sequential (no RFO penalty).
	// LocalPoseIndices is indexed by pose index; INDEX_NONE marks unmapped slots.
	// TransformsStorage reads scatter, which is the cheap direction.
	const int32 NumBones = LocalPoseIndices.Num();
	for (int32 I = 0; I < NumBones; I++)
	{
		const int32 StorageIdx = LocalPoseIndices[I];
		if (StorageIdx != INDEX_NONE)
		{
			Bones[I] = TransformsStorage[StorageIdx];
		}
	}
}

void FControlRigPoseAdapter::SetHierarchyCurvesLookup(const TArray<FRigCurveElement*>& InHierarchyCurves)
{
	LLM_SCOPE_BYTAG(ControlRig_PoseAdapter);
	const int32 NumHierarchyCurves = InHierarchyCurves.Num();
	if (GetHierarchyCurveLookup().Num() != NumHierarchyCurves)
	{
		HierarchyCurveLookup.Reset();
		HierarchyCurveLookup.Reserve(NumHierarchyCurves);
		for (int32 Index = 0; Index < NumHierarchyCurves; Index++)
		{
			HierarchyCurveLookup.Add(InHierarchyCurves[Index]->GetFName(), Index);
		}
	}
}

void FControlRigPoseAdapter::SetPoseCurveToHierarchyCurve(const TArray<FRigCurveElement*>& InHierarchyCurves, const FBlendedCurve& InCurve)
{
	LLM_SCOPE_BYTAG(ControlRig_PoseAdapter);
	PoseCurveToHierarchyCurve.SetNumUninitialized(InCurve.Num(), EAllowShrinking::No);

	FRigHierarchyStorage& HierarchyStorage = GetHierarchy()->GetRigHierarchyStorage();

	int32 CurveIndex = 0;
	InCurve.ForEachElement([this, &HierarchyStorage , &CurveIndex, &InHierarchyCurves](const UE::Anim::FCurveElement& InCurveElement)
		{
			PoseCurveToHierarchyCurve[CurveIndex] = INDEX_NONE;

			// the index stored here is the sub index of the curve (the index of the curve within the list of curves)
			if (const int32* IndexPtr = HierarchyCurveLookup.Find(InCurveElement.Name))
			{
				const int32& Index = *IndexPtr;
				FRigCurveElement* HierarchyCurve = InHierarchyCurves[Index];

				// when setting the curve we need to mark it as "value set", otherwise the copy
				// pose may reset it to unset - thus we'll loose the value that was just copied in.
				HierarchyCurve->Set(HierarchyStorage, InCurveElement.Value, true);
				PoseCurveToHierarchyCurve[CurveIndex] = Index;
			}
			CurveIndex++;
		});
}

bool FControlRigPoseAdapter::AddBoneMapping(URigHierarchy* InHierarchy, const TArray<FName>& NodeNames, TArray<int32>& MappedBoneElementIndices, const FName& BoneName, uint16 Index)
{
	LLM_SCOPE_BYTAG(ControlRig_PoseAdapter);
	const int32 ElementIndex = InHierarchy->GetIndex({ BoneName, ERigElementType::Bone });
	if (ElementIndex != INDEX_NONE)
	{
		MappedBoneElementIndices.Add(ElementIndex);
		ElementIndexToPoseIndex.Add(static_cast<uint16>(ElementIndex), Index);
		PoseIndexToElementIndex.Add(ElementIndex);

		return true;
	}
	return false;
}

void FControlRigPoseAdapter::CommitBoneMappings(URigHierarchy* InHierarchy)
{
	LLM_SCOPE_BYTAG(ControlRig_PoseAdapter);
	TRACE_CPUPROFILER_EVENT_SCOPE(FControlRigPoseAdapter::CommitBoneMappings);
	const int32 NumBones = LocalPoseIndices.Num();
	MappedPoseBoneIndices.Reset(NumBones);
	SortedLocalStorageIndices.Reset(NumBones);
	SortedGlobalStorageIndices.Reset(NumBones);

	// Populate per-pose-index storage indices from the canonical hierarchy layout.
	// Hierarchy bone storage is NOT reordered -- bones remain in their natural order.
	LocalPoseIndices.Init(INDEX_NONE, NumBones);
	GlobalPoseIndices.Init(INDEX_NONE, NumBones);
	for (int32 I = 0; I < PoseIndexToElementIndex.Num(); I++)
	{
		const int32 ElementIndex = PoseIndexToElementIndex[I];
		if (ElementIndex == INDEX_NONE)
		{
			continue;
		}
		const FRigTransformElement* Element = CastChecked<FRigTransformElement>(InHierarchy->Get(ElementIndex));
		MappedPoseBoneIndices.Add((uint16)I);
		LocalPoseIndices[I]  = Element->GetTransform().Current.Local.GetStorageIndex();
		GlobalPoseIndices[I] = Element->GetTransform().Current.Global.GetStorageIndex();
	}

	// Sort mapped bones by local storage index so hot-path copy loops access storage
	// sequentially without reordering the hierarchy storage itself.
	struct FBoneCopyEntry { int32 LocalIdx; int32 GlobalIdx; uint16 PoseIdx; };
	TArray<FBoneCopyEntry> Entries;
	Entries.Reserve(MappedPoseBoneIndices.Num());
	for (const uint16 PoseIdx : MappedPoseBoneIndices)
	{
		Entries.Add({ LocalPoseIndices[PoseIdx], GlobalPoseIndices[PoseIdx], PoseIdx });
	}
	Entries.Sort([](const FBoneCopyEntry& A, const FBoneCopyEntry& B)
	{
		return A.LocalIdx < B.LocalIdx;
	});
	MappedPoseBoneIndices.Reset(Entries.Num());
	for (const FBoneCopyEntry& E : Entries)
	{
		MappedPoseBoneIndices.Add(E.PoseIdx);
		SortedLocalStorageIndices.Add(E.LocalIdx);
		SortedGlobalStorageIndices.Add(E.GlobalIdx);
	}

	LastStorageLayoutVersion = InHierarchy->GetStorageLayoutVersion();
}

#if WITH_DEV_AUTOMATION_TESTS
void FControlRigPoseAdapter::SetTestData(int32 NummBones, const TArray<FCompactPoseBoneIndex>& InParentPoseIndices, const TArray<bool>& InRequiresHierarchyForSpaceConversion)
{
	LocalPoseIndices.Init(INDEX_NONE, NummBones);
	GlobalPoseIndices.Init(INDEX_NONE, NummBones);
	ParentPoseIndices = InParentPoseIndices;
	RequiresHierarchyForSpaceConversion = InRequiresHierarchyForSpaceConversion;
}
#endif

void FControlRigPoseAdapter::ConvertToLocalPose(URigHierarchy* InHierarchy)
{
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_FUNC()

	check(InHierarchy);
	check(ParentPoseIndices.Num() == GlobalPoseIndices.Num());
	check(LocalPoseIndices.Num() == GlobalPoseIndices.Num());

	// Hoist the hierarchy and storage fetch outside the bone loop.
	FRigHierarchyStorage& HierarchyStorage = InHierarchy->GetRigHierarchyStorage();
	// Compact pose guarantees ParentPoseIndices[i] < i, so iterating 0..N processes
	// parents before children without recursion.
	const int32 NumBones = ParentPoseIndices.Num();
	for (int32 Index = 0; Index < NumBones; Index++)
	{
		GetLocalTransformInternal(Index, InHierarchy, HierarchyStorage);
	}
}

void FControlRigPoseAdapter::ConvertToGlobalPose(URigHierarchy* InHierarchy)
{
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_FUNC()

	check(InHierarchy);
	check(ParentPoseIndices.Num() == LocalPoseIndices.Num());
	check(GlobalPoseIndices.Num() == LocalPoseIndices.Num());

	// Hoist the hierarchy and storage fetch outside the bone loop -- see ConvertToLocalPose.
	FRigHierarchyStorage& HierarchyStorage = InHierarchy->GetRigHierarchyStorage();
	// Same rationale as ConvertToLocalPose -- 0..N guarantees parent-before-child.
	const int32 NumBones = ParentPoseIndices.Num();
	for (int32 Index = 0; Index < NumBones; Index++)
	{
		GetGlobalTransformInternal(Index, InHierarchy, HierarchyStorage);
	}
}

const FTransform& FControlRigPoseAdapter::GetLocalTransform(int32 InIndex)
{
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_FUNC()

	URigHierarchy* Hierarchy = GetHierarchy();
	check(Hierarchy);
	return GetLocalTransformInternal(InIndex, Hierarchy, Hierarchy->GetRigHierarchyStorage());
}

const FTransform& FControlRigPoseAdapter::GetGlobalTransform(int32 InIndex)
{
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_FUNC()

	URigHierarchy* Hierarchy = GetHierarchy();
	check(Hierarchy);
	return GetGlobalTransformInternal(InIndex, Hierarchy, Hierarchy->GetRigHierarchyStorage());
}

const FTransform& FControlRigPoseAdapter::GetLocalTransformInternal(int32 InIndex, URigHierarchy* InHierarchy, FRigHierarchyStorage& InHierarchyStorage)
{
	check(LocalPoseIndices.IsValidIndex(InIndex));
	check(ParentPoseIndices.IsValidIndex(InIndex));
	check(RequiresHierarchyForSpaceConversion.IsValidIndex(InIndex));

	FRigHierarchyStorage::FTransformsStorage& TransformsStorage = InHierarchyStorage.GetTransformsStorage();
	FRigHierarchyStorage::FTransformsDirtyStateStorage& TransformsDirtyStateStorage = InHierarchyStorage.GetTransformsDirtyStateStorage();

	const int32 TransformIndex = LocalPoseIndices[InIndex];
	if (TransformIndex == INDEX_NONE)
	{
		static const FTransform Identity = FTransform::Identity;
		return Identity;
	}

	FTransform& LocalTransform = TransformsStorage[TransformIndex];
	bool& LocalTransformDirtyState = TransformsDirtyStateStorage[TransformIndex];
	const bool& GlobalTransformDirtyState = TransformsDirtyStateStorage[GlobalPoseIndices[InIndex]];

	if (LocalTransformDirtyState)
	{
		check(GlobalTransformDirtyState == false);
		if (RequiresHierarchyForSpaceConversion[InIndex] && PoseIndexToElementIndex.IsValidIndex(InIndex))
		{
			LocalTransform = InHierarchy->GetLocalTransformByIndex(PoseIndexToElementIndex[InIndex]); // force update the transform in the hierarchy
		}
		else
		{
			const FCompactPoseBoneIndex ParentIndex = ParentPoseIndices[InIndex];
			if (!ParentIndex.IsValid())
			{
				LocalTransform = GetGlobalTransformInternal(InIndex, InHierarchy, InHierarchyStorage);
			}
			else
			{
				LocalTransform = GetGlobalTransformInternal(InIndex, InHierarchy, InHierarchyStorage).GetRelativeTransform(GetGlobalTransformInternal(ParentIndex.GetInt(), InHierarchy, InHierarchyStorage));
			}
			LocalTransform.NormalizeRotation();
		}
		LocalTransformDirtyState = false;
	}
	return LocalTransform;
}

const FTransform& FControlRigPoseAdapter::GetGlobalTransformInternal(int32 InIndex, URigHierarchy* InHierarchy, FRigHierarchyStorage& InHierarchyStorage)
{
	check(GlobalPoseIndices.IsValidIndex(InIndex));
	check(ParentPoseIndices.IsValidIndex(InIndex));
	check(RequiresHierarchyForSpaceConversion.IsValidIndex(InIndex));

	const int32 TransformIndex = GlobalPoseIndices[InIndex];
	if (TransformIndex == INDEX_NONE)
	{
		static const FTransform Identity = FTransform::Identity;
		return Identity;
	}

	FRigHierarchyStorage::FTransformsStorage& TransformsStorage = InHierarchyStorage.GetTransformsStorage();
	FRigHierarchyStorage::FTransformsDirtyStateStorage& TransformsDirtyStateStorage = InHierarchyStorage.GetTransformsDirtyStateStorage();

	FTransform& GlobalTransform = TransformsStorage[TransformIndex];
	bool& GlobalTransformDirtyState = TransformsDirtyStateStorage[TransformIndex];
	const bool& LocalTransformDirtyState = TransformsDirtyStateStorage[LocalPoseIndices[InIndex]];

	if (GlobalTransformDirtyState)
	{
		check(LocalTransformDirtyState == false);
		if (RequiresHierarchyForSpaceConversion[InIndex] && PoseIndexToElementIndex.IsValidIndex(InIndex))
		{
			GlobalTransform = InHierarchy->GetGlobalTransformByIndex(PoseIndexToElementIndex[InIndex]);
		}
		else
		{
			const FCompactPoseBoneIndex ParentIndex = ParentPoseIndices[InIndex];
			if (!ParentIndex.IsValid())
			{
				GlobalTransform = GetLocalTransformInternal(InIndex, InHierarchy, InHierarchyStorage);
			}
			else
			{
				GlobalTransform = GetLocalTransformInternal(InIndex, InHierarchy, InHierarchyStorage) * GetGlobalTransformInternal(ParentIndex.GetInt(), InHierarchy, InHierarchyStorage);
			}
			GlobalTransform.NormalizeRotation();
		}
		GlobalTransformDirtyState = false;
	}
	return GlobalTransform;
}

void FControlRigPoseAdapter::UpdateDirtyStates(URigHierarchy* InHierarchy, const TOptional<bool> InLocalIsPrimary)
{
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_FUNC()
	TRACE_CPUPROFILER_EVENT_SCOPE(FControlRigPoseAdapter::UpdateDirtyStates);

	check(InHierarchy);

	FRigHierarchyStorage& HierarchyStorage = InHierarchy->GetRigHierarchyStorage();
	FRigHierarchyStorage::FTransformsDirtyStateStorage& TransformsDirtyStateStorage = HierarchyStorage.GetTransformsDirtyStateStorage();

	bool bLocalIsPrimary = bTransferInLocalSpace;
	if (InLocalIsPrimary.IsSet())
	{
		bLocalIsPrimary = InLocalIsPrimary.GetValue();
	}
	
	check(GlobalPoseIndices.Num() == LocalPoseIndices.Num());

	// Same invariant as CopyLocalBonesTo/From.
	{
		const uint32 CurrentVersion = InHierarchy->GetStorageLayoutVersion();
		if (LastStorageLayoutVersion != CurrentVersion)
		{
			ensureMsgf(false,
				TEXT("FControlRigPoseAdapter::UpdateDirtyStates: topology changed since CommitBoneMappings "
					 "(version cached=%u current=%u). Mapping is stale."),
				LastStorageLayoutVersion, CurrentVersion);
			return;
		}
	}

	// Write dirty flags at the exact storage slot for each mapped bone. A contiguous Memset
	// cannot be used here because unmapped bones may occupy slots within the mapped range,
	// and overwriting their dirty flags would corrupt lazy-evaluation state in the hierarchy.
	const int32 NumMapped = SortedLocalStorageIndices.Num();
	bool* DirtyStateData = TransformsDirtyStateStorage.GetData();
	for (int32 K = 0; K < NumMapped; K++)
	{
		DirtyStateData[SortedLocalStorageIndices[K]]  = !bLocalIsPrimary;
		DirtyStateData[SortedGlobalStorageIndices[K]] = bLocalIsPrimary;
	}
}

void FControlRigPoseAdapter::ComputeDependentTransforms(URigHierarchy* InHierarchy)
{
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_FUNC()
	TRACE_CPUPROFILER_EVENT_SCOPE(FControlRigPoseAdapter::ComputeDependentTransforms);

	check(InHierarchy);

	const FRigHierarchyStorage& HierarchyStorage = InHierarchy->GetRigHierarchyStorage();

	// ensure to compute all local transforms
	for (const FDependentTransform& Dependent : Dependents)
	{
		if (FRigTransformElement* TransformElement = InHierarchy->Get<FRigTransformElement>(Dependent.KeyAndIndex.Index))
		{
			switch(Dependent.StorageType)
			{
				case ERigTransformStorageType::Pose:
				{
					InHierarchy->GetTransform(TransformElement, ERigTransformType::CurrentLocal);
					break;
				}
				case ERigTransformStorageType::Offset:
				{
					FRigControlElement* ControlElement = CastChecked<FRigControlElement>(TransformElement);
					InHierarchy->GetControlOffsetTransform(ControlElement, ERigTransformType::CurrentLocal);
					break;
				}
				case ERigTransformStorageType::Shape:
				{
					FRigControlElement* ControlElement = CastChecked<FRigControlElement>(TransformElement);
					InHierarchy->GetControlShapeTransform(ControlElement, ERigTransformType::CurrentLocal);
					break;
				}
				default:
				{
					break;
				}
			}
			check(HierarchyStorage.GetTransformsDirtyStateStorage()[Dependent.CurrentLocalDirtyIdx] == false);
		}
	}
}

void FControlRigPoseAdapter::MarkDependentsDirty(URigHierarchy* InHierarchy)
{
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_FUNC()

	check(InHierarchy);

	ComputeDependentTransforms(InHierarchy);

	FRigHierarchyStorage& HierarchyStorage = InHierarchy->GetRigHierarchyStorage();
	FRigHierarchyStorage::FTransformsDirtyStateStorage& DirtyStorage = HierarchyStorage.GetTransformsDirtyStateStorage();

	// mark the global dependent as dirty
	for (const FDependentTransform& Dependent : Dependents)
	{
		check(DirtyStorage[Dependent.CurrentLocalDirtyIdx] == false);
		DirtyStorage[Dependent.CurrentGlobalDirtyIdx] = true;
	}
}
