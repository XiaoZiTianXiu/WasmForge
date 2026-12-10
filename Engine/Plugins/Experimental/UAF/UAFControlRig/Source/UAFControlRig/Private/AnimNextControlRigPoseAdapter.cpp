// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNextControlRigPoseAdapter.h"
#include "Rigs/RigHierarchy.h"
#include "ControlRig.h"
#include "Animation/NodeMappingContainer.h"
#include "Engine/SkeletalMesh.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "UAF/Attributes/NamedSetSchema.h"
#include "UAF/Attributes/TypedSetSchema.h"

namespace UE::UAF::ControlRig
{

void FAnimNextControlRigPoseAdapter::CopyLocalBonesFrom(const FLODPoseStack& InPose)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FAnimNextControlRigPoseAdapter::CopyLocalBonesFrom);
	URigHierarchy* Hierarchy = GetHierarchy();
	if (!Hierarchy)
	{
		return;
	}

	FRigHierarchyStorage& HierarchyStorage = Hierarchy->GetRigHierarchyStorage();
	FRigHierarchyStorage::FTransformsStorage& TransformsStorage = HierarchyStorage.GetTransformsStorage();

	const FTransformArrayView& Bones = InPose.LocalTransformsView;
	check(Bones.Num() == LocalPoseIndices.Num());

	// Same version invariant as FControlRigPoseAdapter::CopyLocalBonesFrom.
	// The if is the security guard; the ensure inside is diagnostic for the failure case only.
	{
		const uint32 CurrentVersion = Hierarchy->GetStorageLayoutVersion();
		if (LastStorageLayoutVersion != CurrentVersion)
		{
			ensureMsgf(false,
				TEXT("FAnimNextControlRigPoseAdapter::CopyLocalBonesFrom: topology changed since mapping "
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

void FAnimNextControlRigPoseAdapter::CopyLocalBonesFrom(const TBoundValueMap<FBoneTransformAnimationAttribute>& BoneTransforms)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FAnimNextControlRigPoseAdapter::CopyLocalBonesFrom);
	URigHierarchy* Hierarchy = GetHierarchy();
	if (!Hierarchy)
	{
		return;
	}

	FRigHierarchyStorage& HierarchyStorage = Hierarchy->GetRigHierarchyStorage();
	FRigHierarchyStorage::FTransformsStorage& TransformsStorage = HierarchyStorage.GetTransformsStorage();

	const int32 NumBones = BoneTransforms.Num();
	check(NumBones == LocalPoseIndices.Num());

	// Same version invariant as FControlRigPoseAdapter::CopyLocalBonesFrom.
	// The if is the security guard; the ensure inside is diagnostic for the failure case only.
	{
		const uint32 CurrentVersion = Hierarchy->GetStorageLayoutVersion();
		if (LastStorageLayoutVersion != CurrentVersion)
		{
			ensureMsgf(false,
				TEXT("FAnimNextControlRigPoseAdapter::CopyLocalBonesFrom: topology changed since mapping "
					"(version cached=%u current=%u). Mapping is stale."),
				LastStorageLayoutVersion, CurrentVersion);
			return;
		}
	}

	const int32 NumMapped = MappedPoseBoneIndices.Num();
	for (int32 MappedBoneIndex = 0; MappedBoneIndex < NumMapped; ++MappedBoneIndex)
	{
		const FAttributeSetIndex BoneSetIndex(MappedPoseBoneIndices[MappedBoneIndex]);
		TransformsStorage[SortedLocalStorageIndices[MappedBoneIndex]] = BoneTransforms.GetValue(BoneSetIndex).Value;
	}
}

void FAnimNextControlRigPoseAdapter::CopyLocalBonesTo(FLODPoseStack& OutPose) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FAnimNextControlRigPoseAdapter::CopyLocalBonesTo);
	URigHierarchy* Hierarchy = GetHierarchy();
	if (!Hierarchy)
	{
		return;
	}

	FRigHierarchyStorage& HierarchyStorage = Hierarchy->GetRigHierarchyStorage();
	FRigHierarchyStorage::FTransformsStorage& TransformsStorage = HierarchyStorage.GetTransformsStorage();

	FTransformArrayView& LocalTransformsView = OutPose.LocalTransformsView;
	check(LocalPoseIndices.Num() == LocalTransformsView.Num());

	// Same version invariant as FControlRigPoseAdapter::CopyLocalBonesTo.
	{
		const uint32 CurrentVersion = Hierarchy->GetStorageLayoutVersion();
		if (LastStorageLayoutVersion != CurrentVersion)
		{
			ensureMsgf(false,
				TEXT("FAnimNextControlRigPoseAdapter::CopyLocalBonesTo: topology changed since mapping "
					 "(version cached=%u current=%u). Mapping is stale."),
				LastStorageLayoutVersion, CurrentVersion);
			return;
		}
	}

	// Iterate pose-monotonic to keep LocalTransformsView[] writes sequential (no RFO penalty).
	// LocalPoseIndices is indexed by pose index; INDEX_NONE marks unmapped slots.
	// TransformsStorage reads scatter, which is the cheap direction.
	const int32 NumBones = LocalPoseIndices.Num();
	for (int32 I = 0; I < NumBones; I++)
	{
		const int32 StorageIdx = LocalPoseIndices[I];
		if (StorageIdx != INDEX_NONE)
		{
			LocalTransformsView[I] = TransformsStorage[StorageIdx];
		}
	}
}

void FAnimNextControlRigPoseAdapter::CopyLocalBonesTo(TBoundValueMap<FBoneTransformAnimationAttribute>& BoneTransforms) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FAnimNextControlRigPoseAdapter::CopyLocalBonesTo);
	URigHierarchy* Hierarchy = GetHierarchy();
	if (!Hierarchy)
	{
		return;
	}

	FRigHierarchyStorage& HierarchyStorage = Hierarchy->GetRigHierarchyStorage();
	FRigHierarchyStorage::FTransformsStorage& TransformsStorage = HierarchyStorage.GetTransformsStorage();

	const int32 NumBones = BoneTransforms.Num();
	check(NumBones == LocalPoseIndices.Num());

	// Same version invariant as FControlRigPoseAdapter::CopyLocalBonesTo.
	{
		const uint32 CurrentVersion = Hierarchy->GetStorageLayoutVersion();
		if (LastStorageLayoutVersion != CurrentVersion)
		{
			ensureMsgf(false,
				TEXT("FAnimNextControlRigPoseAdapter::CopyLocalBonesTo: topology changed since mapping "
					"(version cached=%u current=%u). Mapping is stale."),
				LastStorageLayoutVersion, CurrentVersion);
			return;
		}
	}

	// Iterate pose-monotonic to keep LocalTransformsView[] writes sequential (no RFO penalty).
	// LocalPoseIndices is indexed by pose index; INDEX_NONE marks unmapped slots.
	// TransformsStorage reads scatter, which is the cheap direction.
	for (FAttributeSetIndex BoneSetIndex(0); BoneSetIndex < NumBones; ++BoneSetIndex)
	{
		const int32 StorageIdx = LocalPoseIndices[BoneSetIndex.GetInt()];
		if (StorageIdx != INDEX_NONE)
		{
			BoneTransforms.SetValue(BoneSetIndex, FBoneTransformAnimationAttribute{ TransformsStorage[StorageIdx] });
		}
	}
}

void FAnimNextControlRigPoseAdapter::CopyCurvesFrom(const TArray<FRigCurveElement*>& HierarchyCurves, const FPoseValueBundle& Pose)
{
	LLM_SCOPE_BYTAG(ControlRig_PoseAdapter);
	PoseCurveToHierarchyCurve.Reset();

	FRigHierarchyStorage& HierarchyStorage = GetHierarchy()->GetRigHierarchyStorage();

	int32 CurveIndex = 0;

	// Bound curves come first
	if (const TBoundValueMap<FFloatAnimationAttribute>* Curves = Pose.FindFloatCurves())
	{
		const FTypedSetSchema& TypedSet = Curves->GetTypedSet();

		const int32 NumBoundCurves = Curves->Num();
		PoseCurveToHierarchyCurve.AddUninitialized(NumBoundCurves);

		for (FAttributeSetIndex CurveSetIndex(0); CurveSetIndex < NumBoundCurves; ++CurveSetIndex, ++CurveIndex)
		{
			PoseCurveToHierarchyCurve[CurveIndex] = INDEX_NONE;

			const FName CurveName = TypedSet.GetName(CurveSetIndex);

			// the index stored here is the sub index of the curve (the index of the curve within the list of curves)
			if (const int32* IndexPtr = HierarchyCurveLookup.Find(CurveName))
			{
				const int32 Index = *IndexPtr;
				FRigCurveElement* HierarchyCurve = HierarchyCurves[Index];

				// when setting the curve we need to mark it as "value set", otherwise the copy
				// pose may reset it to unset - thus we'll loose the value that was just copied in.
				HierarchyCurve->Set(HierarchyStorage, Curves->GetValue(CurveSetIndex).Value, true);
				PoseCurveToHierarchyCurve[CurveIndex] = Index;
			}
		}
	}

	// Followed by unbound curves
	if (const TUnboundValueMap<FFloatAnimationAttribute>* Curves = Pose.GetUnboundValueMaps().Find<FFloatAnimationAttribute>())
	{
		const int32 NumUnboundCurves = Curves->Num();
		PoseCurveToHierarchyCurve.AddUninitialized(NumUnboundCurves);

		for (auto It = Curves->CreateConstIterator(); It; ++It, ++CurveIndex)
		{
			PoseCurveToHierarchyCurve[CurveIndex] = INDEX_NONE;

			const FName CurveName = It.GetName();

			// the index stored here is the sub index of the curve (the index of the curve within the list of curves)
			if (const int32* IndexPtr = HierarchyCurveLookup.Find(CurveName))
			{
				const int32 Index = *IndexPtr;
				FRigCurveElement* HierarchyCurve = HierarchyCurves[Index];

				// when setting the curve we need to mark it as "value set", otherwise the copy
				// pose may reset it to unset - thus we'll loose the value that was just copied in.
				HierarchyCurve->Set(HierarchyStorage, It.GetValue()->Value, true);
				PoseCurveToHierarchyCurve[CurveIndex] = Index;
			}
		}
	}
}

void FAnimNextControlRigPoseAdapter::CopyCurvesTo(const URigHierarchy* Hierarchy, const TArray<FRigCurveElement*>& HierarchyCurves, const FRigHierarchyStorage& HierarchyStorage, const TConstArrayView<int32>& ChangedCurveIndices, FPoseValueBundle& Pose) const
{
	int32 CurveIndex = 0;
	int32 CurvesCopied = 0;

	// First, we copy bound curves
	if (TBoundValueMap<FFloatAnimationAttribute>* Curves = Pose.FindFloatCurves())
	{
		const int32 NumBoundCurves = Curves->Num();
		for (FAttributeSetIndex CurveSetIndex(0); CurveSetIndex < NumBoundCurves; ++CurveSetIndex, ++CurveIndex)
		{
			const int32 HierarchyCurveIndex = PoseCurveToHierarchyCurve[CurveIndex];
			if (HierarchyCurveIndex == INDEX_NONE)
			{
				// Curve isn't mapped
				continue;
			}

			const FRigCurveElement* HierarchyCurve = HierarchyCurves[HierarchyCurveIndex];
			if (HierarchyCurve->IsValueSet(HierarchyStorage))
			{
				Curves->SetValue(CurveSetIndex, FFloatAnimationAttribute{ HierarchyCurve->Get(HierarchyStorage) });
				CurvesCopied++;
			}
		}
	}

	// Second, we copy unbound curves
	TUnboundValueMap<FFloatAnimationAttribute>* Curves = Pose.GetUnboundValueMaps().Find<FFloatAnimationAttribute>();
	if (Curves != nullptr)
	{
		for (auto It = Curves->CreateIterator(); It; ++It, ++CurveIndex)
		{
			const int32 HierarchyCurveIndex = PoseCurveToHierarchyCurve[CurveIndex];
			if (HierarchyCurveIndex == INDEX_NONE)
			{
				// Curve isn't mapped
				continue;
			}

			const FRigCurveElement* HierarchyCurve = HierarchyCurves[HierarchyCurveIndex];
			if (HierarchyCurve->IsValueSet(HierarchyStorage))
			{
				It.GetValue()->Value = HierarchyCurve->Get(HierarchyStorage);
				CurvesCopied++;
			}
		}
	}

	// Third, any new curves ControlRig modifies are new unbound curves
	if (CurvesCopied < HierarchyCurves.Num())
	{
		if (Curves == nullptr)
		{
			Curves = Pose.GetUnboundValueMaps().Add<FFloatAnimationAttribute>();
		}

		for (const int32 ChangedCurveIndex : ChangedCurveIndices)
		{
			if (const FRigCurveElement* HierarchyCurve = Hierarchy->Get<FRigCurveElement>(ChangedCurveIndex))
			{
				if (HierarchyCurve->IsValueSet(HierarchyStorage))
				{
					Curves->Add(HierarchyCurve->GetFName(), FFloatAnimationAttribute{ HierarchyCurve->Get(HierarchyStorage) });
				}
			}
		}
	}
}

void FAnimNextControlRigPoseAdapter::UpdateInputOutputMappingIfRequired(const TArray<FName>& NodeNames
	, URigHierarchy* InHierarchy
	, const UE::UAF::FReferencePose& InRefPose
	, const int32 InCurentLOD
	, const TWeakObjectPtr<UNodeMappingContainer>& InNodeMappingContainer
	, bool bInTransferPoseInGlobalSpace
	, bool bInResetInputPoseToInitial)
{
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_FUNC()
	TRACE_CPUPROFILER_EVENT_SCOPE(FAnimNextControlRigPoseAdapter::UpdateInputOutputMappingIfRequired);

	if (InHierarchy == nullptr)
	{
		return;
	}

	ParentPoseIndices.Reset();
	RequiresHierarchyForSpaceConversion.Reset();
	ElementIndexToPoseIndex.Reset();
	PoseIndexToElementIndex.Reset();

	const int32 NumBonesInPose = InRefPose.GetNumBonesForLOD(InCurentLOD);

	LocalPoseIndices.Reset(NumBonesInPose);
	GlobalPoseIndices.Reset(NumBonesInPose);
	MappedPoseBoneIndices.Reset(NumBonesInPose);
	SortedLocalStorageIndices.Reset(NumBonesInPose);
	SortedGlobalStorageIndices.Reset(NumBonesInPose);
	HierarchyCurveLookup.Reset();

	ParentPoseIndices.Reserve(NumBonesInPose);
	RequiresHierarchyForSpaceConversion.Reserve(NumBonesInPose);

	LocalPoseIndices.Init(INDEX_NONE, NumBonesInPose);
	GlobalPoseIndices.Init(INDEX_NONE, NumBonesInPose);

	bTransferInLocalSpace = !(bInTransferPoseInGlobalSpace || InNodeMappingContainer.IsValid());

	ParentPoseIndices.SetNumUninitialized(NumBonesInPose);
	for (int32 Index = 0; Index < NumBonesInPose; Index++)
	{
		ParentPoseIndices[Index] = FCompactPoseBoneIndex(InRefPose.GetLODParentBoneIndex(InCurentLOD, Index));
	}
	RequiresHierarchyForSpaceConversion.AddDefaulted(NumBonesInPose);

	TArray<int32> MappedBoneElementIndices;
	if (NumBonesInPose > 0)
	{
		ElementIndexToPoseIndex.Reserve(NumBonesInPose);
		PoseIndexToElementIndex.Reserve(NumBonesInPose);

		// Use the mesh's reference skeleton to resolve bone names, not the skeleton asset —
		// they can differ for retargeted/custom-skeleton characters and would zero the mapping.
		const FReferenceSkeleton* RefSkeleton = GetReferenceSkeleton(InRefPose);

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
				const int32 MeshBoneIndex = InRefPose.GetMeshBoneIndexFromLODBoneIndex((FBoneIndexType)Index);
				const FName TargetNodeName = RefSkeleton->GetBoneName(MeshBoneIndex);
				const FName* BoneName = TargetToSourceMappingTable.Find(TargetNodeName);
				if (BoneName)
				{
					const int32 ElementIndex = InHierarchy->GetIndex({ *BoneName, ERigElementType::Bone });
					if (ElementIndex != INDEX_NONE)
					{
						if (AddBoneMapping(InHierarchy, NodeNames, MappedBoneElementIndices, *BoneName, Index))
						{
							continue;
						}
					}
				}
				PoseIndexToElementIndex.Add(INDEX_NONE);
			}
		}
		else
		{
			// even if not mapped, we map only node that exists in the control rig
			TSet<FName, DefaultKeyFuncs<FName>, TInlineSetAllocator<256>> NodeNamesSet(NodeNames);
			for (uint16 Index = 0; Index < NumBonesInPose; ++Index)
			{
				const int32 MeshBoneIndex = InRefPose.GetMeshBoneIndexFromLODBoneIndex((FBoneIndexType)Index);
				const FName BoneName = RefSkeleton->GetBoneName(MeshBoneIndex);
				if (NodeNamesSet.Contains(BoneName))
				{
					const int32 ElementIndex = InHierarchy->GetIndex({ BoneName, ERigElementType::Bone });
					if (ElementIndex != INDEX_NONE)
					{
						if (AddBoneMapping(InHierarchy, NodeNames, MappedBoneElementIndices, BoneName, Index))
						{
							continue;
						}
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
				const FBoneIndexType ParentIndex = ParentPoseIndices[PoseIndex].GetBoneIndex();

				FName HierarchyParentName(NAME_None);
				FName PoseParentName(NAME_None);

				if (HierarchyParentIndex != INDEX_NONE)
				{
					HierarchyParentName = InHierarchy->Get(HierarchyParentIndex)->GetFName();
				}
				if (ParentIndex != INVALID_BONE_INDEX)
				{
					const int32 ParentMeshBoneIndex = InRefPose.GetMeshBoneIndexFromLODBoneIndex(ParentIndex);
					if (RefSkeleton->IsValidIndex(ParentMeshBoneIndex))
					{
						PoseParentName = RefSkeleton->GetBoneName(ParentMeshBoneIndex);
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

		// Cache storage indices and sort by local storage index for sequential hot-path access.
		struct FBoneCopyEntry { int32 LocalIdx; int32 GlobalIdx; uint16 PoseIdx; };
		TArray<FBoneCopyEntry> Entries;
		Entries.Reserve(PoseIndexToElementIndex.Num());

		for (int32 I = 0; I < NumBonesInPose; I++)
		{
			const int32 ElementIndex = PoseIndexToElementIndex[I];
			if (ElementIndex == INDEX_NONE)
			{
				continue;
			}
			const FRigTransformElement* Element = CastChecked<FRigTransformElement>(InHierarchy->Get(ElementIndex));
			const int32 LocalIdx  = Element->GetTransform().Current.Local.GetStorageIndex();
			const int32 GlobalIdx = Element->GetTransform().Current.Global.GetStorageIndex();
			LocalPoseIndices[I]  = LocalIdx;
			GlobalPoseIndices[I] = GlobalIdx;
			Entries.Add({ LocalIdx, GlobalIdx, (uint16)I });
		}

		Entries.Sort([](const FBoneCopyEntry& A, const FBoneCopyEntry& B)
		{
			return A.LocalIdx < B.LocalIdx;
		});

		const int32 NumMapped = Entries.Num();
		SortedLocalStorageIndices.Reset(NumMapped);
		SortedGlobalStorageIndices.Reset(NumMapped);
		MappedPoseBoneIndices.Reset(NumMapped);
		for (const FBoneCopyEntry& E : Entries)
		{
			SortedLocalStorageIndices.Add(E.LocalIdx);
			SortedGlobalStorageIndices.Add(E.GlobalIdx);
			MappedPoseBoneIndices.Add(E.PoseIdx);
		}

		LastStorageLayoutVersion = InHierarchy->GetStorageLayoutVersion();
		UpdateDirtyStates(InHierarchy);
	}
}

void FAnimNextControlRigPoseAdapter::UpdateInputOutputMappingIfRequired(const TArray<FName>& NodeNames
	, URigHierarchy* InHierarchy
	, const FPoseValueBundle& InPose
	, const int32 InCurentLOD
	, const TWeakObjectPtr<UNodeMappingContainer>& InNodeMappingContainer
	, bool bInTransferPoseInGlobalSpace
	, bool bInResetInputPoseToInitial)
{
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_FUNC()
	TRACE_CPUPROFILER_EVENT_SCOPE(FAnimNextControlRigPoseAdapter::UpdateInputOutputMappingIfRequired);

	if (InHierarchy == nullptr)
	{
		return;
	}

	ParentPoseIndices.Reset();
	RequiresHierarchyForSpaceConversion.Reset();
	ElementIndexToPoseIndex.Reset();
	PoseIndexToElementIndex.Reset();

	const FTypedSetSchema* BonesTypedSet = nullptr;

	int32 NumBonesInPose = 0;
	if (const TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = InPose.FindBoneTransforms())
	{
		BonesTypedSet = &BoneTransforms->GetTypedSet();
		NumBonesInPose = BoneTransforms->Num();
	}

	LocalPoseIndices.Reset(NumBonesInPose);
	GlobalPoseIndices.Reset(NumBonesInPose);
	MappedPoseBoneIndices.Reset(NumBonesInPose);
	SortedLocalStorageIndices.Reset(NumBonesInPose);
	SortedGlobalStorageIndices.Reset(NumBonesInPose);
	HierarchyCurveLookup.Reset();

	ParentPoseIndices.Reserve(NumBonesInPose);
	RequiresHierarchyForSpaceConversion.Reserve(NumBonesInPose);

	LocalPoseIndices.Init(INDEX_NONE, NumBonesInPose);
	GlobalPoseIndices.Init(INDEX_NONE, NumBonesInPose);

	bTransferInLocalSpace = !(bInTransferPoseInGlobalSpace || InNodeMappingContainer.IsValid());

	ParentPoseIndices.SetNumUninitialized(NumBonesInPose);
	for (FAttributeSetIndex BoneSetIndex(0); BoneSetIndex < NumBonesInPose; ++BoneSetIndex)
	{
		ParentPoseIndices[BoneSetIndex.GetInt()] = FCompactPoseBoneIndex(BonesTypedSet->GetParentIndex(BoneSetIndex).GetInt());
	}
	RequiresHierarchyForSpaceConversion.AddDefaulted(NumBonesInPose);

	TArray<int32> MappedBoneElementIndices;
	if (NumBonesInPose > 0)
	{
		ElementIndexToPoseIndex.Reserve(NumBonesInPose);
		PoseIndexToElementIndex.Reserve(NumBonesInPose);

		// @todo: thread-safe? probably not in editor, but it may not be a big issue in editor
		if (InNodeMappingContainer.IsValid())
		{
			// get target to source mapping table - this is reversed mapping table
			TMap<FName, FName> TargetToSourceMappingTable;
			InNodeMappingContainer->GetTargetToSourceMappingTable(TargetToSourceMappingTable);

			// now fill up node name
			for (FAttributeSetIndex BoneSetIndex(0); BoneSetIndex < NumBonesInPose; ++BoneSetIndex)
			{
				// get bone name, and find reverse mapping
				const FName TargetBoneName = BonesTypedSet->GetName(BoneSetIndex);

				if (const FName* SourceBoneName = TargetToSourceMappingTable.Find(TargetBoneName))
				{
					const int32 ElementIndex = InHierarchy->GetIndex({ *SourceBoneName, ERigElementType::Bone });
					if (ElementIndex != INDEX_NONE)
					{
						if (AddBoneMapping(InHierarchy, NodeNames, MappedBoneElementIndices, *SourceBoneName, BoneSetIndex.GetInt()))
						{
							continue;
						}
					}
				}

				PoseIndexToElementIndex.Add(INDEX_NONE);
			}
		}
		else
		{
			// even if not mapped, we map only node that exists in the control rig
			TSet<FName, DefaultKeyFuncs<FName>, TInlineSetAllocator<256>> NodeNamesSet(NodeNames);
			for (FAttributeSetIndex BoneSetIndex(0); BoneSetIndex < NumBonesInPose; ++BoneSetIndex)
			{
				// get bone name, and find reverse mapping
				const FName BoneName = BonesTypedSet->GetName(BoneSetIndex);

				if (NodeNamesSet.Contains(BoneName))
				{
					const int32 ElementIndex = InHierarchy->GetIndex({ BoneName, ERigElementType::Bone });
					if (ElementIndex != INDEX_NONE)
					{
						if (AddBoneMapping(InHierarchy, NodeNames, MappedBoneElementIndices, BoneName, BoneSetIndex.GetInt()))
						{
							continue;
						}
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
				const FBoneIndexType ParentIndex = ParentPoseIndices[PoseIndex].GetBoneIndex();

				FName HierarchyParentName(NAME_None);
				FName PoseParentName(NAME_None);

				if (HierarchyParentIndex != INDEX_NONE)
				{
					HierarchyParentName = InHierarchy->Get(HierarchyParentIndex)->GetFName();
				}
				if (ParentIndex != INVALID_BONE_INDEX)
				{
					PoseParentName = BonesTypedSet->GetName(FAttributeSetIndex(ParentIndex));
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

		// Cache storage indices and sort by local storage index for sequential hot-path access.
		struct FBoneCopyEntry { int32 LocalIdx; int32 GlobalIdx; uint16 PoseIdx; };
		TArray<FBoneCopyEntry> Entries;
		Entries.Reserve(PoseIndexToElementIndex.Num());

		for (int32 I = 0; I < NumBonesInPose; I++)
		{
			const int32 ElementIndex = PoseIndexToElementIndex[I];
			if (ElementIndex == INDEX_NONE)
			{
				continue;
			}
			const FRigTransformElement* Element = CastChecked<FRigTransformElement>(InHierarchy->Get(ElementIndex));
			const int32 LocalIdx = Element->GetTransform().Current.Local.GetStorageIndex();
			const int32 GlobalIdx = Element->GetTransform().Current.Global.GetStorageIndex();
			LocalPoseIndices[I] = LocalIdx;
			GlobalPoseIndices[I] = GlobalIdx;
			Entries.Add({ LocalIdx, GlobalIdx, (uint16)I });
		}

		Entries.Sort([](const FBoneCopyEntry& A, const FBoneCopyEntry& B)
		{
			return A.LocalIdx < B.LocalIdx;
		});

		const int32 NumMapped = Entries.Num();
		SortedLocalStorageIndices.Reset(NumMapped);
		SortedGlobalStorageIndices.Reset(NumMapped);
		MappedPoseBoneIndices.Reset(NumMapped);
		for (const FBoneCopyEntry& E : Entries)
		{
			SortedLocalStorageIndices.Add(E.LocalIdx);
			SortedGlobalStorageIndices.Add(E.GlobalIdx);
			MappedPoseBoneIndices.Add(E.PoseIdx);
		}

		LastStorageLayoutVersion = InHierarchy->GetStorageLayoutVersion();
		UpdateDirtyStates(InHierarchy);
	}
}

bool FAnimNextControlRigPoseAdapter::AddBoneMapping(URigHierarchy* InHierarchy, const TArray<FName>& NodeNames, TArray<int32>& MappedBoneElementIndices, const FName& BoneName, uint16 Index)
{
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

const FReferenceSkeleton* FAnimNextControlRigPoseAdapter::GetReferenceSkeleton(const UE::UAF::FReferencePose& InRefPose)
{
	const FReferenceSkeleton* ReferenceSkeleton = nullptr;

	if (const USkeletalMesh* SkeletalMesh = InRefPose.GetSkeletalMeshAsset())
	{
		ReferenceSkeleton = &SkeletalMesh->GetRefSkeleton();
	}
	else if (const USkeleton* Skeleton = InRefPose.GetSkeletonAsset())
	{
		ReferenceSkeleton = &Skeleton->GetReferenceSkeleton();
	}

	return ReferenceSkeleton;
}

} // namespace UE::UAF::ControlRig
