// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Rigs/RigHierarchyPoseAdapter.h"
#include "Rigs/RigHierarchyDefines.h"
#include "BonePose.h"

#define UE_API CONTROLRIG_API

class UControlRig;
class URigHierarchy;
class UNodeMappingContainer;
struct FRigHierarchyStorage;
struct FBoneContainer;
struct FBlendedCurve;
struct FRigElementKeyAndIndex;

class FControlRigPoseAdapter : public FRigHierarchyPoseAdapter
{
public:
	FControlRigPoseAdapter() = default;

	// --- FRigHierarchyPoseAdapter overrides start ---
	UE_API virtual void PostLinked(URigHierarchy* InHierarchy) override;
	UE_API virtual void PreUnlinked(URigHierarchy* InHierarchy) override;
	UE_API virtual bool IsUpdateToDate(const URigHierarchy* InHierarchy) const override;
	// --- FRigHierarchyPoseAdapter overrides end ---

	const TArray<int32>& GetBonesToResetToInitial() const
	{
		return BonesToResetToInitial;
	}

	const int32 GetNumBones() const
	{
		return LocalPoseIndices.Num();
	}

	UE_DEPRECATED(5.9, "This function is no longer supported, use CopyLocalBonesFrom and CopyLocalBonesTo")
	const TArray<FTransform>& GetLocalPose() const
	{
		static const TArray<FTransform> Dummy;
		ensureMsgf(false, TEXT("GetLocalPose is deprecated; migrate to CopyLocalBonesFrom / CopyLocalBonesTo"));
		return Dummy;
	}

	UE_DEPRECATED(5.9, "This function is no longer supported, use CopyLocalBonesFrom and CopyLocalBonesTo")
	const TArray<FTransform>& GetGlobalPose() const
	{
		static const TArray<FTransform> Dummy;
		ensureMsgf(false, TEXT("GetGlobalPose is deprecated; migrate to CopyLocalBonesFrom / CopyLocalBonesTo"));
		return Dummy;
	}

	UE_DEPRECATED(5.9, "This function is no longer supported, use CopyLocalBonesFrom and CopyLocalBonesTo")
	void CopyBonesFrom(const FCompactPose& InPose)
	{ ensureMsgf(false, TEXT("CopyBonesFrom is deprecated; migrate to CopyLocalBonesFrom / CopyLocalBonesTo")); }

	void CopyLocalBonesFrom(const FCompactPose& InPose);
	void CopyLocalBonesTo(FCompactPose& InPose) const;

	const TMap<FName, int32>& GetHierarchyCurveLookup() const
	{
		return HierarchyCurveLookup;
	}

	bool GetTransferInLocalSpace() const
	{
		return bTransferInLocalSpace;
	}

	UE_API void SetHierarchyCurvesLookup(const TArray<FRigCurveElement*>& InHierarchyCurves);

	UE_DEPRECATED(5.9, "Pass TArray<FRigCurveElement*> instead of TArray<FRigBaseElement*>.")
	void SetHierarchyCurvesLookup(const TArray<FRigBaseElement*>& InHierarchyCurves)
	{ ensureMsgf(false, TEXT("SetHierarchyCurvesLookup: update callers to pass TArray<FRigCurveElement*>.")); }

	const TArray<int32>& GetPoseCurveToHierarchyCurve() const
	{
		return PoseCurveToHierarchyCurve;
	}

	UE_API void SetPoseCurveToHierarchyCurve(const TArray<FRigCurveElement*>& InHierarchyCurves, const FBlendedCurve& InCurve);

	UE_DEPRECATED(5.9, "Pass TArray<FRigCurveElement*> instead of TArray<FRigBaseElement*>.")
	void SetPoseCurveToHierarchyCurve(const TArray<FRigBaseElement*>& InHierarchyCurves, const FBlendedCurve& InCurve)
	{ ensureMsgf(false, TEXT("SetPoseCurveToHierarchyCurve: update callers to pass TArray<FRigCurveElement*>.")); }

	UE_API void UpdateInputOutputMappingIfRequired(const TArray<FName>& NodeNames
		, URigHierarchy* InHierarchy
		, const FBoneContainer& InRequiredBones
		, const TWeakObjectPtr<UNodeMappingContainer>& InNodeMappingContainer
		, bool bInTransferPoseInGlobalSpace
		, bool bInResetInputPoseToInitial);

	UE_DEPRECATED(5.9, "Pass NodeNames directly; extract via InControlRig->GetMappableNodeData(NodeNames, NodeItems).")
	UE_API void UpdateInputOutputMappingIfRequired(UControlRig* InControlRig
		, URigHierarchy* InHierarchy
		, const FBoneContainer& InRequiredBones
		, const TWeakObjectPtr<UNodeMappingContainer>& InNodeMappingContainer
		, bool bInTransferPoseInGlobalSpace
		, bool bInResetInputPoseToInitial);

	UE_API void ConvertToLocalPose(URigHierarchy* InHierarchy);
	UE_API void ConvertToGlobalPose(URigHierarchy* InHierarchy);

	UE_DEPRECATED(5.9, "Pass the hierarchy explicitly; use ConvertToLocalPose(URigHierarchy*)")
	void ConvertToLocalPose()
	{
		if (URigHierarchy* Hierarchy = GetHierarchy())
		{
			ConvertToLocalPose(Hierarchy);
		}
	}
	UE_DEPRECATED(5.9, "Pass the hierarchy explicitly; use ConvertToGlobalPose(URigHierarchy*)")
	void ConvertToGlobalPose()
	{
		if (URigHierarchy* Hierarchy = GetHierarchy())
		{
			ConvertToGlobalPose(Hierarchy);
		}
	}

	UE_API const FTransform& GetLocalTransform(int32 InIndex);
	UE_API const FTransform& GetGlobalTransform(int32 InIndex);

	UE_API void UpdateDirtyStates(URigHierarchy* InHierarchy, const TOptional<bool> InLocalIsPrimary = TOptional<bool>());

	UE_DEPRECATED(5.9, "Pass the hierarchy explicitly; use UpdateDirtyStates(URigHierarchy*, TOptional<bool>)")
	void UpdateDirtyStates(const TOptional<bool> InLocalIsPrimary = TOptional<bool>())
	{
		UpdateDirtyStates(GetHierarchy(), InLocalIsPrimary);
	}

	UE_API void ComputeDependentTransforms(URigHierarchy* InHierarchy);
	UE_API void MarkDependentsDirty(URigHierarchy* InHierarchy);

	UE_DEPRECATED(5.9, "Pass the hierarchy explicitly; use ComputeDependentTransforms(URigHierarchy*)")
	void ComputeDependentTransforms()
	{
		if (URigHierarchy* Hierarchy = GetHierarchy())
		{
			ComputeDependentTransforms(Hierarchy);
		}
	}
	UE_DEPRECATED(5.9, "Pass the hierarchy explicitly; use MarkDependentsDirty(URigHierarchy*)")
	void MarkDependentsDirty()
	{
		if (URigHierarchy* Hierarchy = GetHierarchy())
		{
			MarkDependentsDirty(Hierarchy);
		}
	}

	UE_DEPRECATED(5.9, "This function is no longer supported")
	void UnlinkTransformStorage() {}

	UE_API bool AddBoneMapping(URigHierarchy* InHierarchy, const TArray<FName>& NodeNames, TArray<int32>& MappedBoneElementIndices, const FName& BoneName, uint16 Index);

	// Commits registered bone mappings: reorders bone storage and caches per-bone storage indices.
	// Called automatically at the end of UpdateInputOutputMappingIfRequired; also exposed for test
	// paths that bypass the full update (SetTestData + AddBoneMapping).
	UE_API void CommitBoneMappings(URigHierarchy* InHierarchy);

#if WITH_DEV_AUTOMATION_TESTS
	UE_API void SetTestData(int32 NummBones, const TArray<FCompactPoseBoneIndex>& InParentPoseIndices, const TArray<bool>& InRequiresHierarchyForSpaceConversion);
#endif

protected:

	struct FDependentTransform
	{
		FDependentTransform()
			: KeyAndIndex()
			, StorageType(ERigTransformStorageType::Pose)
			, CurrentLocalDirtyIdx(INDEX_NONE)
			, CurrentGlobalDirtyIdx(INDEX_NONE)
		{}

		FDependentTransform(const FRigElementKeyAndIndex& InKeyAndIndex, ERigTransformStorageType::Type InStorageType, int32 InCurrentLocalDirtyIdx, int32 InCurrentGlobalDirtyIdx)
			: KeyAndIndex(InKeyAndIndex)
			, StorageType(InStorageType)
			, CurrentLocalDirtyIdx(InCurrentLocalDirtyIdx)
			, CurrentGlobalDirtyIdx(InCurrentGlobalDirtyIdx)
		{}

		FRigElementKeyAndIndex KeyAndIndex;
		ERigTransformStorageType::Type StorageType;
		// Storage indices for this dependent's dirty flags on the CURRENT side only
		// (CurrentLocal, CurrentGlobal). Initial-side indices are not tracked -- dependents
		// are only ever marked dirty on the current side. Captured at link time and stable
		// across pure-topology mutations.
		int32 CurrentLocalDirtyIdx;
		int32 CurrentGlobalDirtyIdx;
	};

	TArray<FCompactPoseBoneIndex> ParentPoseIndices;
	TArray<bool> RequiresHierarchyForSpaceConversion;

	TArray<int32> LocalPoseIndices;
	TArray<int32> GlobalPoseIndices;

	// LocalIdx-sorted: input paths (CopyLocalBonesFrom, UpdateDirtyStates,
	// ComputeDependentTransforms) hit TransformsStorage sequentially.
	// CopyLocalBonesTo iterates LocalPoseIndices directly to keep Bones[] writes
	// pose-monotonic (no RFO) while scattering the cheap TransformsStorage reads.
	TArray<uint16> MappedPoseBoneIndices;
	TArray<int32>  SortedLocalStorageIndices;
	TArray<int32>  SortedGlobalStorageIndices;

	TArray<int32> PoseCurveToHierarchyCurve;
	
	TMap<FName, int32> HierarchyCurveLookup;
	TArray<int32> BonesToResetToInitial;

	TMap<uint16, uint16> ElementIndexToPoseIndex;
	TArray<int32> PoseIndexToElementIndex;

	TArray<FDependentTransform> Dependents;

	bool bTransferInLocalSpace = true;
	bool bRequiresResetPoseToInitial = true;
	bool bEnabled = true;

	friend struct FAnimNode_ControlRigBase;

private:
	// Storage-hoisted internal variants -- callers must guarantee InHierarchy != nullptr.
	// Used by ConvertToLocalPose / ConvertToGlobalPose to avoid re-fetching the hierarchy
	// and storage pointers on every bone iteration. The public API wrappers perform the
	// single up-front fetch and delegate here; recursion between local and global also
	// reuses the same pre-fetched storage rather than re-resolving the TWeakObjectPtr.
	const FTransform& GetLocalTransformInternal(int32 InIndex, URigHierarchy* InHierarchy, FRigHierarchyStorage& InHierarchyStorage);
	const FTransform& GetGlobalTransformInternal(int32 InIndex, URigHierarchy* InHierarchy, FRigHierarchyStorage& InHierarchyStorage);
};

#undef UE_API
