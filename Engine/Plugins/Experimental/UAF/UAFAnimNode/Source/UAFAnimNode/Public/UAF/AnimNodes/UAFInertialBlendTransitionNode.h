// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAFTimedTransitionNode.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/IUAFTransitionNode.h"
#include "UAF/AnimNodeCore/IUAFTransitionContainerNode.h"
#include "UAF/AnimNodeCore/UAFTransitionDesc.h"
#include "UAF/AnimOps/UAFStorePoseAnimOp.h"
#include "UAF/AnimOps/UAFLoadPoseAnimOp.h"
#include "UAF/AnimOps/UAFInertializePoseAnimOp.h"
#include "UAF/AnimOps/UAFApplyAdditiveAnimOp.h"
#include "UAF/AnimOpCore/UAFAnimOpTuple.h"
#include "UAF/ValueRuntime/PoseValueBundleSnapshot.h"

#include "UAFInertialBlendTransitionNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	/**
	 * FUAFInertialBlendTransitionDesc
	 *
	 * Shared data for a inertial blend transition.
	 * 
	 * Inertial blend transitions capture two frames of the source and target pose at the point of transition and construct an additive to apply to the
	 * target animation which is faded out over the blend period. This has similar performance to a dead blend, since it only requires evaluating both
	 * the source and target branches for the first two frames.
	 * 
	 * In general inertial blends have a tendancy to violate joint limits when the source and target animations are very different or out of sync. However
	 * they will tend to produce better results than dead-blends when the blend time is relatively short and the source and target animations are very 
	 * similar and in sync.
	 * 
	 * This blend also has what is effectively a frame delay, and will only produce an output that is different to the source branch after one frame.
	 */
	USTRUCT(DisplayName = "Inertial Blend Transition")
	struct FUAFInertialBlendTransitionDesc : public FUAFTransitionDesc
	{
		GENERATED_BODY()

		// Duration of the transition in Seconds
		UPROPERTY(EditAnywhere, Category = Properties)
		float Duration = 0.25f;

		UPROPERTY(EditAnywhere, Category = Properties)
		EUAFTimedTransitionPhaseSync PhaseSync = EUAFTimedTransitionPhaseSync::None;

		// FUAFTransitionDesc impl
		virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr Source, FUAFAnimNodePtr Target) const override;
		virtual float GetDuration(FUAFAnimGraphUpdateContext&) const override { return Duration; }
	};

	/**
	 * FUAFInertialBlendTransitionNode
	 *
	 * Instance data for a inertial blend transition
	 */
	class FUAFInertialBlendTransitionNode : public FUAFTimedTransitionNode
	{
	public:
		UE_API FUAFInertialBlendTransitionNode(
			FUAFAnimGraphUpdateContext& Context, 
			FUAFAnimNodePtr InSource, 
			FUAFAnimNodePtr InTarget, 
			float InDuration, 
			EUAFTimedTransitionPhaseSync PhaseSync = EUAFTimedTransitionPhaseSync::None);

		// FUAFAnimNode impl
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif

	protected:
		// Sets the pose history recorded before this transition was created, so it inertializes from its first update.
		// InPrevSource is the source pose recorded the update before the source node's pose.
		// InPrevTarget is the target pose recorded the update before the target node's pose on our first update.
		// Pass nullptr when the target has no history, it then starts at rest.
		// InPoseDeltaTime is the interval between the previous and current poses, the source and the target share it.
		// Only valid before the first update, on a transition with a source, a target and a positive duration.
		UE_API void SetHistory(const FPoseValueBundleSnapshot& InPrevSource, const FPoseValueBundleSnapshot* InPrevTarget, float InPoseDeltaTime);

	public:
		// Use SetHistory to seed the history, the stage and op tuple layout below is internal to this class
		int32 UpdateStage = 0;

		FPoseValueBundleSnapshot PrevSource;
		FPoseValueBundleSnapshot PrevTarget;
		float PrevDeltaTime = 0.0f;

		FPoseValueBundleSnapshot CurrSource;
		FPoseValueBundleSnapshot CurrTarget;
		float CurrDeltaTime = 0.0f;

		// Set when the history was supplied, CurrDeltaTime then holds its interval instead of our second update's delta time
		bool bHasHistory = false;

		TUAFAnimOpTuple<
			FUAFStorePoseAnimOp,
			FUAFStorePoseAnimOp,
			FUAFLoadPoseAnimOp> PoseRecordOps;

		TUAFAnimOpTuple<
			FUAFStorePoseAnimOp,
			FUAFStorePoseAnimOp,
			FUAFLoadPoseAnimOp,
			FUAFLoadPoseAnimOp,
			FUAFLoadPoseAnimOp,
			FUAFLoadPoseAnimOp,
			FUAFLoadPoseAnimOp,
			FUAFInertializePoseAnimOp,
			FUAFApplyAdditiveAnimOp> PoseRecordAndInertializeOps;

		TUAFAnimOpTuple<
			FUAFLoadPoseAnimOp,
			FUAFLoadPoseAnimOp,
			FUAFLoadPoseAnimOp,
			FUAFLoadPoseAnimOp,
			FUAFInertializePoseAnimOp,
			FUAFApplyAdditiveAnimOp> PoseInertializeOps;
	};
}

#undef UE_API
