// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BindableValue/UAFBindableTypes.h"
#include "Kismet/KismetMathLibrary.h"
#include "Module/UAFMeshTransformComponent.h"
#include "UAF/AbstractSkeleton/LabelBinding.h"
#include "UAF/AnimNodeCore/IUAFNodeComponentCache.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UAF/Notify/UAFNotifyInjectedModifierDesc.h"
#include "UAF/Notify/UAFSpawnModifierNotifyState.h"
#include "UAF/PoseAttribute/UAFPoseAttributeRequestComponent.h"

#include "UAFPlannedAlignmentWarpAnimNode.generated.h"

namespace UE::UAF
{

class FPoseValueBundle;

UENUM()
enum class EUAFPlannedAlignmentCurveType : uint8
{
	// Warp in proportion to the translation the animation covers, so the warp happens while the animation moves
	FromRootMotionTranslation,
	// Warp in proportion to the rotation the animation covers, so the warp happens while the animation turns
	FromRootMotionRotation,
	Linear,
	EaseIn,
	EaseOut,
	EaseInOut,
	Instant,
	DoNotWarp,
};

UENUM()
enum class EUAFPlannedAlignmentUpdateMode : uint8
{
	// Each frame, apply root motion to get to the expected part of the alignment path in world space
	World,
	// Each frame, apply the root motion from the alignment path relative to the previous frame
	Relative,
};

USTRUCT()
struct FUAFPlannedAlignmentWarpCurve
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Properties)
	EUAFPlannedAlignmentCurveType CurveType = EUAFPlannedAlignmentCurveType::FromRootMotionTranslation;

	// Time to start warping, as a ratio of the duration of the notify
	UPROPERTY(EditAnywhere, Category = Properties, meta = (UIMin = "0.0", UIMax = "1.0"))
	float StartRatio = 0.f;

	// Time to complete warping, as a ratio of the duration of the notify
	UPROPERTY(EditAnywhere, Category = Properties, meta = (UIMin = "0.0", UIMax = "1.0"))
	float EndRatio = 1.f;
};

USTRUCT()
struct FUAFPlannedAlignmentSteeringSettings
{
	GENERATED_BODY()

	// Smooth the steering target orientation to avoid instant orientation changes
	UPROPERTY(EditAnywhere, Category = Properties)
	bool bEnableSmoothing = true;

	UPROPERTY(EditAnywhere, Category = Properties, meta = (EditCondition = "bEnableSmoothing"))
	float SmoothStiffness = 300.f;

	UPROPERTY(EditAnywhere, Category = Properties, meta = (EditCondition = "bEnableSmoothing"))
	float SmoothDamping = 1.f;

	// Steering is skipped when the warped movement direction differs from the animated one by more than this many degrees
	UPROPERTY(EditAnywhere, Category = Properties)
	float AngleThreshold = 135.f;
};

/** Authored settings shared by the notify and the spawned node desc. */
USTRUCT()
struct FUAFPlannedAlignmentWarpSettings
{
	GENERATED_BODY()

	// World transform to align to. Read once, when the alignment path is planned.
	UPROPERTY(EditAnywhere, Category = TargetTransform)
	FBindableTransform TargetTransform;

	// Offset from the root (or align bone) to align to the target transform
	UPROPERTY(EditAnywhere, Category = TargetTransform)
	FTransform AlignOffset;

	// Optional bone to land on the target transform at the end of the window. Unset = align the root.
	UPROPERTY(EditAnywhere, Category = TargetTransform)
	FUAFBoneTransformLabelBinding AlignBoneLabel;

	// Only allow yaw in the target transform
	UPROPERTY(EditAnywhere, Category = TargetTransform)
	bool bForceTargetTransformUpright = false;

	UPROPERTY(EditAnywhere, Category = TargetTransform)
	EUAFPlannedAlignmentUpdateMode UpdateMode = EUAFPlannedAlignmentUpdateMode::World;

	// Disables this alignment when true at the start of the notify
	UPROPERTY(EditAnywhere, Category = TargetTransform)
	FBindableBool Disable;

	UPROPERTY(EditAnywhere, Category = Blending, meta = (EditCondition = "!bSeparateTranslationCurves"))
	FUAFPlannedAlignmentWarpCurve TranslationWarpingCurve;

	// Warp translation along and across the movement direction with separate curves
	UPROPERTY(EditAnywhere, Category = Blending)
	bool bSeparateTranslationCurves = false;

	UPROPERTY(EditAnywhere, Category = Blending, meta = (EditCondition = "bSeparateTranslationCurves"))
	FUAFPlannedAlignmentWarpCurve TranslationWarpingCurve_InMovementDirection;

	UPROPERTY(EditAnywhere, Category = Blending, meta = (EditCondition = "bSeparateTranslationCurves"))
	FUAFPlannedAlignmentWarpCurve TranslationWarpingCurve_OutOfMovementDirection;

	UPROPERTY(EditAnywhere, Category = Blending)
	FUAFPlannedAlignmentWarpCurve RotationWarpingCurve;

	// Rotate the character by the difference between the animated and warped movement directions, to keep facing the direction of movement
	UPROPERTY(EditAnywhere, Category = Steering)
	bool bEnableSteering = false;

	UPROPERTY(EditAnywhere, Category = Steering, meta = (EditCondition = "bEnableSteering"))
	FUAFPlannedAlignmentSteeringSettings SteeringSettings;
};

/**
 * Plans a warped root trajectory once, from the root-motion samples requested by its node, then plays it back by
 * overriding root motion until the end of the notify window.
 */
USTRUCT(Experimental)
struct FUAFPlannedAlignmentWarpPostAnimOp : public FUAFAnimOp
{
	GENERATED_BODY()
	UAF_DECLARE_ANIMOP(FUAFPlannedAlignmentWarpPostAnimOp)

	FUAFPlannedAlignmentWarpPostAnimOp();

	virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

	// Set by the node before the first evaluation. The desc outlives this op.
	const FUAFPlannedAlignmentWarpSettings* Settings = nullptr;

	float SpanStartTime = 0.f;
	float SpanEndTime = 0.f;

	// Number of root-motion trajectory samples the node registered requests for, including the one past the window end
	int32 NumRequestedSamples = 0;

	// Written by the node each update
	float CurrentTime = 0.f;
	float DeltaTime = 0.f;
	FTransform RootBoneTransform = FTransform::Identity;
	FTransform TargetTransform = FTransform::Identity;
	bool bDisabled = false;

	// Read back by the node to drop its requests once the path is planned
	bool bPlanned = false;

private:
	bool TryPlan(const FPoseValueBundle& ValueBundle, const FTransform& SourceRootMotion, const UObject* VLogObject);
	float GetWeight(float Time, const FUAFPlannedAlignmentWarpCurve& WarpCurve) const;
	void VLogTrajectories(const UObject* VLogObject, const FTransform& CurrentTargetTransform) const;

	float ActualStartTime = 0.f;
	float RoundedEndTime = 0.f;
	float PreviousFrame = 0.f;

	FTransform StartingRootTransform = FTransform::Identity;
	FTransform PlannedTargetTransform = FTransform::Identity;

	FQuat FilteredSteeringTarget = FQuat::Identity;
	FQuaternionSpringState TargetSmoothingState;

	// Unwarped root trajectory relative to the plan start, one sample per alignment frame plus one past the end
	TArray<FTransform> AnimTrajectory;
	TArray<float> TranslationCurve;
	TArray<float> RotationCurve;
	TArray<FTransform> WarpedTrajectory;
};

USTRUCT(Experimental, DisplayName = "Planned Alignment Warp")
struct FUAFPlannedAlignmentWarpAnimNodeDesc : public FUAFModifierAnimNodeDesc
{
	GENERATED_BODY()

	UPROPERTY()
	float SpanStartTime = 0.f;

	UPROPERTY()
	float SpanEndTime = 0.f;

	UPROPERTY(EditAnywhere, Category = Properties)
	FUAFPlannedAlignmentWarpSettings Settings;

	// FUAFAnimNodeData impl
	virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
};

/** Lets UUAFPlannedAlignmentWarpNotifyState inject FUAFPlannedAlignmentWarpAnimNode at a notify injection site. */
USTRUCT(Experimental, meta = (Hidden))
struct FUAFPlannedAlignmentWarpInjectedModifierDesc : public FUAFNotifyInjectedModifierDesc
{
	GENERATED_BODY()

	// The desc of the injected node, which the node reads for as long as it lives.
	UPROPERTY()
	FUAFPlannedAlignmentWarpAnimNodeDesc Desc;

	// FUAFNotifyInjectedModifierDesc impl
	virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& Child) const override;
};

/**
 * Planned alignment modifier node. Requests the source's root-motion trajectory to the window end through the
 * pose-attribute request system, then hands the results to its op, which plans and plays back a warped path.
 * Only one planned alignment can be active at a time: its requests publish under fixed names.
 */
struct FUAFPlannedAlignmentWarpAnimNode
	: FUAFModifierAnimNode
	, IUAFNodeComponentCaches<FUAFPoseAttributeRequestComponent, FUAFMeshTransformComponent>
{
	using DescType = FUAFPlannedAlignmentWarpAnimNodeDesc;

	FUAFPlannedAlignmentWarpAnimNode(FUAFAnimGraphUpdateContext& Context, const FUAFPlannedAlignmentWarpAnimNodeDesc& InData, const FUAFAnimNodePtr& Child = nullptr);

	virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if UAF_TRACE_ENABLED
	virtual FString GetDebugName() const override;
	virtual UStruct* GetDebugStruct() const override;
#endif

private:
	FUAFPlannedAlignmentWarpPostAnimOp PostAnimOp;
	const FUAFPlannedAlignmentWarpAnimNodeDesc& Data;

	FUAFPoseAttributeRequestOwner RequestOwner;
	TArray<int64> TrajectoryRequestHandles;
	int64 AlignBoneRequestHandle = INDEX_NONE;
	bool bFirstUpdate = true;
};

// Immediate notify that spawns FUAFPlannedAlignmentWarpAnimNode for its span
UCLASS(Experimental, MinimalAPI, Blueprintable, Const, hidecategories=Object, collapsecategories, meta = (DisplayName = "UAF Planned Alignment Warp"))
class UUAFPlannedAlignmentWarpNotifyState : public UUAFSpawnModifierNotifyState
{
	GENERATED_BODY()

public:
	UUAFPlannedAlignmentWarpNotifyState(const FObjectInitializer& ObjectInitializer);

	// UUAFSpawnModifierNotifyState impl
	virtual TInstancedStruct<FUAFNotifyInjectedModifierDesc> MakeModifierNodeDesc(const FUAFNotifyPayload& InPayload) const override;

	UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnlyInnerProperties))
	FUAFPlannedAlignmentWarpSettings Settings;
};

} // namespace UE::UAF
