// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "EvaluationVM/EvaluationTask.h"
#include "Templates/SharedPointer.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "MovieSceneLegacyEvalTaskNode.generated.h"

namespace UE::MovieScene
{

/**
 * Runs an evaluation task inside an AnimOp graph.
 *
 * Sections written against the evaluation task component keep contributing to a mixer that now
 * assembles anim nodes. The task cannot run on the op stack directly, so this stands up a private
 * evaluation machine, converts the pose across, runs the task, and converts the result back.
 */
struct FMovieSceneLegacyEvalTaskAnimOp : public UE::UAF::FUAFAnimOp
{
	MOVIESCENEANIMMIXER_API FMovieSceneLegacyEvalTaskAnimOp(uint8 InNumInputs, uint8 InNumOutputs);

	MOVIESCENEANIMMIXER_API virtual void EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator) override;

	TSharedPtr<FAnimNextEvaluationTask> Task;

	/** Poses handed to the task but left on the stack. See FMovieSceneLegacyEvalTaskDesc. */
	uint8 NumPeekedInputs = 0;
};

} // namespace UE::MovieScene

/**
 * Description for an evaluation task contributed by a section that predates anim nodes.
 *
 * NumInputs and NumOutputs describe what the task does to the pose stack. The default suits a
 * section producing a pose from nothing, which is what every shipping producer task does.
 */
USTRUCT(meta=(Hidden))
struct FMovieSceneLegacyEvalTaskDesc : public UE::UAF::FUAFAnimNodeDesc
{
	GENERATED_BODY()

	TSharedPtr<FAnimNextEvaluationTask> Task;

	uint8 NumInputs = 0;
	uint8 NumOutputs = 1;

	/**
	 * Poses the task is shown but does not consume.
	 *
	 * Inside a task program whatever came before is always sitting on the stack, and a task may read
	 * it without taking it. Control Rig does exactly that: it copies the pose beneath, runs the rig,
	 * and pushes the result, leaving the stack as deep as it was. Handing the task an empty stack
	 * instead makes it fall back to a reference pose and silently lose what it was layering onto, so
	 * the pose beneath is shown by default. A task that has no use for it simply ignores it.
	 */
	uint8 NumPeekedInputs = 1;

	/** The node's op takes its arity in its constructor, so a change to it has to rebuild the node. */
	bool MixerShapeMatches(const FMovieSceneLegacyEvalTaskDesc& Other) const
	{
		return NumInputs == Other.NumInputs && NumOutputs == Other.NumOutputs;
	}

	//~ Begin FUAFAnimNodeDesc interface
	MOVIESCENEANIMMIXER_API virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
	//~ End FUAFAnimNodeDesc interface
};

namespace UE::MovieScene
{

/** Hosts the op that runs a legacy evaluation task. */
struct FMovieSceneLegacyEvalTaskNode : public UE::UAF::FUAFAnimNode
{
	typedef FMovieSceneLegacyEvalTaskDesc DescType;

	MOVIESCENEANIMMIXER_API explicit FMovieSceneLegacyEvalTaskNode(
		UE::UAF::FUAFAnimGraphUpdateContext& Context,
		const FMovieSceneLegacyEvalTaskDesc& InDesc);

	/** Points the node at this frame's copy of its section's description. */
	MOVIESCENEANIMMIXER_API void Rebind(const FMovieSceneLegacyEvalTaskDesc& InDesc);

	//~ Begin FUAFAnimNode interface
	MOVIESCENEANIMMIXER_API virtual void PreUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context) override;
	//~ End FUAFAnimNode interface

#if UAF_TRACE_ENABLED
	MOVIESCENEANIMMIXER_API virtual FString GetDebugName() const override;
	MOVIESCENEANIMMIXER_API virtual UStruct* GetDebugStruct() const override;
#endif

private:

	/** Owned by the ECS component that produced it, which outlives this node. */
	/**
	 * The description this node reads each update.
	 *
	 * Held as a pointer rather than a reference because a node outlives the tree it was built in.
	 * Each rebuild copies the section's description into the new tree and rebinds the node to that
	 * copy; keeping a reference to the old one would leave it pointing at freed memory.
	 */
	const FMovieSceneLegacyEvalTaskDesc* Desc = nullptr;

	FMovieSceneLegacyEvalTaskAnimOp LegacyTaskOp;
};

} // namespace UE::MovieScene
