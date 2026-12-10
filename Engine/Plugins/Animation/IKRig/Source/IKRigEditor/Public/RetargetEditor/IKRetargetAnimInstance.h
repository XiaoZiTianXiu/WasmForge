// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimPreviewInstance.h"
#include "Animation/AnimNodeBase.h"
#include "AnimNodes/AnimNode_RetargetPoseFromMesh.h"

#include "IKRetargetAnimInstance.generated.h"

enum class ERetargeterOutputMode : uint8;
class UIKRetargeter;

// a node just to preview a retarget pose
USTRUCT(BlueprintInternalUseOnly)
struct FAnimNode_PreviewRetargetPose : public FAnimNode_Base
{
	GENERATED_BODY()

	FPoseLink InputPose;

	/** Retarget asset holding the pose to preview.*/
	TObjectPtr<UIKRetargeter> IKRetargeterAsset = nullptr;

	/** Whether to preview the source or the target */
	ERetargetSourceOrTarget SourceOrTarget;

	/** Amount to blend the retarget pose with the reference pose when shoing the retarget pose */
	float RetargetPoseBlend = 1.0f;

	// FAnimNode_Base interface
	virtual void CacheBones_AnyThread(const FAnimationCacheBonesContext& Context) override;
	virtual void Evaluate_AnyThread(FPoseContext& Output) override;
	// End of FAnimNode_Base interface

	const TArray<FTransform>& GetLocalRetargetPose() const { return RetargetLocalPose; };
	const TArray<FTransform>& GetGlobalRetargetPose() const { return RetargetGlobalPose; };

private:
	// mapping from required bone indices (from LODs) to actual bone indices within the skeletal mesh 
	TArray<int32> RequiredBoneToMeshBoneMap;

	TArray<FTransform> RetargetLocalPose;
	TArray<FTransform> RetargetGlobalPose;
};

UCLASS(transient, NotBlueprintable)
class UIKRetargetAnimInstance : public UAnimPreviewInstance
{
	GENERATED_UCLASS_BODY()

public:

	void SetRetargetMode(const ERetargeterOutputMode& OutputMode);

	void SetRetargetPoseBlend(const float& RetargetPoseBlend);

	void ConfigureAnimInstance(
		const ERetargetSourceOrTarget& SourceOrTarget,
		UIKRetargeter* InIKRetargetAsset,
		TWeakObjectPtr<USkeletalMeshComponent> InSourceMeshComponent);

	void SetOverrideSets(const TArray<FName>& InOverrideSets);

	FIKRetargetProcessor* GetRetargetProcessor();
	
	const FAnimNode_RetargetPoseFromMesh& GetRetargetAnimNode();

	void ForceInitializeProcessor(USkeletalMeshComponent* TargetComponent);

	const TArray<FTransform>& GetLocalRetargetPose() const { return PreviewPoseNode.GetLocalRetargetPose(); };
	const TArray<FTransform>& GetGlobalRetargetPose() const { return PreviewPoseNode.GetGlobalRetargetPose(); };
	
	void RequestFixedTick(){bFixedTickRequested = true;};

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	
	/** Override preupdateanim to allows preview editor fixed-dt ticks */
	virtual void PreUpdateAnimation(float DeltaSeconds) override;
	
	//** Helper to get fixed dt from anim or fallback */
	float GetFixedStepDeltaTime();
	
	bool bFixedTickRequested = false;

	UPROPERTY(Transient)
	FAnimNode_PreviewRetargetPose PreviewPoseNode;
	
	UPROPERTY(Transient)
	FAnimNode_RetargetPoseFromMesh RetargetNode;
};
