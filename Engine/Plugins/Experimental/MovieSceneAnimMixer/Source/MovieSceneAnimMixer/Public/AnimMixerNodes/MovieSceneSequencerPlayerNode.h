// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/AnimSequence.h"
#include "Animation/AnimTypes.h"
#include "CoreTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimOps/UAFDecompressAnimSequenceAnimOp.h"

#include "MovieSceneSequencerPlayerNode.generated.h"

/**
 * An animation sampled at a time the sequence decides, rather than one advancing under its own play
 * rate.
 *
 * The mixer rewrites CurrentTime and DeltaTimeRecord every evaluation and the live node reads them,
 * so scrubbing, looping and timewarp are all just a different time arriving here. Supplying the
 * delta record rather than only the time is what lets the sampling op emit the notifies crossed
 * since the previous evaluation.
 */
USTRUCT(meta=(Hidden))
struct FMovieSceneSequencerPlayerNodeDesc : public UE::UAF::FUAFAnimNodeDesc
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UAnimSequence> Sequence;

	/** Position to sample, in seconds. */
	float CurrentTime = 0.0f;

	/** Previous position and elapsed time, which together define the notify window. */
	FDeltaTimeRecord DeltaTimeRecord;

	bool bIsLooping = false;

	/** Whether the sequence's notifies are emitted for the window the delta record describes. */
	bool bFireNotifies = true;

	/** Leaves the root bone animated despite the sequence's Force Root Lock, for a root motion source. */
	bool bSuppressForceRootLock = false;

	/**
	 * Whether the sampling lifts root motion out of the pose itself.
	 *
	 * Off by default because the mixer runs its own extraction over the sampled pose, and a leaf that
	 * has already taken the root out hands that extraction a root bone sitting at the reference pose.
	 */
	bool bExtractRootMotion = false;

	//~ Begin FUAFAnimNodeDesc interface
	MOVIESCENEANIMMIXER_API virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
	//~ End FUAFAnimNodeDesc interface
};

namespace UE::MovieScene
{

/** Samples its description's animation at the description's time. */
struct FMovieSceneSequencerPlayerNode : public UE::UAF::FUAFAnimNode
{
	typedef FMovieSceneSequencerPlayerNodeDesc DescType;

	MOVIESCENEANIMMIXER_API explicit FMovieSceneSequencerPlayerNode(
		UE::UAF::FUAFAnimGraphUpdateContext& Context,
		const FMovieSceneSequencerPlayerNodeDesc& InDesc);

	//~ Begin FUAFAnimNode interface
	MOVIESCENEANIMMIXER_API virtual void PreUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context) override;
	MOVIESCENEANIMMIXER_API static void AddReferencedObjects(UE::UAF::FUAFAnimNode* This, FReferenceCollector& Collector);
	//~ End FUAFAnimNode interface

#if UAF_TRACE_ENABLED
	MOVIESCENEANIMMIXER_API virtual FString GetDebugName() const override;
	MOVIESCENEANIMMIXER_API virtual UStruct* GetDebugStruct() const override;
#endif

private:

	/** Owned by the ECS component that produced it, which outlives this node. */
	const FMovieSceneSequencerPlayerNodeDesc& Desc;

	UE::UAF::FUAFDecompressAnimSequenceAnimOp DecompressAnimOp;

	/** What the op was last initialised with, since those two are fixed at initialisation. */
	bool bInitializedIsLooping = false;
	bool bInitializedExtractRootMotion = false;
};

} // namespace UE::MovieScene
