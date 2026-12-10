// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Tools/ControlRigPoseAdapter.h"
#include "ReferencePose.h"
#include "LODPose.h"

#define UE_API UAFCONTROLRIG_API

struct FReferenceSkeleton;
class UNodeMappingContainer;
class UControlRig;
class URigHierarchy;
struct FBoneTransformAnimationAttribute;

namespace UE::UAF
{
struct FKeyframeState;
class FPoseValueBundle;
template<typename T> class TBoundValueMap;
}

namespace UE::UAF::ControlRig
{

class FAnimNextControlRigPoseAdapter : public FControlRigPoseAdapter
{
public:
	FAnimNextControlRigPoseAdapter() = default;

	UE_API void CopyLocalBonesFrom(const FLODPoseStack& InPose);
	UE_API void CopyLocalBonesTo(FLODPoseStack& OutPose) const;

	UE_API void CopyLocalBonesFrom(const TBoundValueMap<FBoneTransformAnimationAttribute>& BoneTransforms);
	UE_API void CopyLocalBonesTo(TBoundValueMap<FBoneTransformAnimationAttribute>& BoneTransforms) const;

	UE_API void CopyCurvesFrom(const TArray<FRigCurveElement*>& HierarchyCurves, const FPoseValueBundle& Pose);
	UE_API void CopyCurvesTo(const URigHierarchy* Hierarchy, const TArray<FRigCurveElement*>& HierarchyCurves, const FRigHierarchyStorage& HierarchyStorage, const TConstArrayView<int32>& ChangedCurveIndices, FPoseValueBundle& Pose) const;

	UE_API void UpdateInputOutputMappingIfRequired(const TArray<FName>& NodeNames
		, URigHierarchy* InHierarchy
		, const UE::UAF::FReferencePose& InRefPose
		, const int32 InCurentLOD
		, const TWeakObjectPtr<UNodeMappingContainer>& InNodeMappingContainer
		, bool bInTransferPoseInGlobalSpace
		, bool bInResetInputPoseToInitial);
	UE_API void UpdateInputOutputMappingIfRequired(const TArray<FName>& NodeNames
		, URigHierarchy* InHierarchy
		, const FPoseValueBundle& Pose
		, const int32 InCurentLOD
		, const TWeakObjectPtr<UNodeMappingContainer>& InNodeMappingContainer
		, bool bInTransferPoseInGlobalSpace
		, bool bInResetInputPoseToInitial);

	UE_API bool AddBoneMapping(URigHierarchy* InHierarchy, const TArray<FName>& NodeNames, TArray<int32>& MappedBoneElementIndices, const FName& BoneName, uint16 Index);

	UE_API static const FReferenceSkeleton* GetReferenceSkeleton(const UE::UAF::FReferencePose& InRefPose);
};

} // end namespace UE::UAF

#undef UE_API
