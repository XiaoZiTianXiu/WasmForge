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
#include "UAF/AnimOpCore/UAFAnimOpTuple.h"
#include "UAF/ValueRuntime/PoseValueBundleSnapshot.h"

#include "UAFFreezeBlendTransitionNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	/**
	 * FUAFFreezeBlendTransitionDesc
	 *
	 * Freeze blend transitions are a simple transition type where by the source pose is captured at the point of transition and held in place while 
	 * blending toward the target. This avoids having to evaluate both the source and target branches throughout the transition which is more performant,
	 * but in general causes a velocity discontinuity which looks bad when the character is moving at fast speeds.
	 */
	USTRUCT(DisplayName = "Freeze Blend Transition")
	struct FUAFFreezeBlendTransitionDesc : public FUAFTransitionDesc
	{
		GENERATED_BODY()
		
		// Duration of the transition in Seconds
		UPROPERTY(EditAnywhere, Category = Properties)
		float Duration = 0.25f;

		UPROPERTY(EditAnywhere, Category = Properties)
		EAlphaBlendOption BlendOption = UE::Anim::DefaultBlendOption;
		
		UPROPERTY(EditAnywhere, Category = Properties)
		EUAFTimedTransitionPhaseSync PhaseSync = EUAFTimedTransitionPhaseSync::None;

		// FUAFTransitionDesc impl
		virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr Source, FUAFAnimNodePtr Target) const override;
		virtual float GetDuration(FUAFAnimGraphUpdateContext&) const override { return Duration; }
	};

	/**
	 * FUAFFreezeBlendTransitionNode
	 *
	 * Instance data for a freeze blend transition
	 */
	class FUAFFreezeBlendTransitionNode : public FUAFTimedTransitionNode
	{
	public:
		UE_API FUAFFreezeBlendTransitionNode(
			FUAFAnimGraphUpdateContext& Context, 
			FUAFAnimNodePtr InSource, 
			FUAFAnimNodePtr InTarget, 
			float InDuration, 
			EAlphaBlendOption InBlendOption,
			EUAFTimedTransitionPhaseSync PhaseSync = EUAFTimedTransitionPhaseSync::None);

		// FUAFAnimNode impl
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif
		int32 UpdateStage = 0;

		FPoseValueBundleSnapshot Source;

		TUAFAnimOpTuple<
			FUAFStorePoseAnimOp, 
			FUAFLoadPoseAnimOp,
			FUAFBlendTwoAnimOp> PoseRecordOps;

		TUAFAnimOpTuple<
			FUAFLoadPoseAnimOp,
			FUAFSwapPoseAnimOp, 
			FUAFBlendTwoAnimOp> PoseLoadOps;
	};
}

#undef UE_API
