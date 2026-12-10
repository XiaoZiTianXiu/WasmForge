// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ControlRig.h"
#include "CoreTypes.h"
#include "Math/Transform.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UAF/AnimOpCore/UAFAnimOpArrayView.h"
#include "UAF/AnimOps/UAFControlRigAnimOp.h"
#include "UAF/AnimOps/UAFDuplicatePoseAnimOp.h"

#include "MovieSceneControlRigNode.generated.h"

namespace UE::MovieScene
{

/**
 * Gives the rig a pose of its own to work on: a copy of the one beneath it, or an empty one when it
 * is the first contributor.
 *
 * A Control Rig section layers onto what the lower priority sections produced without taking their
 * pose out of the mix. Duplicating alone is not enough, because it leaves the stack untouched when
 * there is nothing beneath, and the rig has to be handed something either way.
 */
struct FMovieSceneControlRigInputPoseAnimOp : public UE::UAF::FUAFAnimOp
{
	MOVIESCENEMIXEDCONTROLRIG_API FMovieSceneControlRigInputPoseAnimOp();

	MOVIESCENEMIXEDCONTROLRIG_API virtual void EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator) override;

private:

	UE::UAF::FUAFDuplicatePoseAnimOp DuplicateOp;
};

} // namespace UE::MovieScene

/**
 * A Control Rig that Sequencer owns and animates, run as part of the mixer.
 *
 * The stock Control Rig description builds its own rig instance from an asset reference. Sequencer
 * already holds an instance whose controls its sections are keying, so this takes that one instead.
 */
USTRUCT()
struct FMovieSceneControlRigNodeDesc : public UE::UAF::FUAFAnimNodeDesc
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UControlRig> ControlRig;

	/** Used for debug drawing only, in the space the rig issues its drawing instructions in. */
	FTransform ComponentTransform = FTransform::Identity;

	//~ Begin FUAFAnimNodeDesc interface
	MOVIESCENEMIXEDCONTROLRIG_API virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
	//~ End FUAFAnimNodeDesc interface
};

namespace UE::MovieScene
{

/** Runs its description's Control Rig over a copy of the pose beneath it. */
struct FMovieSceneControlRigNode : public UE::UAF::FUAFAnimNode
{
	typedef FMovieSceneControlRigNodeDesc DescType;

	MOVIESCENEMIXEDCONTROLRIG_API explicit FMovieSceneControlRigNode(
		UE::UAF::FUAFAnimGraphUpdateContext& Context,
		const FMovieSceneControlRigNodeDesc& InDesc);

	//~ Begin FUAFAnimNode interface
	MOVIESCENEMIXEDCONTROLRIG_API virtual void PreUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context) override;
	MOVIESCENEMIXEDCONTROLRIG_API static void AddReferencedObjects(UE::UAF::FUAFAnimNode* This, FReferenceCollector& Collector);
	//~ End FUAFAnimNode interface

#if UAF_TRACE_ENABLED
	MOVIESCENEMIXEDCONTROLRIG_API virtual FString GetDebugName() const override;
	MOVIESCENEMIXEDCONTROLRIG_API virtual UStruct* GetDebugStruct() const override;
#endif

private:

	/** Owned by the ECS component that produced it, which outlives this node. */
	const FMovieSceneControlRigNodeDesc& Desc;

	/** The op holds a pointer to these rather than a copy, so they have to outlive it. */
	UE::UAF::FUAFControlRigSettings Settings;

	FMovieSceneControlRigInputPoseAnimOp InputPoseOp;
	UE::UAF::FUAFControlRigAnimOp ControlRigOp;

	UE::UAF::FUAFAnimOp* PostAnimOps[2] = { nullptr, nullptr };
	UE::UAF::FUAFAnimOpArrayView PostAnimOpsView;
};

} // namespace UE::MovieScene
