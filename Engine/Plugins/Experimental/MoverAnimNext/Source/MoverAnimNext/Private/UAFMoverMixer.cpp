// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFMoverMixer.h"

#include "HAL/IConsoleManager.h"
#include "MoveLibrary/MovementUtilsTypes.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulation.h"
#include "MoverSimulationTypes.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "UAFMoverGraphStep.h"
#include "UAFMoverLog.h"
#include "UAFMoverSimulationHost.h"
#include "UAFMoverTypes.h"

namespace UE::UAF::Mover
{
	static bool bLogFinalMix = false;
	static FAutoConsoleVariableRef CVarLogFinalMix(
		TEXT("UAFMover.Debug.LogFinalMix"),
		bLogFinalMix,
		TEXT("Logs, per step, the root motion the graph handed to the UAF mixer, the velocity it became, the base move and the blended result."));
}

void FUAFMoverMixer::FinalizeMoveMix(const FMoverFinalMixContext& Context, FProposedMove& InOutMove)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UAFMover_FinalizeMoveMix);

	UMoverSimulation* Simulation = Context.SimContext.Simulation.Get();
	const TSharedPtr<IUAFMoverSimulationHost> Host = Simulation ? UE::UAF::Mover::FindOrCreateHost(*Simulation) : nullptr;
	if (!Host)
	{
		return;
	}

	// A step's first substep starts a new frame or goes back in time (a resim of the same frame); later substeps advance.
	// The first substep's time step covers the whole step.
	const bool bIsStepStart = CachedFrame != Context.TimeStep.ServerFrame || Context.TimeStep.BaseSimTimeMs <= LastBaseSimTimeMs;
	LastBaseSimTimeMs = Context.TimeStep.BaseSimTimeMs;
	if (bIsStepStart)
	{
		CachedFrame = Context.TimeStep.ServerFrame;
		bHasContribution = false;
		bFinalMoveWritten = false;

		const FUAFMoverExtensionData* Data = Simulation->GetSimulationExtensionData().FindDataByType<FUAFMoverExtensionData>();
		if (!Data)
		{
			return;
		}

		// One contribution per step: with several graphs bound, the last one that wrote root motion or a final move wins
		const float StepSeconds = Context.TimeStep.StepMs * 0.001f;
		for (const FUAFMoverGraphBinding& Binding : Data->Graphs)
		{
			UE::UAF::Mover::FUAFMoverGraphStepRequest Request;
			Request.Simulation = Simulation;
			Request.Host = Host;
			Request.Binding = &Binding;
			Request.TimeStep = Context.TimeStep;
			Request.StartState = &Context.StartState;
			Request.SimContext = &Context.SimContext;
			Request.ModeMove = Context.ModeMove;
			Request.StackMove = Context.StackMove;
			Request.PredictionSteps = PredictionSteps;
			Request.PredictionSecondsPerStep = PredictionSecondsPerStep;

			const FUAFMoverGraphStepResult* Result = UE::UAF::Mover::RunGraphStepOnce(Request);
			if (!Result)
			{
				continue;
			}
			if (Result->bFinalMoveWritten)
			{
				bHasContribution = true;
				bFinalMoveWritten = true;
				LinearVelocity = Result->FinalLinearVelocity;
				AngularVelocityDegrees = Result->FinalAngularVelocityDegrees;
			}
			else if (Result->bRootMotionWritten && StepSeconds > UE_KINDA_SMALL_NUMBER)
			{
				// Root motion is in the visual (mesh) component's space; the move is in world space. Same conversion as
				// FLayeredMove_AnimRootMotion: ComponentTransform = PrimaryVisualComponentRelativeTransform * SimActorTransform.
				const FMoverDefaultSyncState* SyncState = Context.StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
				const FTransform SimActorTransform = SyncState ? FTransform(SyncState->GetOrientation_WorldSpace().Quaternion(), SyncState->GetLocation_WorldSpace()) : FTransform::Identity;
				const FTransform ComponentTransform = Host->GetVisualRelativeTransform() * SimActorTransform;

				const FTransform& LocalRootMotion = Result->RootMotionDelta;
				const FTransform ActorToComponent = SimActorTransform.GetRelativeTransform(ComponentTransform);
				const FTransform NewComponentToWorld = LocalRootMotion * ComponentTransform;
				const FTransform NewActorToWorld = ActorToComponent * NewComponentToWorld;
				const FVector DeltaWorldTranslation = NewActorToWorld.GetTranslation() - SimActorTransform.GetTranslation();
				const FQuat DeltaWorldRotation = ComponentTransform.GetRotation() * LocalRootMotion.GetRotation() * ComponentTransform.GetRotation().Inverse();

				bHasContribution = true;
				bFinalMoveWritten = false;
				BlendWeight = Result->BlendWeight;
				bKeepBaseVerticalVelocity = Result->bKeepBaseVerticalVelocity;
				bApplyRootMotionRotation = Result->bApplyRootMotionRotation;
				LinearVelocity = DeltaWorldTranslation / StepSeconds;
				AngularVelocityDegrees = FMath::RadiansToDegrees(DeltaWorldRotation.GetShortestArcWith(FQuat::Identity).ToRotationVector() / StepSeconds);

				UE_CLOGF(UE::UAF::Mover::bLogFinalMix, LogUAFMover, Log, "[%d%ls] root motion local %ls yaw %.2f -> world vel %ls (%.0f cm/s) ang %ls | base vel %ls (%.0f cm/s) ang %ls | actor yaw %.1f comp yaw %.1f | weight %.2f keepZ %d",
					Context.TimeStep.ServerFrame,
					Context.TimeStep.bIsResimulating ? TEXT(" resim") : TEXT(""),
					*LocalRootMotion.GetTranslation().ToString(),
					LocalRootMotion.GetRotation().Rotator().Yaw,
					*LinearVelocity.ToString(),
					LinearVelocity.Size(),
					*AngularVelocityDegrees.ToString(),
					*InOutMove.LinearVelocity.ToString(),
					InOutMove.LinearVelocity.Size(),
					*InOutMove.AngularVelocityDegrees.ToString(),
					SimActorTransform.Rotator().Yaw,
					ComponentTransform.Rotator().Yaw,
					BlendWeight,
					bKeepBaseVerticalVelocity ? 1 : 0);
			}
			else
			{
				UE_CLOGF(UE::UAF::Mover::bLogFinalMix, LogUAFMover, Log, "[%d%ls] graph '%ls' wrote no root motion (pose %d, final move %d); base vel %ls",
					Context.TimeStep.ServerFrame,
					Context.TimeStep.bIsResimulating ? TEXT(" resim") : TEXT(""),
					*Binding.GraphId.ToString(),
					Result->bPoseWritten ? 1 : 0,
					Result->bFinalMoveWritten ? 1 : 0,
					*InOutMove.LinearVelocity.ToString());
			}
		}
	}

	if (!bHasContribution)
	{
		return;
	}

	if (bFinalMoveWritten)
	{
		InOutMove.LinearVelocity = LinearVelocity;
		InOutMove.AngularVelocityDegrees = AngularVelocityDegrees;
		InOutMove.MixMode = EMoveMixMode::OverrideAll;
		return;
	}

	const FVector UpDir = Simulation->GetUpDirection();
	FVector Blended = FMath::Lerp(InOutMove.LinearVelocity, LinearVelocity, BlendWeight);
	if (bKeepBaseVerticalVelocity)
	{
		Blended = Blended - UpDir * FVector::DotProduct(Blended, UpDir) + UpDir * FVector::DotProduct(InOutMove.LinearVelocity, UpDir);
	}
	InOutMove.LinearVelocity = Blended;
	if (bApplyRootMotionRotation)
	{
		InOutMove.AngularVelocityDegrees = FMath::Lerp(InOutMove.AngularVelocityDegrees, AngularVelocityDegrees, BlendWeight);
	}
	InOutMove.MixMode = bKeepBaseVerticalVelocity ? EMoveMixMode::OverrideAllExceptVerticalVelocity : EMoveMixMode::OverrideAll;
}
