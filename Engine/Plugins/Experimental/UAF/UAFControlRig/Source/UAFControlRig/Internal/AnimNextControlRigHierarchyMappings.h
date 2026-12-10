// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ReferencePose.h"

#define UE_API UAFCONTROLRIG_API

class UControlRig;
class URigHierarchy;
class UNodeMappingContainer;
class USkeletalMeshComponent;
struct FBoneContainer;
struct FBoneReference;
struct FPoseContext;
struct FControlRigIOSettings;
struct FCompactPose;

namespace UE::UAF
{
struct FKeyframeState;
class FPoseValueBundle;
}

namespace UE::UAF::ControlRig
{

class FAnimNextControlRigPoseAdapter;

struct FAnimNextControlRigHierarchyMappings
{
	FAnimNextControlRigHierarchyMappings() = default;

	UE_API void InitializeInstance();

	UE_API void LinkToHierarchy(URigHierarchy* InHierarchy);

	bool CanExecute() const
	{
		return PoseAdapter.IsValid();
	}

	void ResetRefPoseSetterHash()
	{
		RefPoseSetterHash.Reset();
	}

	UE_API void UpdateControlRigRefPoseIfNeeded(UControlRig* ControlRig
		, const UObject* InstanceObject
		, const USkeletalMeshComponent* SkeletalMeshComponent
		, const UE::UAF::FReferencePose& InRefPose
		, bool bInSetRefPoseFromSkeleton
		, bool bIncludePoseInHash);

	UE_API void UpdateInputOutputMappingIfRequired(UControlRig* InControlRig
		, URigHierarchy* InHierarchy
		, const UE::UAF::FReferencePose& InRefPose
		, int32 InCurrentLOD
		, const TArray<FBoneReference>& InInputBonesToTransfer
		, const TArray<FBoneReference>& InOutputBonesToTransfer
		, const TWeakObjectPtr<UNodeMappingContainer>& InNodeMappingContainer
		, bool bInTransferPoseInGlobalSpace
		, bool bResetInputPoseToInitial);

	UE_API void UpdateInputOutputMappingIfRequired(UControlRig* InControlRig
		, URigHierarchy* InHierarchy
		, const FPoseValueBundle& InPose
		, int32 InCurrentLOD
		, const TArray<FBoneReference>& InInputBonesToTransfer
		, const TArray<FBoneReference>& InOutputBonesToTransfer
		, const TWeakObjectPtr<UNodeMappingContainer>& InNodeMappingContainer
		, bool bInTransferPoseInGlobalSpace
		, bool bResetInputPoseToInitial);

	UE_API void UpdateInput(UControlRig* ControlRig
		, UE::UAF::FKeyframeState& InOutput
		, const FControlRigIOSettings& InInputSettings
		, const FControlRigIOSettings& InOutputSettings
		, const TWeakObjectPtr<UNodeMappingContainer>& InNodeMappingContainer
		, bool bInExecute
		, bool bInTransferInputPose
		, bool bInResetInputPoseToInitial
		, bool bInTransferPoseInGlobalSpace
		, bool bInTransferInputCurves);

	UE_API void UpdateInput(UControlRig* ControlRig
		, const FPoseValueBundle& InPose
		, const FControlRigIOSettings& InInputSettings
		, const FControlRigIOSettings& InOutputSettings
		, const TWeakObjectPtr<UNodeMappingContainer>& InNodeMappingContainer
		, bool bInTransferInputPose
		, bool bInResetInputPoseToInitial
		, bool bInTransferPoseInGlobalSpace
		, bool bInTransferInputCurves);

	UE_API void UpdateOutput(UControlRig* ControlRig
		, UE::UAF::FKeyframeState& InOutput
		, const FControlRigIOSettings& InOutputSettings
		, const TWeakObjectPtr<UNodeMappingContainer>& InNodeMappingContainer
		, bool bInExecute
		, bool bInTransferPoseInGlobalSpace);

	UE_API void UpdateOutput(UControlRig* ControlRig
		, FPoseValueBundle& InPose
		, const FControlRigIOSettings& InOutputSettings
		, const TWeakObjectPtr<UNodeMappingContainer>& InNodeMappingContainer
		, bool bInTransferPoseInGlobalSpace);

	const TArray<TPair<uint16, uint16>>& GetControlRigBoneInputMappingByIndex() const
	{
		return ControlRigBoneInputMappingByIndex;
	}

	TArray<TPair<uint16, uint16>>& GetControlRigBoneOutputMappingByIndex()
	{
		return ControlRigBoneOutputMappingByIndex;
	}

	const TMap<FName, uint16>& GetControlRigBoneInputMappingByName() const
	{
		return ControlRigBoneInputMappingByName;
	}

	TMap<FName, uint16>& GetControlRigBoneOutputMappingByName()
	{
		return ControlRigBoneOutputMappingByName;
	}

	UE_API bool CheckPoseAdapter() const;

	UE_API bool IsUpdateToDate(const URigHierarchy* InHierarchy) const;

	UE_API void PerformUpdateToDate(UControlRig* ControlRig
		, URigHierarchy* InHierarchy
		, const UE::UAF::FReferencePose& InRefPose
		, int32 InCurrentLOD
		, const TWeakObjectPtr<UNodeMappingContainer>& InNodeMappingContainer
		, bool bInTransferPoseInGlobalSpace
		, bool bInResetInputPoseToInitial);
	UE_API void PerformUpdateToDate(UControlRig* ControlRig
		, URigHierarchy* InHierarchy
		, const FPoseValueBundle& InPose
		, int32 InCurrentLOD
		, const TWeakObjectPtr<UNodeMappingContainer>& InNodeMappingContainer
		, bool bInTransferPoseInGlobalSpace
		, bool bInResetInputPoseToInitial);

	// After PerformUpdateToDate re-commits the mapping mid-frame, PostLinked leaves
	// local=not-dirty/global=dirty -- the state that suits copying an input pose in. Call this
	// once the rig has already solved, so ConvertToLocalPose re-derives locals from the
	// FK-computed globals instead of trusting stale locals.
	UE_API void UpdateDirtyStatesAfterEvaluate(URigHierarchy* InHierarchy);

protected:
	/** Complete mapping from skeleton to control rig bone index */
	TArray<TPair<uint16, uint16>> ControlRigBoneInputMappingByIndex;
	TArray<TPair<uint16, uint16>> ControlRigBoneOutputMappingByIndex;

	/** Complete mapping from skeleton to curve name */
	TArray<TPair<uint16, FName>> ControlRigCurveMappingByIndex;

	/** Rig Hierarchy bone name to required array index mapping */
	TMap<FName, uint16> ControlRigBoneInputMappingByName;
	TMap<FName, uint16> ControlRigBoneOutputMappingByName;

	/** Rig Curve name to Curve mapping */
	TMap<FName, FName> ControlRigCurveMappingByName;

	TArray<bool> HierarchyCurveCopied;

	TSharedPtr<FAnimNextControlRigPoseAdapter> PoseAdapter;

	// A hash to encode the pointer to anim instance
	TOptional<int32> RefPoseSetterHash;
};

} // end namespace UE::UAF

#undef UE_API
