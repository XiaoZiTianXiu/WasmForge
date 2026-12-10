// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "MovementModeStateMachine.h"
#include "LayeredMoveBase.h"
#include "MovementModeTransition.h"
#include "MoverDeveloperSettings.h"
#include "MoverLog.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoverObjectInterface.h"
#include "MoverSimulation.h"
#include "MoverSimulationTypes.h"
#include "MoveLibrary/MovementMixer.h"
#include "MoveLibrary/MoverGameplayTagUtils.h"
#include "Templates/SubclassOf.h"


#include UE_INLINE_GENERATED_CPP_BY_NAME(MovementModeStateMachine)

namespace MoverComponentCVars
{
	static int32 SkipGenerateMoveIfOverridden = 1;
	FAutoConsoleVariableRef CVarSkipGenerateMoveIfOverridden(
		TEXT("mover.perf.SkipGenerateMoveIfOverridden"),
		SkipGenerateMoveIfOverridden,
		TEXT("If true and we have a layered move fully overriding movement, then we will skip calling OnGenerateMove on the active movement mode for better performance\n")
	);

} // end MoverComponentCVars

namespace UE::Mover::Private
{
	/**
	 * Some modes handle vertical movement themselves (e.g. falling) during animation root motion. For those, an override proposed by a
	 * root motion feature (a layered move or instanced modifier) keeps the mode's vertical velocity.
	 */
	template <typename FeatureType>
	void ExcludeVerticalFromAnimRootMotionOverride(const FeatureType& Feature, const FMoverSyncState& SyncState, const UBaseMovementMode* CurrentMode, FProposedMove& InOutMove)
	{
		if (InOutMove.MixMode == EMoveMixMode::OverrideAll
			&& Feature.HasGameplayTag(Mover_AnimRootMotion, /*bExactMatch*/ false)
			&& HasGameplayTagInSyncState(SyncState, CurrentMode, Mover_SkipVerticalAnimRootMotion, /*bExactMatch*/ false))
		{
			InOutMove.MixMode = EMoveMixMode::OverrideAllExceptVerticalVelocity;
		}
	}
}

UMovementModeStateMachine::UMovementModeStateMachine(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UMovementModeStateMachine::BeginDestroy()
{
	Uninit();

	Super::BeginDestroy();
}

void UMovementModeStateMachine::Uninit()
{
	ClearAllMovementModes(/*bUninitializing?*/true);
	ClearAllGlobalTransitions();

	QueuedModeTransition = nullptr;
	Simulation = nullptr;

	WorkingSubstepStartData = FMoverTickStartData();
	WorkingSimTickParams = FSimulationTickParams();
	WorkingSimTickEndData = nullptr;
}

void UMovementModeStateMachine::RegisterMovementMode(FName ModeName, TObjectPtr<UBaseMovementMode> Mode, bool bIsDefaultMode)
{
	// JAH TODO: add validation and warnings for overwriting modes
	// JAH TODO: add validation of Mode

	Modes.Add(ModeName, Mode);

	if (bIsDefaultMode)
	{
		//JAH TODO: add validation that we are only overriding the default null mode
		DefaultModeName = ModeName;
	}

	Mode->OnRegistered(ModeName, GetSimContext());
}


void UMovementModeStateMachine::RegisterMovementMode(FName ModeName, TSubclassOf<UBaseMovementMode> ModeType, bool bIsDefaultMode)
{
	
	RegisterMovementMode(ModeName, NewObject<UBaseMovementMode>(GetOuter(), ModeType), bIsDefaultMode);

}



void UMovementModeStateMachine::UnregisterMovementMode(FName ModeName)
{
	TObjectPtr<UBaseMovementMode> ModeToUnregister;

	if (Modes.RemoveAndCopyValue(ModeName, ModeToUnregister) && ModeToUnregister)
	{
		ModeToUnregister->OnUnregistered(GetSimContext());
	}
}

void UMovementModeStateMachine::ClearAllMovementModes(bool bUninitializing)
{
	if (!bUninitializing && Modes.Contains(CurrentModeName))
	{
		if (TObjectPtr<UBaseMovementMode> CurrentMode = Modes[CurrentModeName])
		{
			if (IsValid(CurrentMode))
			{
				FMoverEventContext MoverEventContext;
				MoverEventContext.EventTimeMs = CurrentBaseTimeStep.BaseSimTimeMs;
				MoverEventContext.ServerFrame = CurrentBaseTimeStep.ServerFrame;
				MoverEventContext.bIsDuringResimulation = false;
				MoverEventContext.bIsCausedByRollback = false;

				CurrentMode->Deactivate(MoverEventContext, NAME_None, GetSimContext());
			}
		}
	}

	for (TPair<FName, TObjectPtr<UBaseMovementMode>>& Element : Modes)
	{
		if (IsValid(Element.Value))
		{
			Element.Value->OnUnregistered(GetSimContext());
		}
	}

	Modes.Empty();
	
	if (!bUninitializing)
	{
		ConstructDefaultModes();	// Note that we're resetting to our defaults so we keep the null movement mode
	}
}

void UMovementModeStateMachine::SetDefaultMode(FName NewDefaultModeName)
{
	check(Modes.Contains(NewDefaultModeName));

	DefaultModeName = NewDefaultModeName;
}

void UMovementModeStateMachine::RegisterGlobalTransition(TObjectPtr<UBaseMovementModeTransition> Transition)
{
	GlobalTransitions.Add(Transition);

	Transition->OnRegistered();
}

void UMovementModeStateMachine::UnregisterGlobalTransition(TObjectPtr<UBaseMovementModeTransition> Transition)
{
	Transition->OnUnregistered();

	GlobalTransitions.Remove(Transition);
}

void UMovementModeStateMachine::ClearAllGlobalTransitions()
{
	for (TObjectPtr<UBaseMovementModeTransition>& Transition : GlobalTransitions)
	{
		if (IsValid(Transition))
		{
			Transition->OnUnregistered();
		}
	}

	GlobalTransitions.Empty();
}

void UMovementModeStateMachine::SetSimulation(UMoverSimulation& InSimulation)
{
	Simulation = &InSimulation;
}

void UMovementModeStateMachine::QueueNextMode(FName DesiredNextModeName, bool bShouldReenter)
{
	QueueNextModeInternal(DesiredNextModeName, bShouldReenter, /*bIsFromRollback*/ false);
}

void UMovementModeStateMachine::QueueNextModeInternal(FName DesiredNextModeName, bool bShouldReenter, bool bIsFromRollback)
{
	if (DesiredNextModeName != NAME_None)
	{ 
		const FName NextModeName          = QueuedModeTransition->GetNextModeName();
		const bool bShouldNextModeReenter = QueuedModeTransition->ShouldReenter();

		if ((NextModeName != NAME_None) &&
		    (NextModeName != DesiredNextModeName || bShouldReenter != bShouldNextModeReenter))
		{
			UE_LOGF(LogMover, Log, "%ls Overwriting of queued mode change (%ls, reenter: %i) with (%ls, reenter: %i)", *GetNameSafe(GetSimulationOwner()), *NextModeName.ToString(), bShouldNextModeReenter, *DesiredNextModeName.ToString(), bShouldReenter);
		}

		if (Modes.Contains(DesiredNextModeName))
		{
			QueuedModeTransition->SetNextMode(DesiredNextModeName, bShouldReenter, bIsFromRollback);
		}
		else
		{
			UE_LOGF(LogMover, Warning, "Attempted to queue an unregistered movement mode: %ls on owner %ls", *DesiredNextModeName.ToString(), *GetNameSafe(GetSimulationOwner()));
		}
	}
	else
	{
		ClearQueuedMode();
	}
}


void UMovementModeStateMachine::SetModeImmediately(FName DesiredModeName, bool bShouldReenter)
{
	SetModeImmediatelyInternal(DesiredModeName, bShouldReenter, /*bIsFromRollback*/ false);
}


void UMovementModeStateMachine::SetModeImmediatelyInternal(FName DesiredModeName, bool bShouldReenter, bool bIsFromRollback)
{
	QueueNextModeInternal(DesiredModeName, bShouldReenter, bIsFromRollback);
	AdvanceToNextMode();
}


void UMovementModeStateMachine::ClearQueuedMode()
{
	QueuedModeTransition->Clear();
}


void UMovementModeStateMachine::OnSimulationTick(UMoverBlackboard* SimBlackboard, const FMoverSimContext& SimContext, const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep, FMoverTickEndData& OutputState)
{
	//GEngine->AddOnScreenDebugMessage(-1, -0.1f, FColor::White, FString::Printf(TEXT("Mode Tick: %s  Queued: %s"), *CurrentModeName.ToString(), *NextModeName.ToString()));
	FMoverTimeStep SubTimeStep = TimeStep;
	CurrentBaseTimeStep = TimeStep;

	WorkingSimTickEndData = &OutputState;
	ON_SCOPE_EXIT { WorkingSimTickEndData = nullptr; };

	// Use the simulation's mixer. Without a simulation, use a default mixer that only lives for this call.
	TOptional<FMovementMixer> FallbackMovementMixer;
	FMovementMixer& MovementMixer = SimContext.Simulation ? SimContext.Simulation->GetMovementMixer() : FallbackMovementMixer.Emplace();

	WorkingSubstepStartData = StartState;
	bool bIsWorkingStartStateReady = true;	// this flag is used to avoid unneeded data copying after substeps

	// Drain GT-staged queues from the simulation into the state machine.
	// After this, the state machine works on its own internal queues.
	if (SimContext.Simulation)
	{
		QueueInstantMovementEffects(SimContext.Simulation->ConsumeQueuedInstantMovementEffects());

		QueueLayeredMoves(SimContext.Simulation->ConsumeQueuedLayeredMoves());

		TArray<TSharedPtr<FLayeredMoveInstance>> QueuedMoveInstances = SimContext.Simulation->ConsumeQueuedLayeredMoveInstances();
		// Instanced modifier requests are game thread intake, not rewindable state: leave them queued while resimulating past
		// frames, for the next tick of a new frame to take, as ChaosMover does. Applied requests aren't replayed by rollback, by
		// design; see the intake notes in MoverSimulation.h. Also leave them on a zero-length tick, which runs no
		// substep to apply them: drained, they would wait here and could be applied by a following resimulated tick.
		TArray<TSharedPtr<FMovementModifierInstance>> DrainedInstancedModifiers;
		if (!TimeStep.bIsResimulating && TimeStep.StepMs > 0.0f)
		{
			TArray<TPair<FGameplayTag, bool>> DrainedTagCancellations;
			DrainedInstancedModifiers = SimContext.Simulation->ConsumeQueuedInstancedMovementModifiers(DrainedTagCancellations);
			QueuedInstancedModifierTagCancellations.Append(MoveTemp(DrainedTagCancellations));
			QueuedInstancedModifierCancellations.Append(SimContext.Simulation->ConsumeQueuedInstancedModifierCancellations());
		}

		// The game thread stages a registration before queuing an activation that uses it, and this may run concurrently with
		// the game thread. Applying staged registrations after draining the queues guarantees every drained activation's logic is in.
		SimContext.Simulation->ProcessPendingRegistrations();

		SimContext.Simulation->ReadRegisteredModifierLogicObjects([this, &DrainedInstancedModifiers](const TArray<TObjectPtr<UMovementModifierLogic>>& RegisteredLogic)
			{
				for (TSharedPtr<FMovementModifierInstance>& Modifier : DrainedInstancedModifiers)
				{
					// Modifiers are queued by logic class, so bind them to this simulation's registered logic. Modifiers whose
					// logic isn't registered are dropped; ResolveMissingLogicObjects logs a warning.
					if (Modifier.IsValid() && Modifier->ResolveMissingLogicObjects(RegisteredLogic))
					{
						QueuedInstancedModifiers.Add(Modifier);
					}
				}
			});

		SimContext.Simulation->ReadRegisteredMoveLogicObjects([this, &QueuedMoveInstances](const TArray<TObjectPtr<ULayeredMoveLogic>>& RegisteredMoves)
			{
				for (TSharedPtr<FLayeredMoveInstance>& MoveInstance : QueuedMoveInstances)
				{
					// Moves are queued by logic class, so bind them to this simulation's registered logic. Moves whose logic
					// isn't registered are dropped; ResolveMissingLogicObjects logs a warning.
					if (MoveInstance.IsValid() && MoveInstance->ResolveMissingLogicObjects(RegisteredMoves))
					{
						QueueActiveLayeredMove(MoveInstance);
					}
				}
			});
	}

	if (!QueuedModeTransition->IsSet())
	{
		QueueNextMode(WorkingSubstepStartData.SyncState.MovementMode);
	}

	AdvanceToNextMode();

	int SubStepCount = 0;
	const int32 MaxConsecutiveFullRefundedSubsteps = GetDefault<UMoverDeveloperSettings>()->MaxTimesToRefundSubstep;
	int32 NumConsecutiveFullRefundedSubsteps = 0;

	// A substep whose time was fully refunded (e.g. by a transition) is re-run from the same sim time, as if it never happened.
	// Layered moves already started in it, like a single-tick move, would test as finished at that same time, so their removal
	// is deferred to the next substep that starts later. Otherwise their contribution to this frame would be lost.
	bool bRemoveFinishedLayeredMoves = true;

	float TotalUsedMs = 0.0f;
	while (TotalUsedMs < TimeStep.StepMs)
	{
		if (!bIsWorkingStartStateReady)
		{
			WorkingSubstepStartData.SyncState = OutputState.SyncState;
			WorkingSubstepStartData.AuxState = OutputState.AuxState;
			bIsWorkingStartStateReady = true;
		}

		WorkingSubstepStartData.SyncState.MovementMode = CurrentModeName;

		FMoverDefaultSyncState* OutputSyncState = &OutputState.SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
		OutputState.SyncState.MovementMode = CurrentModeName;

		OutputState.MovementEndState.ResetToDefaults();

		SubTimeStep.StepMs = TimeStep.StepMs - TotalUsedMs;		// TODO: convert this to an overridable function that can support MaxStepTime, MaxIterations, etc.

		// Process any cancellation requests first, so we can catch any queued features before they're activated
		FlushTagCancellationsToSyncState(WorkingSubstepStartData.SyncState);

		// Transfer any queued moves into the starting state. They'll be started during the move generation.
		FlushQueuedMovesToGroup(TimeStep, WorkingSubstepStartData.SyncState.LayeredMoves);
		OutputState.SyncState.LayeredMoves = WorkingSubstepStartData.SyncState.LayeredMoves;
		
		ActivateQueuedMoves(WorkingSubstepStartData.SyncState.LayeredMoveInstances);
		if (SimContext.Simulation)
		{
			SimContext.Simulation->ReadRegisteredMoveLogicObjects([this](const TArray<TObjectPtr<ULayeredMoveLogic>>& RegisteredMoves)
				{
					WorkingSubstepStartData.SyncState.LayeredMoveInstances.ResolveMissingLogicObjects(RegisteredMoves);
				});
		}
		OutputState.SyncState.LayeredMoveInstances = WorkingSubstepStartData.SyncState.LayeredMoveInstances;

		FlushQueuedModifiersToGroup(WorkingSubstepStartData.SyncState.MovementModifiers);
		OutputState.SyncState.MovementModifiers = WorkingSubstepStartData.SyncState.MovementModifiers;

		// Bind logic to active instanced modifiers that lack it (received through replication) and drop those whose logic
		// isn't registered, for the same reason as the layered move instances above.
		FMovementModifierInstanceGroup& WorkingInstancedModifiers = WorkingSubstepStartData.SyncState.InstancedMovementModifiers;
		if (SimContext.Simulation)
		{
			SimContext.Simulation->ReadRegisteredModifierLogicObjects([&WorkingInstancedModifiers](const TArray<TObjectPtr<UMovementModifierLogic>>& RegisteredLogic)
				{
					WorkingInstancedModifiers.ResolveMissingLogicObjects(RegisteredLogic);
				});
		}

		// The output groups are seeded explicitly rather than copied wholesale, so without the mirror the active list would be
		// dropped between substeps.
		OutputState.SyncState.InstancedMovementModifiers = WorkingInstancedModifiers;
		FMovementModifierInstanceGroup& CurrentInstancedModifiers = OutputState.SyncState.InstancedMovementModifiers;

		// Cancel, retire and start instanced modifiers on the output state, so the callbacks see it current, and the starting state
		// as it was at the start of the substep. Cancel and retire before starting new ones, so a modifier started this substep is
		// never immediately eligible for the finished check against its own start time.
		// Each queue is moved out before its callbacks run, so nothing the callbacks do can change the array being iterated.
		const TArray<FMoverInstanceHandle> CancellationsToApply = MoveTemp(QueuedInstancedModifierCancellations);
		QueuedInstancedModifierCancellations.Reset();
		if (!CancellationsToApply.IsEmpty())
		{
			// A cancellation can be drained in the same tick as the activation it targets: the game thread cancels after the activation
			// left its intake queue but before the cancellations were drained. Dropping the pending activation here keeps it from
			// starting; otherwise the cancellation would find nothing active and be discarded.
			QueuedInstancedModifiers.RemoveAll([&CancellationsToApply](const TSharedPtr<FMovementModifierInstance>& Modifier)
				{
					return Modifier.IsValid() && CancellationsToApply.Contains(Modifier->GetHandle());
				});
			CurrentInstancedModifiers.CancelModifiers(CancellationsToApply, SimContext, SubTimeStep, WorkingSubstepStartData, OutputState.SyncState, OutputState.AuxState);
		}
		// Active modifiers only: matching activations queued before the request were dropped when it was made, and those pending here
		// were queued after it, so a feature can be cancelled and replaced in one go.
		const TArray<TPair<FGameplayTag, bool>> TagCancellationsToApply = MoveTemp(QueuedInstancedModifierTagCancellations);
		QueuedInstancedModifierTagCancellations.Reset();
		for (const TPair<FGameplayTag, bool>& TagCancellation : TagCancellationsToApply)
		{
			CurrentInstancedModifiers.CancelModifiersWithTag(TagCancellation.Key, TagCancellation.Value, SimContext, SubTimeStep, WorkingSubstepStartData, OutputState.SyncState, OutputState.AuxState);
		}
		// Like finished layered moves, finished modifiers are kept through a fully refunded substep's re-run: one started in it, like
		// a zero-duration modifier, would test as finished against its own start time and lose its effect for this frame.
		// Cancellations above are explicit, so they still apply.
		if (bRemoveFinishedLayeredMoves)
		{
			CurrentInstancedModifiers.DeactivateFinishedModifiers(SimContext, SubTimeStep, WorkingSubstepStartData, OutputState.SyncState, OutputState.AuxState);
		}

		const TArray<TSharedPtr<FMovementModifierInstance>> ModifiersToActivate = MoveTemp(QueuedInstancedModifiers);
		QueuedInstancedModifiers.Reset();
		CurrentInstancedModifiers.ActivateModifiers(ModifiersToActivate, SimContext, SubTimeStep, WorkingSubstepStartData, OutputState.SyncState, OutputState.AuxState);

		const FInstancedMovementModifierPreMovementParams InstancedPreMovementParams{ SimContext, SubTimeStep, WorkingSubstepStartData, OutputState.SyncState, OutputState.AuxState };
		CurrentInstancedModifiers.OnPreMovement(InstancedPreMovementParams);

		// Copy the result back to the working start state, so the movement mode, transitions and tag queries on the start state see
		// this substep's set: a modifier takes effect on the substep it starts, and stops taking effect on the substep it ends. The
		// copy clones each activation, carrying over data the callbacks above wrote.
		WorkingInstancedModifiers = CurrentInstancedModifiers;
		
		FApplyInstantMovementEffectParams EffectParams{
			SimContext,
			WorkingSubstepStartData,
			SubTimeStep,
			OutputState.SyncState
		};
		
		// Take effects the instanced modifier callbacks above queued (e.g. a finish velocity), so they apply before any move is generated
		// from the starting state. Otherwise a modifier proposing from it would see the state those effects are about to replace.
		if (SimContext.Simulation)
		{
			QueueInstantMovementEffects(SimContext.Simulation->ConsumeQueuedInstantMovementEffects());
		}

		bool bModeSetFromInstantEffect = false;
		// Apply any instant effects that were queued up between ticks, or by the instanced modifier callbacks above
		if (ApplyInstantEffects(EffectParams))
		{
			bModeSetFromInstantEffect = UpdateWorkingStateFromSyncState(OutputState.SyncState);
		}

		FMovementModifierGroup& CurrentModifiers = OutputState.SyncState.MovementModifiers;
		FlushModifierCancellationsToGroup(CurrentModifiers);
		TArray<TSharedPtr<FMovementModifierBase>> ActiveModifiers = CurrentModifiers.GenerateActiveModifiers(SimContext, SubTimeStep, WorkingSubstepStartData.SyncState, WorkingSubstepStartData.AuxState, /* bRemoveFinishedModifiers = */ bRemoveFinishedLayeredMoves);

		// Built once per substep rather than per modifier, since every modifier receives the same values.
		FMovementModifierPreMovementParams PreMovementParams;
		PreMovementParams.SimContext = SimContext;
		PreMovementParams.TimeStep = SubTimeStep;

		for (TSharedPtr<FMovementModifierBase> Modifier : ActiveModifiers)
		{
			Modifier->OnPreMovement(PreMovementParams);
		}

		
		FLayeredMoveGroup& CurrentLayeredMoves = OutputState.SyncState.LayeredMoves;
		FLayeredMoveInstanceGroup& CurrentActiveLayeredMoves = OutputState.SyncState.LayeredMoveInstances;

		// Gather any layered move contributions
		FProposedMove CombinedLayeredMove;
		CombinedLayeredMove.MixMode = EMoveMixMode::AdditiveVelocity;
		bool bHasLayeredMoveContributions = false;
		MovementMixer.ResetMixerState();
		
		TArray<TSharedPtr<FLayeredMoveBase>> ActiveMoves = CurrentLayeredMoves.GenerateActiveMoves(SimContext, SubTimeStep, SimBlackboard, bRemoveFinishedLayeredMoves);
		CurrentActiveLayeredMoves.FlushMoveArrays(SubTimeStep, SimBlackboard, /* bIsAsync = */ false, bRemoveFinishedLayeredMoves);
		bHasLayeredMoveContributions = CurrentActiveLayeredMoves.GenerateMixedMove(WorkingSubstepStartData, SubTimeStep, MovementMixer, SimBlackboard, CombinedLayeredMove);

		// As for the legacy moves below, instanced moves don't propose their preferred mode again when re-running a fully refunded
		// substep: it was already applied when the substep first ran, and re-applying it could undo the transition that refunded it.
		if (!bRemoveFinishedLayeredMoves)
		{
			CombinedLayeredMove.PreferredMode = NAME_None;
		}

		// Tick and accumulate all active moves
		// Gather all proposed moves and distill this into a cumulative movement report. May include separate additive vs override moves.
		// TODO: may want to sort by priority or other factors
		FLayeredMoveGenerateMoveParams GenerateMoveParams{ SimContext, WorkingSubstepStartData, SubTimeStep, SimBlackboard };
		for (TSharedPtr<FLayeredMoveBase>& ActiveMove : ActiveMoves)
		{
			FProposedMove MoveStep;
			MoveStep.MixMode = ActiveMove->MixMode;	// Initialize using the move's mixmode, but allow it to be changed in GenerateMove

			if (ActiveMove->GenerateMove(GenerateMoveParams, MoveStep))
			{
				// If this active move is already past it's first tick we don't need to set the preferred mode again.
				// Nor when re-running a fully refunded substep: it was already proposed at this time, and whatever refunded the
				// substep (e.g. a transition) may have left that mode on purpose.
				if (ActiveMove->StartSimTimeMs < SubTimeStep.BaseSimTimeMs || !bRemoveFinishedLayeredMoves)
				{
					MoveStep.PreferredMode = NAME_None;
				}

				UE::Mover::Private::ExcludeVerticalFromAnimRootMotionOverride(*ActiveMove, WorkingSubstepStartData.SyncState, FindMovementMode(WorkingSubstepStartData.SyncState.MovementMode), MoveStep);
				
				bHasLayeredMoveContributions = true;
				MovementMixer.MixLayeredMove(*ActiveMove, MoveStep, CombinedLayeredMove);
			}
		}

		// Instanced modifiers that propose moves join the layered moves in the stack that is mixed with the mode's move.
		const FInstancedMovementModifierGenerateMoveParams ModifierGenerateMoveParams{ SimContext, SubTimeStep, WorkingSubstepStartData };
		for (const TSharedPtr<FMovementModifierInstance>& Modifier : CurrentInstancedModifiers.GetActiveModifiers())
		{
			FProposedMove MoveStep;
			uint8 Priority = 0;
			if (Modifier.IsValid() && Modifier->GenerateMove(ModifierGenerateMoveParams, MoveStep, Priority))
			{
				// Like the layered moves above, no preferred mode when re-running a fully refunded substep.
				if (!bRemoveFinishedLayeredMoves)
				{
					MoveStep.PreferredMode = NAME_None;
				}

				UE::Mover::Private::ExcludeVerticalFromAnimRootMotionOverride(*Modifier, WorkingSubstepStartData.SyncState, FindMovementMode(WorkingSubstepStartData.SyncState.MovementMode), MoveStep);

				bHasLayeredMoveContributions = true;
				MovementMixer.MixPrioritizedMove(MoveStep, Priority, Modifier->GetData()->StartSimTimeMs, CombinedLayeredMove);
			}
		}

		// Flush instant effects queued during this substep from the simulation into the state machine.
		if (SimContext.Simulation)
		{
			QueueInstantMovementEffects(SimContext.Simulation->ConsumeQueuedInstantMovementEffects());
		}
		
		// Apply any instant effects that were queued from various movement effects - Modifiers, layered moves, etc.
		if (ApplyInstantEffects(EffectParams))
		{
			bModeSetFromInstantEffect = UpdateWorkingStateFromSyncState(OutputState.SyncState);
		}
		
		if (bHasLayeredMoveContributions && !CombinedLayeredMove.PreferredMode.IsNone() && !bModeSetFromInstantEffect)
		{
			SetModeImmediately(CombinedLayeredMove.PreferredMode);
			OutputState.SyncState.MovementMode = CurrentModeName;
		}

		// Merge proposed movement from the current mode with movement from layered moves
		if (!CurrentModeName.IsNone() && Modes.Contains(CurrentModeName))
		{
			UBaseMovementMode* CurrentMode = Modes[CurrentModeName];
			FProposedMove CombinedMove;
			bool bHasModeMoveContribution = false;

			if (!MoverComponentCVars::SkipGenerateMoveIfOverridden ||
				!(bHasLayeredMoveContributions && CombinedLayeredMove.MixMode == EMoveMixMode::OverrideAll))
			{
				QUICK_SCOPE_CYCLE_COUNTER(STAT_GenerateMoveFromMode);
				CurrentMode->GenerateMove(SimContext, WorkingSubstepStartData, SubTimeStep, OUT CombinedMove);

				bHasModeMoveContribution = true;
			}
			// Keep a copy of the mode's own move before the layered moves are mixed into it. The final mix below
			// receives it.
			const FProposedMove ModeMove = CombinedMove;

			if (bHasModeMoveContribution && bHasLayeredMoveContributions)
			{
				const FVector UpDir = SimContext.Simulation ? SimContext.Simulation->GetUpDirection() : FVector::UpVector;
				MovementMixer.MixProposedMoves(CombinedLayeredMove, UpDir, CombinedMove);
			}
			else if (bHasLayeredMoveContributions && !bHasModeMoveContribution)
			{
				CombinedMove = CombinedLayeredMove;
			}

			// Apply any layered move finish velocity settings
			if (CurrentLayeredMoves.bApplyResidualVelocity)
			{
				CombinedMove.LinearVelocity = CurrentLayeredMoves.ResidualVelocity;
			}
			if (CurrentLayeredMoves.ResidualClamping >= 0.0f)
			{
				CombinedMove.LinearVelocity = CombinedMove.LinearVelocity.GetClampedToMaxSize(CurrentLayeredMoves.ResidualClamping);
			}
			CurrentLayeredMoves.ResetResidualVelocity();

			{
				const FMoverFinalMixContext FinalMixContext{
					WorkingSubstepStartData,
					SubTimeStep,
					SimContext,
					bHasModeMoveContribution ? &ModeMove : nullptr,
					bHasLayeredMoveContributions ? &CombinedLayeredMove : nullptr };
				MovementMixer.FinalizeMoveMix(FinalMixContext, CombinedMove);
			}

			// Execute the combined proposed move
			{
				WorkingSimTickParams.SimContext = SimContext;
				WorkingSimTickParams.StartState = WorkingSubstepStartData;
				WorkingSimTickParams.SimBlackboard = SimBlackboard;
				WorkingSimTickParams.TimeStep = SubTimeStep;
				WorkingSimTickParams.ProposedMove = CombinedMove;

				// Check for any transitions, first those registered with the current movement mode, then global ones that could occur from any mode
				FTransitionEvalResult EvalResult = FTransitionEvalResult::NoTransition;
				TObjectPtr<UBaseMovementModeTransition> TransitionToTrigger;

				for (UBaseMovementModeTransition* Transition : CurrentMode->Transitions)
				{
					if (IsValid(Transition) && ((SubStepCount == 0) || !Transition->bFirstSubStepOnly))
					{
						EvalResult = Transition->Evaluate(WorkingSimTickParams);

						if (!EvalResult.NextMode.IsNone())
						{
							if (EvalResult.NextMode != CurrentModeName || Transition->bAllowModeReentry)
							{
								TransitionToTrigger = Transition;
								break;
							}
						}
					}
				}

				if (TransitionToTrigger == nullptr)
				{
					for (UBaseMovementModeTransition* Transition : GlobalTransitions)
					{
						if (IsValid(Transition))
						{
							EvalResult = Transition->Evaluate(WorkingSimTickParams);

							if (!EvalResult.NextMode.IsNone())
							{
								if (EvalResult.NextMode != CurrentModeName || Transition->bAllowModeReentry)
								{
									TransitionToTrigger = Transition;
									break;
								}
							}
						}
					}
				}

				if (TransitionToTrigger && !EvalResult.NextMode.IsNone())
				{
					OutputState.MovementEndState.NextModeName = EvalResult.NextMode;
					OutputState.MovementEndState.RemainingMs = WorkingSimTickParams.TimeStep.StepMs; 	// Pass all remaining time to next mode
					TransitionToTrigger->Trigger(WorkingSimTickParams);
				}
				else
				{
					CurrentMode->SimulationTick(WorkingSimTickParams, OutputState);
				}

				OutputState.MovementEndState.RemainingMs = FMath::Clamp(OutputState.MovementEndState.RemainingMs, 0.0f, SubTimeStep.StepMs);
			}

			// If nothing else is trying to change the mode, follow the active mode's recommendation (if any)
			if (!QueuedModeTransition->IsSet())
			{
				QueueNextMode(OutputState.MovementEndState.NextModeName);
			}

			// Check if all of the time for this Substep was refunded
			if (FMath::IsNearlyEqual(SubTimeStep.StepMs, OutputState.MovementEndState.RemainingMs, UE_KINDA_SMALL_NUMBER))
			{
				NumConsecutiveFullRefundedSubsteps++;
				// if we've done this sub step a lot before go ahead and just advance time to avoid freezing editor
				if (NumConsecutiveFullRefundedSubsteps >= MaxConsecutiveFullRefundedSubsteps)
				{
					UE_LOGF(LogMover, Warning, "Movement mode %ls and %ls on %ls are stuck giving time back to each other. Overriding to advance to next substep.", *CurrentModeName.ToString(), *OutputState.MovementEndState.NextModeName.ToString(), *GetNameSafe(SimContext.SimulationOwner));
					TotalUsedMs += SubTimeStep.StepMs;
				}
			}
			else
			{
				NumConsecutiveFullRefundedSubsteps = 0;
			}

			//GEngine->AddOnScreenDebugMessage(-1, -0.1f, FColor::White, FString::Printf(TEXT("NextModeName: %s  Queued: %s"), *Output.MovementEndState.NextModeName.ToString(), *NextModeName.ToString()));
		}

		// Flush any instant effects queued during the substep loop from the simulation into the state machine.
		if (SimContext.Simulation)
		{
			QueueInstantMovementEffects(SimContext.Simulation->ConsumeQueuedInstantMovementEffects());
		}
	
		if (HasAnyInstantEffectsQueued())
		{
			FApplyInstantMovementEffectParams EndSubStepEffectParams{
				SimContext,
				WorkingSubstepStartData,
				SubTimeStep,
				OutputState.SyncState
			};
	
			// Apply any instant effects that were queued up during this tick and didn't get handled in a substep
			if (ApplyInstantEffects(EndSubStepEffectParams))
			{
				if (CurrentModeName != OutputState.SyncState.MovementMode)
				{
					SetModeImmediately(OutputState.SyncState.MovementMode);
				}
			}
		}

		const float RemainingMs = FMath::Clamp(OutputState.MovementEndState.RemainingMs, 0.0f, SubTimeStep.StepMs);
		const float SubstepUsedMs = (SubTimeStep.StepMs - RemainingMs);
		CurrentBaseTimeStep.BaseSimTimeMs = SubTimeStep.BaseSimTimeMs + SubstepUsedMs;
		TotalUsedMs += SubstepUsedMs;

		// Switch modes if necessary (note that this will allow exit/enter on the same state)
		AdvanceToNextMode();
		OutputState.SyncState.MovementMode = CurrentModeName;

		FMovementModifierPostMovementParams PostMovementParams{ SimContext, SubTimeStep, OutputState.SyncState, OutputState.AuxState };

		for (TSharedPtr<FMovementModifierBase> Modifier : ActiveModifiers)
		{
			Modifier->OnPostMovement(PostMovementParams);
		}

		const FInstancedMovementModifierPostMovementParams InstancedPostMovementParams{ SimContext, SubTimeStep, WorkingSubstepStartData, OutputState.SyncState, OutputState.AuxState };
		OutputState.SyncState.InstancedMovementModifiers.OnPostMovement(InstancedPostMovementParams);
		
		SubTimeStep.BaseSimTimeMs += SubstepUsedMs;
		SubTimeStep.StepMs = RemainingMs;

		bRemoveFinishedLayeredMoves = (SubstepUsedMs > 0.0f);

		bIsWorkingStartStateReady = false;
		++SubStepCount;
	}

	// Take the effects the last substep's post-movement callbacks queued, so they wait for the next tick in this queue, which is rolled
	// back, rather than the simulation's, which isn't: a resimulation would apply them too early and its callbacks would queue them again.
	if (SimContext.Simulation)
	{
		QueueInstantMovementEffects(SimContext.Simulation->ConsumeQueuedInstantMovementEffects());
	}
}

void UMovementModeStateMachine::OnSimulationPreRollback(const FMoverSyncState* InvalidSyncState, const FMoverSyncState* SyncState, const FMoverAuxStateContext* InvalidAuxState, const FMoverAuxStateContext* AuxState, const FMoverTimeStep& NewBaseTimeStep)
{
	CurrentBaseTimeStep = NewBaseTimeStep;
	RollbackModifiers(InvalidSyncState, SyncState, InvalidAuxState, AuxState, NewBaseTimeStep);
}

void UMovementModeStateMachine::OnSimulationRollback(const FMoverSyncState* SyncState, const FMoverAuxStateContext* AuxState, const FMoverTimeStep& NewBaseTimeStep)
{
	ClearQueuedMode();

	if (CurrentModeName != SyncState->MovementMode)
	{
		SetModeImmediatelyInternal(SyncState->MovementMode, /*bShouldReenter*/ false, /*bIsFromRollback*/ true);
	}

	RollBackQueuedLayeredMoves(NewBaseTimeStep);

	{
		UE::TRWScopeLock QueueLock(LayeredMoveQueueLock, SLT_Write);
		QueuedLayeredMoveInstances.Empty();
	}
	
	RollBackQueuedInstantMovementEffects(NewBaseTimeStep);

	{
		UE::TRWScopeLock QueueLock(ModifiersQueueLock, SLT_Write);
		QueuedMovementModifiers.Empty();
	}
}

void UMovementModeStateMachine::RollBackQueuedInstantMovementEffects(const FMoverTimeStep& NewBaseTimeStep)
{
	UE::TRWScopeLock QueueLock(InstantEffectsQueueLock, SLT_Write);

	for (int EffectIndex = 0; EffectIndex < QueuedInstantEffects.Num();)
	{
		const FScheduledInstantMovementEffect& QueuedEffect = QueuedInstantEffects[EffectIndex];
		// We roll back all effects which were issued on or after NewBaseTimeStep
		if (QueuedEffect.SchedulingInfo.ShouldRollBackAtTimeStep(NewBaseTimeStep))
		{
			QueuedInstantEffects.RemoveAt(EffectIndex);
		}
		else
		{
			EffectIndex++;
		}
	}
}

void UMovementModeStateMachine::RollBackQueuedLayeredMoves(const FMoverTimeStep& NewBaseTimeStep)
{
	UE::TRWScopeLock QueueLock(LayeredMoveQueueLock, SLT_Write);
	
	for (int MoveIndex = 0; MoveIndex < QueuedLayeredMoves.Num();)
	{
		const FScheduledLayeredMove& QueuedMove = QueuedLayeredMoves[MoveIndex];
		// We roll back all moves which were issued on or after NewBaseTimeStep
		if (QueuedMove.SchedulingInfo.ShouldRollBackAtTimeStep(NewBaseTimeStep))
		{
			QueuedLayeredMoves.RemoveAt(MoveIndex);
		}
		else
		{
			MoveIndex++;
		}
	}
}

const UBaseMovementMode* UMovementModeStateMachine::GetCurrentMode() const
{
	if (CurrentModeName != NAME_None && Modes.Contains(CurrentModeName))
	{
		return Modes[CurrentModeName];
	}

	return nullptr;
}

FName UMovementModeStateMachine::GetQueuedModeName() const
{
	if (QueuedModeTransition)
	{
		return QueuedModeTransition->GetNextModeName();
	}

	return NAME_None;
}

const UBaseMovementMode* UMovementModeStateMachine::FindMovementMode(FName ModeName) const
{
	if (ModeName != NAME_None && Modes.Contains(ModeName))
	{
		return Modes[ModeName];
	}

	return nullptr;
}

void UMovementModeStateMachine::QueueInstantMovementEffect(const FScheduledInstantMovementEffect& ScheduledInstantMovementEffect)
{
	UE::TRWScopeLock QueueLock(InstantEffectsQueueLock, SLT_Write);
	QueuedInstantEffects.Add(ScheduledInstantMovementEffect);
}

void UMovementModeStateMachine::QueueInstantMovementEffects(const TArray<FScheduledInstantMovementEffect>& ScheduledInstantMovementEffects)
{
	UE::TRWScopeLock QueueLock(InstantEffectsQueueLock, SLT_Write);
	for (const FScheduledInstantMovementEffect& ScheduledInstantMovementEffect : ScheduledInstantMovementEffects)
	{
		QueuedInstantEffects.Add(ScheduledInstantMovementEffect);
	}
}

void UMovementModeStateMachine::QueueInstantMovementEffect_Internal(const FScheduledInstantMovementEffect& ScheduledInstantMovementEffect)
{
	ensure(!IsInGameThread());
	QueueInstantMovementEffect(ScheduledInstantMovementEffect);
}

void UMovementModeStateMachine::QueueLayeredMove(const FScheduledLayeredMove& ScheduledLayeredMove)
{
	UE::TRWScopeLock QueueLock(LayeredMoveQueueLock, SLT_Write);
	QueuedLayeredMoves.Add(ScheduledLayeredMove);
}

void UMovementModeStateMachine::QueueLayeredMoves(const TArray<FScheduledLayeredMove>& ScheduledLayeredMoves)
{
	UE::TRWScopeLock QueueLock(LayeredMoveQueueLock, SLT_Write);
	for (const FScheduledLayeredMove& ScheduledLayeredMove : ScheduledLayeredMoves)
	{
		QueuedLayeredMoves.Add(ScheduledLayeredMove);
	}
}

void UMovementModeStateMachine::QueueLayeredMove_Internal(const FScheduledLayeredMove& ScheduledLayeredMove)
{
	ensure(!IsInGameThread());
	QueueLayeredMove(ScheduledLayeredMove);
}

void UMovementModeStateMachine::QueueActiveLayeredMove(const TSharedPtr<FLayeredMoveInstance>& LayeredMove)
{
	UE::TRWScopeLock QueueLock(LayeredMoveQueueLock, SLT_Write);
	QueuedLayeredMoveInstances.Add(LayeredMove);
}

FMovementModifierHandle UMovementModeStateMachine::QueueMovementModifier(TSharedPtr<FMovementModifierBase> Modifier)
{
	if (ensure(Modifier.IsValid()))
	{
		UE::TRWScopeLock QueueLock(ModifiersQueueLock, SLT_Write);

		QueuedMovementModifiers.Add(Modifier);
		Modifier->GenerateHandle();

		return Modifier->GetHandle();
	}

	return 0;
}

void UMovementModeStateMachine::CancelModifierFromHandle(FMovementModifierHandle ModifierHandle)
{
	{
		UE::TRWScopeLock QueueLock(ModifiersQueueLock, SLT_Write);
		QueuedMovementModifiers.RemoveAll([ModifierHandle, this]
		(const TSharedPtr<FMovementModifierBase>& Modifier)
		{
			if (Modifier.IsValid())
			{
				if (Modifier->GetHandle() == ModifierHandle)
				{
					return true;
				}
			}
			else
			{
				return true;	
			}

			return false;
		});
	}
	
	{
		UE::TRWScopeLock QueueLock(ModifierCancelQueueLock, SLT_Write);
		ModifiersToCancel.Add(ModifierHandle);
	}
}

const FMovementModifierBase* UMovementModeStateMachine::FindQueuedModifier(FMovementModifierHandle ModifierHandle) const
{
	for (const TSharedPtr<FMovementModifierBase>& QueuedModifier : QueuedMovementModifiers)
	{
		if (QueuedModifier->GetHandle() == ModifierHandle)
		{
			return QueuedModifier.Get();
		}
	}

	return nullptr;
}

const FMovementModifierBase* UMovementModeStateMachine::FindQueuedModifierByType(const UScriptStruct* ModifierType) const
{
	for (const TSharedPtr<FMovementModifierBase>& QueuedModifier : QueuedMovementModifiers)
	{
		if (QueuedModifier->GetScriptStruct()->IsChildOf(ModifierType))
		{
			return QueuedModifier.Get();
		}
	}

	return nullptr;
}

void UMovementModeStateMachine::CancelFeaturesWithTag(FGameplayTag TagToCancel, bool bRequireExactMatch)
{
	// Cancel all matching queued movement features
	{
		UE::TRWScopeLock QueueLock(ModifiersQueueLock, SLT_Write);
		QueuedMovementModifiers.RemoveAll([TagToCancel, bRequireExactMatch] (const TSharedPtr<FMovementModifierBase>& Modifier)
			{
				return (Modifier.IsValid() && Modifier->HasGameplayTag(TagToCancel, bRequireExactMatch));
			});
	}

	{
		UE::TRWScopeLock QueueLock(LayeredMoveQueueLock, SLT_Write);
		QueuedLayeredMoves.RemoveAll([TagToCancel, bRequireExactMatch](const FScheduledLayeredMove& LayeredMove)
			{
				return (LayeredMove.Move.IsValid() && LayeredMove.Move->HasGameplayTag(TagToCancel, bRequireExactMatch));
			});
	}

	{
		UE::TRWScopeLock QueueLock(LayeredMoveQueueLock, SLT_Write);
		QueuedLayeredMoveInstances.RemoveAll([TagToCancel, bRequireExactMatch](const TSharedPtr<FLayeredMoveInstance>& LayeredMoveInstance)
			{
				return (LayeredMoveInstance.IsValid() && LayeredMoveInstance->HasGameplayTag(TagToCancel, bRequireExactMatch));
			});
	}

	// Instanced modifier activations wait in the simulation's intake queue rather than here, and the simulation also orders the request
	// for active ones against them.
	if (Simulation)
	{
		Simulation->CancelInstancedMovementModifiersWithTag(TagToCancel, bRequireExactMatch);
	}

	// TODO: also support cancellation of queued instant effects if they end up supporting gameplay tags

	// Request cancellation of any matching ACTIVE movement features during the next simulation tick
	{
		UE::TRWScopeLock QueueLock(TagCancellationRequestsLock, SLT_Write);
		TagCancellationRequests.Add(TPair<FGameplayTag, bool>(TagToCancel, bRequireExactMatch));
	}
}

bool UMovementModeStateMachine::HasFeaturesWithTag(FGameplayTag TagToMatch, bool bRequireExactMatch) const
{
	bool bResult = false;

	// Compare all matching queued movement features
	{
		UE::TRWScopeLock QueueLock(ModifiersQueueLock, SLT_ReadOnly);
		const TSharedPtr<FMovementModifierBase>* FindResult = QueuedMovementModifiers.FindByPredicate([TagToMatch, bRequireExactMatch] (const TSharedPtr<FMovementModifierBase>& Modifier)
			{
				return (Modifier.IsValid() && Modifier->HasGameplayTag(TagToMatch, bRequireExactMatch));
			});
		bResult = FindResult != nullptr;
	}

	if (!bResult)
	{
		UE::TRWScopeLock QueueLock(LayeredMoveQueueLock, SLT_ReadOnly);
		const FScheduledLayeredMove* FindResult = QueuedLayeredMoves.FindByPredicate([TagToMatch, bRequireExactMatch](const FScheduledLayeredMove& LayeredMove)
			{
				return (LayeredMove.Move.IsValid() && LayeredMove.Move->HasGameplayTag(TagToMatch, bRequireExactMatch));
			});
		bResult = FindResult != nullptr;
	}

	if (!bResult)
	{
		UE::TRWScopeLock QueueLock(LayeredMoveQueueLock, SLT_ReadOnly);
		const TSharedPtr<FLayeredMoveInstance>* FindResult = QueuedLayeredMoveInstances.FindByPredicate([TagToMatch, bRequireExactMatch](const TSharedPtr<FLayeredMoveInstance>& LayeredMoveInstance)
			{
				return (LayeredMoveInstance.IsValid() && LayeredMoveInstance->HasGameplayTag(TagToMatch, bRequireExactMatch));
			});
		bResult = FindResult != nullptr;
	}

	if (!bResult && Simulation)
	{
		bResult = Simulation->HasQueuedInstancedMovementModifierWithTag(TagToMatch, bRequireExactMatch);
	}

	return bResult;
}


void UMovementModeStateMachine::ConstructDefaultModes()
{
	RegisterMovementMode(UNullMovementMode::NullModeName, UNullMovementMode::StaticClass(), true);

	DefaultModeName = NAME_None;
	CurrentModeName = UNullMovementMode::NullModeName;

	ClearQueuedMode();
}

void UMovementModeStateMachine::AdvanceToNextMode()
{
	const FName NextModeName = QueuedModeTransition->GetNextModeName();
	const bool bShouldNextModeReenter = QueuedModeTransition->ShouldReenter();
	const bool bIsCausedByRollback = QueuedModeTransition->IsCausedByRollback();

	ClearQueuedMode();

	if ((NextModeName != NAME_None && Modes.Contains(NextModeName)) &&
		(CurrentModeName != NextModeName || bShouldNextModeReenter))
	{
		UE_LOGF(LogMover, Verbose, "AdvanceToNextMode: %ls from %ls to %ls", 
			*GetNameSafe(GetSimulationOwner()), *CurrentModeName.ToString(), *NextModeName.ToString());

		const FName PreviousModeName = CurrentModeName;
		CurrentModeName = NextModeName;

		FMoverEventContext MoverEventContext;
		MoverEventContext.EventTimeMs = CurrentBaseTimeStep.BaseSimTimeMs;
		MoverEventContext.ServerFrame = CurrentBaseTimeStep.ServerFrame;
		MoverEventContext.bIsDuringResimulation = CurrentBaseTimeStep.bIsResimulating;
		MoverEventContext.bIsCausedByRollback = bIsCausedByRollback;

		FMoverSimContext SimContext = GetSimContext();

		if (PreviousModeName != NAME_None && Modes.Contains(PreviousModeName))
		{
			Modes[PreviousModeName]->Deactivate(MoverEventContext, NextModeName, SimContext);
		}

		if (Simulation)
		{
			FRollbackBlackboardSimWrapper RollbackBlackboard = Simulation->GetRollbackBlackboardSimWrapper();

			FMovementModeChangeRecord ModeChangeRecord;
			ModeChangeRecord.ModeName = CurrentModeName;
			ModeChangeRecord.PrevModeName = PreviousModeName;
			ModeChangeRecord.Frame = CurrentBaseTimeStep.ServerFrame;
			ModeChangeRecord.SimTimeMs = CurrentBaseTimeStep.BaseSimTimeMs;

			RollbackBlackboard.TrySet(CommonBlackboard::LastModeChangeRecord, ModeChangeRecord);
		}

		FMoverSyncState* InProgressSyncState = nullptr;
		FMoverAuxStateContext* InProgressAuxState = nullptr;

		if (WorkingSimTickEndData)
		{
			InProgressSyncState = &WorkingSimTickEndData->SyncState;
			InProgressAuxState = &WorkingSimTickEndData->AuxState;
		}

		Modes[CurrentModeName]->Activate(MoverEventContext, PreviousModeName, SimContext, WorkingSimTickParams.StartState, InProgressSyncState, InProgressAuxState);

		// Surface an event that our movement mode has changed
		if (Simulation)
		{
			Simulation->AddEvent(MakeShared<FMovementModeChangedEventData>(CurrentBaseTimeStep, PreviousModeName, NextModeName));
		}
	}
}

void UMovementModeStateMachine::FlushQueuedMovesToGroup(const FMoverTimeStep& TimeStep, FLayeredMoveGroup& Group)
{
	UE::TRWScopeLock QueueLock(LayeredMoveQueueLock, SLT_Write);

	for (int MoveIndex = 0; MoveIndex < QueuedLayeredMoves.Num(); )
	{
		const FScheduledLayeredMove& QueuedMove = QueuedLayeredMoves[MoveIndex];
		bool bShouldFlushMove = false;
		if (QueuedMove.SchedulingInfo.bIsFixedDt)
		{
			bShouldFlushMove = QueuedMove.SchedulingInfo.ShouldExecuteAtFrame(TimeStep.ServerFrame);
		}
		else
		{
			double MaxServerTimeMsThisFrame = TimeStep.BaseSimTimeMs + TimeStep.StepMs;
			bShouldFlushMove = QueuedMove.SchedulingInfo.ShouldExecuteAtTimeMs(MaxServerTimeMsThisFrame);
		}
		if (bShouldFlushMove)
		{
			// First enqueue, then remove, to make sure any shared pointer ref doesn't go to 0 and accidentally delete underlying objects. Don't ask me how I know.
			Group.QueueLayeredMove(QueuedMove.Move);
			QueuedLayeredMoves.RemoveAt(MoveIndex);
		}
		else
		{
			MoveIndex++;
		}
	}
}

void UMovementModeStateMachine::ActivateQueuedMoves(FLayeredMoveInstanceGroup& Group)
{
	UE::TRWScopeLock QueueLock(LayeredMoveQueueLock, SLT_Write);

	if (!QueuedLayeredMoveInstances.IsEmpty())
	{
		for (TSharedPtr<FLayeredMoveInstance>& QueuedMove : QueuedLayeredMoveInstances)
		{
			Group.QueueLayeredMove(QueuedMove);
		}
		
		QueuedLayeredMoveInstances.Empty();
	}
}

void UMovementModeStateMachine::FlushQueuedModifiersToGroup(FMovementModifierGroup& ModifierGroup)
{
	UE::TRWScopeLock QueueLock(ModifiersQueueLock, SLT_Write);

	if (!QueuedMovementModifiers.IsEmpty())
	{
		for (TSharedPtr<FMovementModifierBase>& QueuedModifier : QueuedMovementModifiers)
		{
			ModifierGroup.QueueMovementModifier(QueuedModifier);
		}
		
		QueuedMovementModifiers.Empty();
	}
}

void UMovementModeStateMachine::FlushModifierCancellationsToGroup(FMovementModifierGroup& ActiveModifierGroup)
{
	UE::TRWScopeLock QueueLock(ModifierCancelQueueLock, SLT_Write);
	
	for (FMovementModifierHandle HandleToCancel : ModifiersToCancel)
	{
		ActiveModifierGroup.CancelModifierFromHandle(HandleToCancel);
	}
	
	ModifiersToCancel.Empty();
}

void UMovementModeStateMachine::FlushTagCancellationsToSyncState(FMoverSyncState& SyncState)
{
	UE::TRWScopeLock QueueLock(TagCancellationRequestsLock, SLT_Write);

	for (TPair<FGameplayTag, bool> TagCancelRequest : TagCancellationRequests)
	{
		SyncState.MovementModifiers.CancelModifiersByTag(TagCancelRequest.Key, TagCancelRequest.Value);
		SyncState.LayeredMoves.CancelMovesByTag(TagCancelRequest.Key, TagCancelRequest.Value);
		SyncState.LayeredMoveInstances.CancelMovesByTag(TagCancelRequest.Key, TagCancelRequest.Value);
	}

	TagCancellationRequests.Empty();
}

void UMovementModeStateMachine::RollbackModifiers(const FMoverSyncState* InvalidSyncState, const FMoverSyncState* SyncState, const FMoverAuxStateContext* InvalidAuxState, const FMoverAuxStateContext* AuxState, const FMoverTimeStep& RollbackTimeStep)
{
	{
		UE::TRWScopeLock QueueLock(ModifiersQueueLock, SLT_Write);
		QueuedMovementModifiers.Empty();
	}
	
	if (Simulation)
	{
		// This path has no incoming tick context, so build one for the whole rollback rather than per modifier.
		const FMoverSimContext RollbackSimContext = GetSimContext();

		for (auto ModifierFromRollbackIt = SyncState->MovementModifiers.GetActiveModifiersIterator(); ModifierFromRollbackIt; ++ModifierFromRollbackIt)
		{
			bool bContainsModifier = false;
			for (auto ModifierFromCacheIt = InvalidSyncState->MovementModifiers.GetActiveModifiersIterator(); ModifierFromCacheIt; ++ModifierFromCacheIt)
			{
				if (ModifierFromRollbackIt->Get()->Matches(ModifierFromCacheIt->Get()))
				{
					bContainsModifier = true;

					// Rolled back version of the modifier will be missing the handle; we fix that here
					ModifierFromRollbackIt->Get()->OverwriteHandleIfInvalid(ModifierFromCacheIt->Get()->GetHandle());

					break;
				}
			}
		
			if (!bContainsModifier)
			{
				UE_LOGF(LogMover, Verbose, "Modifier(%ls) was started on %ls after a rollback.", *ModifierFromRollbackIt->Get()->ToSimpleString(), *GetNameSafe(RollbackSimContext.SimulationOwner));
				FMovementModifierActivatedParams ActivationParams{ RollbackSimContext, RollbackTimeStep, *SyncState, *AuxState };

				// Modifiers restored from authority carry their own start time through NetSerialize, so only stamp one
				// when it is missing. Without a start time IsFinished can never retire the modifier.
				if (ModifierFromRollbackIt->Get()->StartSimTimeMs < 0.0)
				{
					ModifierFromRollbackIt->Get()->StartSimTimeMs = ActivationParams.TimeStep.BaseSimTimeMs;
				}

				ModifierFromRollbackIt->Get()->OnActivated(ActivationParams);
			}
		}

		for (auto ModifierFromCacheIt = InvalidSyncState->MovementModifiers.GetActiveModifiersIterator(); ModifierFromCacheIt; ++ModifierFromCacheIt)
		{
			bool bContainsModifier = false;
			for (auto ModifierFromRollbackIt = SyncState->MovementModifiers.GetActiveModifiersIterator(); ModifierFromRollbackIt; ++ModifierFromRollbackIt)
			{
				if (ModifierFromRollbackIt->Get()->Matches(ModifierFromCacheIt->Get()))
				{
					bContainsModifier = true;
					break;
				}
			}
	
			if (!bContainsModifier)
			{
				UE_LOGF(LogMover, Verbose, "Modifier(%ls) was ended on %ls after a rollback.", *ModifierFromCacheIt->Get()->ToSimpleString(), *GetNameSafe(RollbackSimContext.SimulationOwner));
				FMovementModifierDeactivatedParams DeactivationParams{ RollbackSimContext, RollbackTimeStep, *SyncState, *AuxState };
				ModifierFromCacheIt->Get()->OnDeactivated(DeactivationParams);
			}
		}

		// Instanced modifiers the authority state starts or ends never pass through the tick's activation, so fire their
		// callbacks here. This also restores local handles to the activations the rollback kept.
		FMovementModifierInstanceGroup::ApplyActivationChanges(InvalidSyncState->InstancedMovementModifiers, SyncState->InstancedMovementModifiers,
			Simulation->CopyRegisteredModifierLogicObjects(), RollbackSimContext, RollbackTimeStep, *SyncState, *AuxState);
	}
}

bool UMovementModeStateMachine::HasAnyInstantEffectsQueued() const 
{
	UE::TRWScopeLock QueueLock(InstantEffectsQueueLock, SLT_ReadOnly);

	return !QueuedInstantEffects.IsEmpty();
}

bool UMovementModeStateMachine::ApplyInstantEffects(FApplyInstantMovementEffectParams& ApplyEffectParams)
{
	bool bInstantMovementEffectApplied = false;

	UE::TRWScopeLock QueueLock(InstantEffectsQueueLock, SLT_Write);

	for (int EffectIndex = 0; EffectIndex < QueuedInstantEffects.Num(); )
	{
		const FScheduledInstantMovementEffect& QueuedEffect = QueuedInstantEffects[EffectIndex];
		bool bShouldApplyEffect = false;
		if (QueuedEffect.SchedulingInfo.bIsFixedDt)
		{
			bShouldApplyEffect = QueuedEffect.SchedulingInfo.ShouldExecuteAtFrame(ApplyEffectParams.TimeStep.ServerFrame);
		}
		else
		{
			double MaxServerTimeMsThisFrame = ApplyEffectParams.TimeStep.BaseSimTimeMs + ApplyEffectParams.TimeStep.StepMs;
			bShouldApplyEffect = QueuedEffect.SchedulingInfo.ShouldExecuteAtTimeMs(MaxServerTimeMsThisFrame);
		}
		if (bShouldApplyEffect)
		{
			bInstantMovementEffectApplied |= QueuedEffect.Effect->ApplyMovementEffect(ApplyEffectParams);
			QueuedInstantEffects.RemoveAt(EffectIndex);
			ProcessEvents(ApplyEffectParams.OutputEvents);
			ApplyEffectParams.OutputEvents.Empty();
		}
		else
		{
			EffectIndex++;
		}
	}
	
	return bInstantMovementEffectApplied;
}

bool UMovementModeStateMachine::UpdateWorkingStateFromSyncState(FMoverSyncState& OutputState)
{
	bool bModeSetFromInstantEffect = false;
	
	// Copying over our sync state collection to SubstepStartData so it is effectively the input sync state later for the movement mode. Doing this makes sure state modification from Instant Effects isn't overridden later by the movement mode
	for (auto SyncDataIt = OutputState.SyncStateCollection.GetCollectionDataIterator(); SyncDataIt; ++SyncDataIt)
	{
		if (SyncDataIt->Get())
		{
			WorkingSubstepStartData.SyncState.SyncStateCollection.AddDataByCopy(SyncDataIt->Get());
		}
	}
	
	if (CurrentModeName != OutputState.MovementMode)
	{
		bModeSetFromInstantEffect = true;
		SetModeImmediately(OutputState.MovementMode);
		WorkingSubstepStartData.SyncState.MovementMode = CurrentModeName;
	}
	
	return bModeSetFromInstantEffect;
}


void UMovementModeStateMachine::ProcessEvents(const TArray<TSharedPtr<FMoverSimulationEventData>>& InEvents)
{
	FMoverSimContext SimContext = GetSimContext();
	for (TSharedPtr<FMoverSimulationEventData> Event : InEvents)
	{
		if (const FMoverSimulationEventData* EventData = Event.Get())
		{
			ProcessSimulationEvent(*EventData);

			if (IMoverObjectInterface* MoverObject = Cast<IMoverObjectInterface>(SimContext.SimulationOwner))
			{
#if !UE_BUILD_SHIPPING
				ensureMsgf(IsInGameThread(), TEXT("Dispatching an event to the mover object from outside the game thread, this is not thread safe"));
#endif
				MoverObject->DispatchSimulationEvent(*EventData);
			}

		}
	}
}

void UMovementModeStateMachine::ProcessSimulationEvent(const FMoverSimulationEventData& EventData)
{
}


UObject* UMovementModeStateMachine::GetSimulationOwner() const
{
	return Simulation ? Simulation->GetOuter() : nullptr;
}

FMoverSimContext UMovementModeStateMachine::GetSimContext() const
{
	FMoverSimContext SimContext;
	
	if (Simulation)
	{
		SimContext.Simulation = Simulation;
		SimContext.Blackboard = Simulation->GetRollbackBlackboardSimWrapper();
		SimContext.SimulationOwner = GetSimulationOwner();
	}

	return SimContext;
}

void UMovementModeStateMachine::PostInitProperties()
{
	Super::PostInitProperties();

	if (!HasAnyFlags(RF_ClassDefaultObject))
	{
		QueuedModeTransition = NewObject<UImmediateMovementModeTransition>(this, TEXT("QueuedModeTransition"), RF_Transient);
	}
}
