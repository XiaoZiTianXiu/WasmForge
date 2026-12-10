// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/AnimSequence.h"
#include "BindableValue/UAFBindableTypes.h"
#include "CoreMinimal.h"
#include "Module/UAFMeshTransformComponent.h"
#include "UAF/AbstractSkeleton/LabelBinding.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimNodeCore/IUAFNodeComponentCache.h"
#include "UAF/Attributes/TypedSetSchema.h"
#include "UAF/PoseAttribute/UAFPoseAttributeRequest.h"
#include "UAF/PoseAttribute/UAFPoseAttributeRequestComponent.h"
#include "UAF/Notify/UAFNotifyInjectedModifierDesc.h"
#include "UAF/Notify/UAFSpawnModifierNotifyState.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"

#include "UAFAlignWarpAnimNode.generated.h"

namespace UE::UAF
{

USTRUCT(Experimental)
struct FUAFAlignWarpPostAnimOp : public FUAFAnimOp
{
	GENERATED_BODY()
	UAF_DECLARE_ANIMOP(FUAFAlignWarpPostAnimOp)

	FUAFAlignWarpPostAnimOp();

	virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

	// Unbound bone-transform value holding the align bone's window-end transform relative to the
	// source's current root-motion frame, published from this node's FUAFBoneAttributeRequest.
	// Absent value = align the root instead (see below).
	FName TargetPoseName;

	// Unbound transform value holding the root-motion delta to the window end, published from
	// this node's FUAFRootMotionDeltaRequest. Used when no align bone is authored.
	FName RemainingRootMotionName;

	FTransform WarpAlignErrorTransform = FTransform::Identity;
	FTransform RootBoneTransform = FTransform::Identity;
	FTransform AlignBoneTransform = FTransform::Identity;

	float AccumulatedTime = 0.f;
	float StartTime = 0.f;
	float EndTime = 0.f;

	// Whether to replace the incoming root-motion rotation with the alignment rotation.
	bool bWarpRotation = true;

	// Whether to replace the incoming root-motion translation with the alignment translation.
	bool bWarpTranslation = true;

	// Whether the initial warp align error is calculated
	bool bWarpAlignErrorValid = false;

	// Curve is GC-kept by the desc's TObjectPtr. the op is transient and outlived by the desc that populates it.
	EAlphaBlendOption AddTranslationEasingFunc = UE::Anim::DefaultBlendOption;
	UCurveFloat* AddTranslationEasingCurve = nullptr;
};

USTRUCT(Experimental, DisplayName = "Align Warp")
struct FUAFAlignWarpAnimNodeDesc : public FUAFModifierAnimNodeDesc
{
	GENERATED_BODY()

	UPROPERTY()
	float SpanStartTime = 0.f;

	UPROPERTY()
	float SpanEndTime = 0.f;

	UPROPERTY()
	FUAFBoneTransformLabelBinding AlignBoneLabel;

	UPROPERTY()
	FBindableTransform AlignBoneTransform;

	UPROPERTY()
	FBindableTransform AlignBoneTransformOffset;

	UPROPERTY()
	bool bWarpRotation = true;

	UPROPERTY()
	bool bWarpTranslation = true;

	UPROPERTY()
	EAlphaBlendOption AddTranslationEasingFunc = UE::Anim::DefaultBlendOption;

	UPROPERTY()
	TObjectPtr<UCurveFloat> AddTranslationEasingCurve = nullptr;

	// FUAFAnimNodeData impl
	virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
};

/** Lets UUAFAlignWarpNotifyState inject FUAFAlignWarpAnimNode at a notify injection site. */
USTRUCT(Experimental, meta = (Hidden))
struct FUAFAlignWarpInjectedModifierDesc : public FUAFNotifyInjectedModifierDesc
{
	GENERATED_BODY()

	// The desc of the injected node, which the node reads for as long as it lives.
	UPROPERTY()
	FUAFAlignWarpAnimNodeDesc Desc;

	// FUAFNotifyInjectedModifierDesc impl
	virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& Child) const override;
};

/** Warp-alignment modifier node. Requests the window-end target pose (and remaining root
 *  motion) from whatever source produces the pose - sequence player, blend, or generator -
 *  via the pose-attribute request system; its op consumes the published results. */
struct FUAFAlignWarpAnimNode
	: FUAFModifierAnimNode
	, IUAFNodeComponentCaches<FUAFPoseAttributeRequestComponent, FUAFMeshTransformComponent>
{
	using DescType = FUAFAlignWarpAnimNodeDesc;

	FUAFAlignWarpAnimNode(FUAFAnimGraphUpdateContext& Context, const FUAFAlignWarpAnimNodeDesc& InData, const FUAFAnimNodePtr& Child = nullptr);

	virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if UAF_TRACE_ENABLED
	virtual FString GetDebugName() const override;
	virtual UStruct* GetDebugStruct() const override;
#endif

private:
	FUAFAlignWarpPostAnimOp PostAnimOp;
	const FUAFAlignWarpAnimNodeDesc& Data;

	// Persistent request registration (module component reached via the node component cache).
	FUAFPoseAttributeRequestOwner RequestOwner;
	int64 BoneRequestHandle = INDEX_NONE;
	int64 RootMotionRequestHandle = INDEX_NONE;
};

// Immediate notify that spawns FUAFAlignWarpAnimNode for its span
UCLASS(Experimental, MinimalAPI, Blueprintable, Const, hidecategories=Object, collapsecategories, meta = (DisplayName = "UAF Align Warp"))
class UUAFAlignWarpNotifyState : public UUAFSpawnModifierNotifyState
{
	GENERATED_BODY()

public:
	UUAFAlignWarpNotifyState(const FObjectInitializer& ObjectInitializer);

	// UUAFSpawnModifierNotifyState impl. Bakes this notify's params and the span's timings into the
	// spawned desc - the payload is only valid during this call.
	virtual TInstancedStruct<FUAFNotifyInjectedModifierDesc> MakeModifierNodeDesc(const FUAFNotifyPayload& InPayload) const override;

	// Abstract-skeleton label of the bone to land on the align transform. Unset = align the root.
	UPROPERTY(EditAnywhere, Category = TargetTransform)
	FUAFBoneTransformLabelBinding AlignBoneLabel;

	UPROPERTY(EditAnywhere, Category = Properties)
	FBindableTransform AlignBoneTransform;

	UPROPERTY(EditAnywhere, Category = Properties)
	FBindableTransform AlignBoneTransformOffset;

	// When disabled, the incoming root-motion rotation is preserved and only translation is warped.
	UPROPERTY(EditAnywhere, Category = Properties)
	bool bWarpRotation = true;

	// When disabled, the incoming root-motion translation is preserved and only rotation is warped.
	UPROPERTY(EditAnywhere, Category = Properties)
	bool bWarpTranslation = true;

	UPROPERTY(EditAnywhere, Category = Properties)
	EAlphaBlendOption AddTranslationEasingFunc = UE::Anim::DefaultBlendOption;

	UPROPERTY(EditAnywhere, Category = Properties, meta = (EditCondition = "AddTranslationEasingFunc==EAlphaBlendOption::Custom", EditConditionHides))
	TObjectPtr<class UCurveFloat> AddTranslationEasingCurve = nullptr;
};

} // namespace UE::UAF
