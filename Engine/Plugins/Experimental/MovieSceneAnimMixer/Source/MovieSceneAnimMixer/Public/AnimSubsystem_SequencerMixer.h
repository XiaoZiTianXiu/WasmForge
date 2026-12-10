// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "AnimMixerStandaloneEvaluation.h"
#include "EvaluationVM/EvaluationTask.h"
#include "Animation/AnimSubsystemInstance.h"
#include "Animation/AnimInstance.h"
#include "Misc/Optional.h"
#include "MovieSceneAnimMixerNotifyTypes.h"

#include "AnimSubsystem_SequencerMixer.generated.h"

/**
 * Allows sequencer's anim mixer system to communicate with mixer nodes in an anim blueprint.
 *
 * Sequencer writes from the game thread while the graph may be updating or evaluating on a worker.
 * Writes land in a pending set that only the game thread touches, and are handed to the set the
 * graph reads in OnPreUpdate_GameThread, which runs before any worker work on this instance.
 */
USTRUCT()
struct FAnimSubsystem_SequencerMixer : public FAnimSubsystemInstance
{
	GENERATED_BODY()

	// FAnimSubsystemInstance interface
	MOVIESCENEANIMMIXER_API virtual void Initialize_WorkerThread() override;
	MOVIESCENEANIMMIXER_API virtual void OnPreUpdate_GameThread(FAnimSubsystemUpdateContext& InContext) override;

	void RegisterEvalTask(FName TargetName, TSharedPtr<FAnimNextEvaluationTask> EvalTask);

	const TSharedPtr<FAnimNextEvaluationTask>* GetEvalTask(FName TargetName) const;

	/** Registers the mixer's anim node tree, which supersedes the evaluation task for that target. */
	MOVIESCENEANIMMIXER_API void RegisterNodeDesc(FName TargetName, const UE::MovieScene::FAnimMixerNodeDescPtr& NodeDesc);

	MOVIESCENEANIMMIXER_API const UE::MovieScene::FAnimMixerNodeDescPtr* GetNodeDesc(FName TargetName) const;

	/**
	 * Returns the evaluator running a target's node tree.
	 *
	 * Kept here rather than on the node because the anim slot node reaches the mixer through a
	 * modular feature that only carries the target name, and the node instances have to persist
	 * between frames either way.
	 */
	MOVIESCENEANIMMIXER_API UE::MovieScene::FAnimMixerStandaloneEvaluator& GetNodeEvaluator(FName TargetName);

	void ResetEvalTasks();

	void StagePendingNotifyBatches(FName TargetName, TArray<FSequencerMixerPendingNotifyBatch>&& InBatches);

	TArray<FSequencerMixerPendingNotifyBatch> ConsumePendingNotifyBatches(FName TargetName);

private:

	/** What sequencer has written for one target since the graph last took delivery. */
	struct FPendingTarget
	{
		TOptional<TSharedPtr<FAnimNextEvaluationTask>> Task;
		TOptional<UE::MovieScene::FAnimMixerNodeDescPtr> NodeDesc;
		TOptional<TArray<FSequencerMixerPendingNotifyBatch>> NotifyBatches;
	};

	// Game thread only.
	TMap<FName, FPendingTarget> PendingTargets;
	bool bPendingReset = false;

	// Read by the graph, written only from OnPreUpdate_GameThread.
	TMap<FName, TSharedPtr<FAnimNextEvaluationTask>> TargetToTaskMap;
	TMap<FName, TArray<FSequencerMixerPendingNotifyBatch>> TargetToPendingNotifiesMap;
	TMap<FName, UE::MovieScene::FAnimMixerNodeDescPtr> TargetToNodeDescMap;
	TMap<FName, TSharedPtr<UE::MovieScene::FAnimMixerStandaloneEvaluator>> TargetToNodeEvaluatorMap;
};
