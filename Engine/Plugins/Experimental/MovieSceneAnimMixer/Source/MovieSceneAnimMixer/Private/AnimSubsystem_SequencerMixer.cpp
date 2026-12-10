// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimSubsystem_SequencerMixer.h"

#include "Animation/AnimSubsystem.h"

void FAnimSubsystem_SequencerMixer::Initialize_WorkerThread()
{
	PendingTargets.Empty();
	bPendingReset = false;
	TargetToTaskMap.Empty();
	TargetToPendingNotifiesMap.Empty();
	TargetToNodeDescMap.Empty();
	TargetToNodeEvaluatorMap.Empty();
}

void FAnimSubsystem_SequencerMixer::OnPreUpdate_GameThread(FAnimSubsystemUpdateContext& InContext)
{
	if (bPendingReset)
	{
		bPendingReset = false;
		TargetToTaskMap.Reset();
		TargetToPendingNotifiesMap.Reset();
		TargetToNodeDescMap.Reset();
		TargetToNodeEvaluatorMap.Reset();
	}

	for (TPair<FName, FPendingTarget>& Pair : PendingTargets)
	{
		const FName TargetName = Pair.Key;
		FPendingTarget& Pending = Pair.Value;

		if (Pending.Task.IsSet())
		{
			TargetToTaskMap.FindOrAdd(TargetName) = MoveTemp(Pending.Task.GetValue());
		}

		if (Pending.NodeDesc.IsSet())
		{
			if (Pending.NodeDesc->IsValid())
			{
				TargetToNodeDescMap.FindOrAdd(TargetName) = MoveTemp(Pending.NodeDesc.GetValue());
			}
			else
			{
				// Release the node instances. Nothing is left to run for this target, and keeping them
				// holds animation state the mixer no longer produces.
				TargetToNodeDescMap.Remove(TargetName);
				TargetToNodeEvaluatorMap.Remove(TargetName);
			}
		}

		if (Pending.NotifyBatches.IsSet())
		{
			TargetToPendingNotifiesMap.FindOrAdd(TargetName) = MoveTemp(Pending.NotifyBatches.GetValue());
		}
	}

	PendingTargets.Reset();
}

void FAnimSubsystem_SequencerMixer::RegisterEvalTask(const FName TargetName,
                                                     TSharedPtr<FAnimNextEvaluationTask> EvalTask)
{
	PendingTargets.FindOrAdd(TargetName).Task = MoveTemp(EvalTask);
}

const TSharedPtr<FAnimNextEvaluationTask>* FAnimSubsystem_SequencerMixer::GetEvalTask(const FName TargetName) const
{
	return TargetToTaskMap.Find(TargetName);
}

void FAnimSubsystem_SequencerMixer::RegisterNodeDesc(const FName TargetName,
                                                     const UE::MovieScene::FAnimMixerNodeDescPtr& NodeDesc)
{
	PendingTargets.FindOrAdd(TargetName).NodeDesc = NodeDesc;
}

const UE::MovieScene::FAnimMixerNodeDescPtr* FAnimSubsystem_SequencerMixer::GetNodeDesc(const FName TargetName) const
{
	return TargetToNodeDescMap.Find(TargetName);
}

UE::MovieScene::FAnimMixerStandaloneEvaluator& FAnimSubsystem_SequencerMixer::GetNodeEvaluator(const FName TargetName)
{
	TSharedPtr<UE::MovieScene::FAnimMixerStandaloneEvaluator>& Evaluator = TargetToNodeEvaluatorMap.FindOrAdd(TargetName);
	if (!Evaluator.IsValid())
	{
		Evaluator = MakeShared<UE::MovieScene::FAnimMixerStandaloneEvaluator>();
	}

	return *Evaluator;
}

void FAnimSubsystem_SequencerMixer::ResetEvalTasks()
{
	PendingTargets.Reset();
	bPendingReset = true;
}

void FAnimSubsystem_SequencerMixer::StagePendingNotifyBatches(const FName TargetName, TArray<FSequencerMixerPendingNotifyBatch>&& InBatches)
{
	PendingTargets.FindOrAdd(TargetName).NotifyBatches = MoveTemp(InBatches);
}

TArray<FSequencerMixerPendingNotifyBatch> FAnimSubsystem_SequencerMixer::ConsumePendingNotifyBatches(const FName TargetName)
{
	TArray<FSequencerMixerPendingNotifyBatch> Result;
	if (TArray<FSequencerMixerPendingNotifyBatch>* Found = TargetToPendingNotifiesMap.Find(TargetName))
	{
		Result = MoveTemp(*Found);
		TargetToPendingNotifiesMap.Remove(TargetName);
	}
	return Result;
}
