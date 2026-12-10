// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/AnimInstance.h"
#include "RigMapperPoseAuthoringAnimInstance.generated.h"

class UControlRig;
class UPoseAsset;
struct FPoseContext;

/** Evaluates a tool-owned rig directly into a preview component, without Sequencer. */
UCLASS(Transient, NotBlueprintable)
class URigMapperPoseAuthoringAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS
	// GetProxyOnGameThread is protected; the evaluation test drives the instance without a world.
	friend class FRigMapperPoseAuthoringEvaluationTest;
#endif

public:
	URigMapperPoseAuthoringAnimInstance(const FObjectInitializer& ObjectInitializer);
	void SetControlRig(UControlRig* InControlRig, UPoseAsset* InPoseAsset = nullptr);

#if WITH_DEV_AUTOMATION_TESTS
	void CacheBonesForTest();
	void EvaluatePoseForTest(FPoseContext& OutPose);
#endif

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override;

	UPROPERTY(Transient)
	TObjectPtr<UPoseAsset> PoseAsset;
};
