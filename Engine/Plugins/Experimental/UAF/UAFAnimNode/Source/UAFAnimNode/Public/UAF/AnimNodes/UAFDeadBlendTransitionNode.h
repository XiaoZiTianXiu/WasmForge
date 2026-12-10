// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAFTimedTransitionNode.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/IUAFTransitionNode.h"
#include "UAF/AnimNodeCore/IUAFTransitionContainerNode.h"
#include "UAF/AnimNodeCore/UAFTransitionDesc.h"
#include "UAF/AnimOps/UAFBlendTwoAnimOp.h"
#include "UAF/AnimOps/UAFStorePoseAnimOp.h"
#include "UAF/AnimOps/UAFLoadPoseAnimOp.h"
#include "UAF/AnimOps/UAFSwapPoseAnimOp.h"
#include "UAF/AnimOps/UAFExtrapolateTowardsPoseAnimOp.h"
#include "UAF/AnimOpCore/UAFAnimOpTuple.h"
#include "UAF/ValueRuntime/PoseValueBundleSnapshot.h"

#include "UAFDeadBlendTransitionNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	/**
	 * FUAFDeadBlendTransitionDesc
	 *
	 * Shared data for a dead blend transition.
	 * 
	 * Dead blend transitions are a more performant kind of cross-fade blend where the source branch is no longer evaluated after the first two frames and 
	 * instead extrapolated forward in time from two recorded pose snapshots. This extrapolation uses a smart algorithm to try and only extrapolate when 
	 * moving toward the target pose.
	 * 
	 * In general Dead Blends can be used as a more performant version of cross-fade blends, but may occasionally cause the pose to violate joint limits 
	 * in particular when the blend is long. Dead blends therefore work best for short blends and less dynamic motions.
	 */
	USTRUCT(DisplayName = "Dead Blend Transition")
	struct FUAFDeadBlendTransitionDesc : public FUAFTransitionDesc
	{
		GENERATED_BODY()

		// Duration of the transition in Seconds
		UPROPERTY(EditAnywhere, Category = Properties)
		float Duration = 0.25f;

		UPROPERTY(EditAnywhere, Category = Properties)
		EAlphaBlendOption BlendOption = UE::Anim::DefaultBlendOption;
		
		UPROPERTY(EditAnywhere, Category = Properties)
		EUAFTimedTransitionPhaseSync PhaseSync = EUAFTimedTransitionPhaseSync::None;

		UPROPERTY(EditAnywhere, Category = Properties)
		FUAFExtrapolateTowardsSettings ExtrapolationSettings;

		// FUAFTransitionDesc impl
		virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr Source, FUAFAnimNodePtr Target) const override;
		virtual float GetDuration(FUAFAnimGraphUpdateContext&) const override { return Duration; }
	};

	/**
	 * FUAFDeadBlendTransitionNode
	 *
	 * Instance data for a dead blend transition
	 */
	class FUAFDeadBlendTransitionNode : public FUAFTimedTransitionNode
	{
	public:
		UE_API FUAFDeadBlendTransitionNode(
			FUAFAnimGraphUpdateContext& Context, 
			FUAFAnimNodePtr InSource, 
			FUAFAnimNodePtr InTarget, 
			float InDuration, 
			EAlphaBlendOption InBlendOption,
			EUAFTimedTransitionPhaseSync PhaseSync = EUAFTimedTransitionPhaseSync::None,
			const FUAFExtrapolateTowardsSettings& ExtrapolationSettings = FUAFExtrapolateTowardsSettings());

		// FUAFAnimNode impl
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif
		int32 UpdateStage = 0;

		FPoseValueBundleSnapshot PrevSource;
		FPoseValueBundleSnapshot PrevTarget;
		float PrevDeltaTime = 0.0f;

		FPoseValueBundleSnapshot CurrSource;
		FPoseValueBundleSnapshot CurrTarget;
		float CurrDeltaTime = 0.0f;

		TUAFAnimOpTuple<
			FUAFStorePoseAnimOp, 
			FUAFStorePoseAnimOp,
			FUAFLoadPoseAnimOp,
			FUAFLoadPoseAnimOp,
			FUAFBlendTwoAnimOp> PoseRecordOps;

		TUAFAnimOpTuple<
			FUAFLoadPoseAnimOp,
			FUAFLoadPoseAnimOp,
			FUAFLoadPoseAnimOp,
			FUAFLoadPoseAnimOp,
			FUAFExtrapolateTowardsPoseAnimOp, 
			FUAFSwapPoseAnimOp, 
			FUAFBlendTwoAnimOp> PoseExtrapolateOps;
	};
}

#undef UE_API
