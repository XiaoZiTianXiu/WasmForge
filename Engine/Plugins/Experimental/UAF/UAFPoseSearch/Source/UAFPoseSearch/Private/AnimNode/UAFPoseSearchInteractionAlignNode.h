// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AlphaBlend.h"
#include "Math/Transform.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UAF/Notify/UAFNotifyInjectedModifierDesc.h"
#include "UAF/Notify/UAFSpawnModifierNotifyState.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"

#include "UAFPoseSearchInteractionAlignNode.generated.h"

class UCurveFloat;
struct FUAFNotifyPayload;

namespace UE::UAF
{

// Replaces the child's root motion with the delta that lands the character on this frame's blend between
// the warp start transform and the interaction's full aligned transform.
USTRUCT(Experimental)
struct FUAFPoseSearchInteractionAlignPostAnimOp : public FUAFAnimOp
{
	GENERATED_BODY()
	UAF_DECLARE_ANIMOP(FUAFPoseSearchInteractionAlignPostAnimOp)

	FUAFPoseSearchInteractionAlignPostAnimOp();

	virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

	// Per-frame values resolved by the node's PostUpdate
	bool bEnabled = false;
	float Alpha = 0.f;
	FTransform ContextTransform = FTransform::Identity;
	FTransform WarpStart = FTransform::Identity;
	FTransform WarpEnd = FTransform::Identity;

	// Whether to replace the incoming root-motion rotation with the alignment rotation.
	bool bWarpRotation = true;

	// Whether to replace the incoming root-motion translation with the alignment translation.
	bool bWarpTranslation = true;
};

USTRUCT(Experimental, DisplayName = "Pose Search Interaction Align")
struct FUAFPoseSearchInteractionAlignNodeDesc : public FUAFModifierAnimNodeDesc
{
	GENERATED_BODY()

	UPROPERTY()
	float SpanStartTime = 0.f;

	UPROPERTY()
	float SpanEndTime = 0.f;

	UPROPERTY()
	bool bWarpRotation = true;

	UPROPERTY()
	bool bWarpTranslation = true;

	UPROPERTY()
	EAlphaBlendOption EasingFunc = UE::Anim::DefaultBlendOption;

	UPROPERTY()
	TObjectPtr<UCurveFloat> EasingCurve = nullptr;

	// FUAFAnimNodeDesc impl
	virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
};

/** Lets UUAFPoseSearchInteractionAlignNotifyState inject FUAFPoseSearchInteractionAlignNode at a notify injection site. */
USTRUCT(Experimental, meta = (Hidden))
struct FUAFPoseSearchInteractionAlignInjectedModifierDesc : public FUAFNotifyInjectedModifierDesc
{
	GENERATED_BODY()

	// The desc of the injected node, which the node reads for as long as it lives.
	UPROPERTY()
	FUAFPoseSearchInteractionAlignNodeDesc Desc;

	// FUAFNotifyInjectedModifierDesc impl
	virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& Child) const override;
};

/** Multi-character motion matching interaction alignment modifier node. On the first frame inside its span
 *  it samples the interaction result from UPoseSearchInteractionSubsystem and computes where this role's
 *  actor must be at the span end for the interacting characters to match the MultiAnimAsset's authored
 *  arrangement, then drives root motion so the character blends from its current transform to that one. */
struct FUAFPoseSearchInteractionAlignNode : FUAFModifierAnimNode
{
	using DescType = FUAFPoseSearchInteractionAlignNodeDesc;

	// Child is optional, and takes the place of the Input of the desc.
	// A notify injection site passes the chain below it.
	FUAFPoseSearchInteractionAlignNode(FUAFAnimGraphUpdateContext& Context, const FUAFPoseSearchInteractionAlignNodeDesc& InData, const FUAFAnimNodePtr& Child = nullptr);

	virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if UAF_TRACE_ENABLED
	virtual FString GetDebugName() const override;
	virtual UStruct* GetDebugStruct() const override;
#endif

private:
	FUAFPoseSearchInteractionAlignPostAnimOp PostAnimOp;
	const FUAFPoseSearchInteractionAlignNodeDesc& Data;

	// Animation time at which the interaction result was sampled; the blend runs from here to the span end.
	float WarpStartAnimTime = 0.f;
	bool bWarpTargetValid = false;
};

// Immediate notify that spawns FUAFPoseSearchInteractionAlignNode for its span.
// Anim-node counterpart of UNotifyState_PoseSearchInteractionAlignment, which only runs under the EvaluationNotifies trait.
UCLASS(Experimental, MinimalAPI, Blueprintable, Const, hidecategories=Object, collapsecategories, meta = (DisplayName = "UAF MMI Alignment"))
class UUAFPoseSearchInteractionAlignNotifyState : public UUAFSpawnModifierNotifyState
{
	GENERATED_BODY()

public:
	UUAFPoseSearchInteractionAlignNotifyState(const FObjectInitializer& ObjectInitializer);

	// UUAFSpawnModifierNotifyState impl. Bakes this notify's params and the span's timings into the
	// spawned desc - the payload is only valid during this call.
	virtual TInstancedStruct<FUAFNotifyInjectedModifierDesc> MakeModifierNodeDesc(const FUAFNotifyPayload& InPayload) const override;

	// When disabled, the incoming root-motion rotation is preserved and only translation is warped.
	UPROPERTY(EditAnywhere, Category = Properties)
	bool bWarpRotation = true;

	// When disabled, the incoming root-motion translation is preserved and only rotation is warped.
	UPROPERTY(EditAnywhere, Category = Properties)
	bool bWarpTranslation = true;

	UPROPERTY(EditAnywhere, Category = Properties)
	EAlphaBlendOption EasingFunc = UE::Anim::DefaultBlendOption;

	UPROPERTY(EditAnywhere, Category = Properties, meta = (EditCondition = "EasingFunc==EAlphaBlendOption::Custom", EditConditionHides))
	TObjectPtr<UCurveFloat> EasingCurve = nullptr;
};

} // namespace UE::UAF
