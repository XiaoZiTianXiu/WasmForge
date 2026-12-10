// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigUnit_UAFMoverStep.h"

#include "Animation/AnimRootMotionProvider.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "DefaultMovementSet/CharacterMoverSimulationTypes.h"
#include "Graph/AnimNext_LODPose.h"
#include "MoveLibrary/MoverBlackboard.h"
#include "MoveLibrary/MoverGameplayTagUtils.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulation.h"
#include "UAF/ValueRuntime/IVirtualValueBundle.h"
#include "UAFMoverSimulationHost.h"
#include "UAFMoverTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_UAFMoverStep)

namespace
{
	// Returns the context if it belongs to the step currently running on this thread. Returns null for a context
	// from another run or outside a Mover step.
	const FUAFMoverStepContext* ResolveContext(const FUAFMoverStepContext& Context)
	{
		return Context.IsInStep() ? &Context : nullptr;
	}
}

FRigUnit_UAFMoverGetStepInfo_Execute()
{
	if (const FUAFMoverStepContext* Step = ResolveContext(Context))
	{
		const FMoverTimeStep& TimeStep = Step->TimeStep;
		StepSeconds = TimeStep.StepMs / 1000.0f;
		ServerFrame = TimeStep.ServerFrame;
		bIsResimulating = TimeStep.bIsResimulating;
		bIsValid = true;
	}
	else
	{
		StepSeconds = 0.0f;
		ServerFrame = INDEX_NONE;
		bIsResimulating = false;
		bIsValid = false;
	}
}

FRigUnit_UAFMoverGetTransformState_Execute()
{
	const FUAFMoverStepContext* Step = ResolveContext(Context);
	const FMoverDefaultSyncState* DefaultSyncState = Step
		? Step->StartState->SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>() : nullptr;
	if (DefaultSyncState)
	{
		Location = DefaultSyncState->GetLocation_WorldSpace();
		Orientation = DefaultSyncState->GetOrientation_WorldSpace();
		Velocity = DefaultSyncState->GetVelocity_WorldSpace();
		AngularVelocityDegrees = DefaultSyncState->GetAngularVelocityDegrees_WorldSpace();
		bIsValid = true;
	}
	else
	{
		Location = FVector::ZeroVector;
		Orientation = FRotator::ZeroRotator;
		Velocity = FVector::ZeroVector;
		AngularVelocityDegrees = FVector::ZeroVector;
		bIsValid = false;
	}
}

FRigUnit_UAFMoverGetMovementMode_Execute()
{
	if (const FUAFMoverStepContext* Step = ResolveContext(Context))
	{
		MovementMode = Step->StartState->SyncState.MovementMode;
		bIsValid = true;
	}
	else
	{
		MovementMode = NAME_None;
		bIsValid = false;
	}
}

FRigUnit_UAFMoverGetGameplayTags_Execute()
{
	Tags.Reset();
	if (const FUAFMoverStepContext* Step = ResolveContext(Context))
	{
		const FMoverSyncState& SyncState = Step->StartState->SyncState;
		// The mode's tags require the mode object; the simulation host looks it up by name.
		// Without a host, modifier and layered move tags are still collected.
		const UBaseMovementMode* ActiveMode = nullptr;
		if (Step->Host)
		{
			ActiveMode = Step->Host->FindMovementModeByName(SyncState.MovementMode);
		}
		UE::Mover::CollectGameplayTagsFromSyncState(SyncState, ActiveMode, Tags);
		bIsValid = true;
	}
	else
	{
		bIsValid = false;
	}
}

FRigUnit_UAFMoverGetFloorResult_Execute()
{
	// The movement mode left the floor sweep result on the blackboard.
	const FUAFMoverStepContext* Step = ResolveContext(Context);
	const UMoverBlackboard* Blackboard = Step ? Step->SimContext->Simulation->GetBlackboard() : nullptr;
	if (Blackboard && Blackboard->TryGet(CommonBlackboard::LastFloorResult, FloorResult))
	{
		bIsValid = true;
	}
	else
	{
		FloorResult = FFloorCheckResult();
		bIsValid = false;
	}
}

FRigUnit_UAFMoverGetStepTrajectory_Execute()
{
	const FUAFMoverStepContext* Step = ResolveContext(Context);
	const FTransformTrajectory* Predicted = Step ? Step->GetPredictedTrajectory() : nullptr;
	if (Predicted)
	{
		Trajectory = *Predicted;
		bIsValid = true;
	}
	else
	{
		Trajectory.Samples.Reset();
		bIsValid = false;
	}
}

FRigUnit_UAFMoverGetMotionMatchingTrajectory_Execute()
{
	const FUAFMoverStepContext* Step = ResolveContext(Context);
	const FTransformTrajectory* Predicted = nullptr;
	if (Step)
	{
		FUAFMotionMatchingTrajectoryParams Params;
		Params.NumHistorySamples = NumHistorySamples;
		Params.HistoryStepSeconds = HistoryStepSeconds;
		Params.NumFutureSamples = NumFutureSamples;
		Params.FutureStepSeconds = FutureStepSeconds;
		Predicted = Step->GetPredictedTrajectoryForMotionMatching(Params);
	}
	if (Predicted)
	{
		Trajectory = *Predicted;
		bIsValid = true;
	}
	else
	{
		Trajectory.Samples.Reset();
		bIsValid = false;
	}
}

FRigUnit_UAFMoverSetStepPose_Execute()
{
	const FUAFMoverStepContext* Step = ResolveContext(Context);
	if (Step == nullptr || Step->OutPose == nullptr)
	{
		return;
	}

	if (Pose.IsRefPose())
	{
		Step->OutPose->bIsRefPose = true;
		if (Step->OutResult)
		{
			Step->OutResult->bPoseWritten = true;
		}
		return;
	}

	if (const FAnimNextGraphLODPose* GraphPose = Pose.GetImplChecked().GetLODPose())
	{
		Step->OutPose->LODPose = GraphPose->LODPose;
		Step->OutPose->bIsRefPose = false;
		if (Step->OutResult)
		{
			Step->OutResult->bPoseWritten = true;
		}
	}
}

FRigUnit_UAFMoverSetStepRootMotion_Execute()
{
	bRootMotionFound = false;

	const FUAFMoverStepContext* Step = ResolveContext(Context);
	if (Step == nullptr || Step->OutResult == nullptr || Pose.IsRefPose())
	{
		return;
	}

	// The sequence player writes the root motion delta as a transform attribute under the engine's root motion name,
	// which the pose conversion attaches to the root bone
	const FAnimNextGraphLODPose* GraphPose = Pose.GetImplChecked().GetLODPose();
	if (GraphPose == nullptr)
	{
		return;
	}
	const UE::Anim::FAttributeId RootMotionAttributeId(UE::Anim::IAnimRootMotionProvider::AttributeName, FCompactPoseBoneIndex(0));
	const FTransformAnimationAttribute* RootMotion = GraphPose->Attributes.Find<FTransformAnimationAttribute>(RootMotionAttributeId);
	if (RootMotion == nullptr)
	{
		return;
	}

	Step->OutResult->RootMotionDelta = RootMotion->Value;
	Step->OutResult->bRootMotionWritten = true;
	bRootMotionFound = true;
}

FRigUnit_UAFMoverSetStepRootMotionDelta_Execute()
{
	const FUAFMoverStepContext* Step = ResolveContext(Context);
	if (Step == nullptr || Step->OutResult == nullptr)
	{
		return;
	}
	Step->OutResult->RootMotionDelta = RootMotionDelta;
	Step->OutResult->bRootMotionWritten = true;
}

FRigUnit_UAFMoverSetMoveBlend_Execute()
{
	const FUAFMoverStepContext* Step = ResolveContext(Context);
	if (Step == nullptr || Step->OutResult == nullptr)
	{
		return;
	}
	Step->OutResult->BlendWeight = FMath::Clamp(Weight, 0.0f, 1.0f);
	Step->OutResult->bKeepBaseVerticalVelocity = bKeepBaseVerticalVelocity;
	Step->OutResult->bApplyRootMotionRotation = bApplyRootMotionRotation;
}

FRigUnit_UAFMoverGetBaseMove_Execute()
{
	// The base move is the stack merged over the mode move. The stack applies when it overrides; otherwise the mode move applies.
	const FUAFMoverStepContext* Step = ResolveContext(Context);
	const FProposedMove* Base = nullptr;
	if (Step)
	{
		const bool bStackOverrides = Step->StackMove
			&& (Step->StackMove->MixMode == EMoveMixMode::OverrideAll || Step->StackMove->MixMode == EMoveMixMode::OverrideAllExceptVerticalVelocity);
		Base = bStackOverrides ? Step->StackMove : (Step->ModeMove ? Step->ModeMove : Step->StackMove);
	}
	if (Base)
	{
		LinearVelocity = Base->LinearVelocity;
		AngularVelocityDegrees = Base->AngularVelocityDegrees;
		bIsValid = true;
	}
	else
	{
		LinearVelocity = FVector::ZeroVector;
		AngularVelocityDegrees = FVector::ZeroVector;
		bIsValid = false;
	}
}

FRigUnit_UAFMoverSetFinalMove_Execute()
{
	const FUAFMoverStepContext* Step = ResolveContext(Context);
	if (Step == nullptr || Step->OutResult == nullptr)
	{
		return;
	}
	Step->OutResult->FinalLinearVelocity = LinearVelocity;
	Step->OutResult->FinalAngularVelocityDegrees = AngularVelocityDegrees;
	Step->OutResult->bFinalMoveWritten = true;
}
