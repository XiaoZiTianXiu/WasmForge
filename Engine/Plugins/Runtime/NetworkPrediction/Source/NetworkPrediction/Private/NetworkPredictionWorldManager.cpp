// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NetworkPredictionWorldManager.h"
#include "Engine/Engine.h"
#include "PBDRigidsSolver.h"
#include "ChaosSolversModule.h"
#include "NetworkPredictionReplicatedManager.h"
#include "Services/NetworkPredictionService_Finalize.inl"
#include "Services/NetworkPredictionService_Input.inl"
#include "Services/NetworkPredictionService_Interpolate.inl"
#include "Services/NetworkPredictionService_Rollback.inl"
#include "Services/NetworkPredictionService_ServerRPC.inl"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NetworkPredictionWorldManager)

UNetworkPredictionWorldManager* UNetworkPredictionWorldManager::ActiveInstance=nullptr;

// -----------------------------------------------------------------------------------------------
//
// -----------------------------------------------------------------------------------------------

UNetworkPredictionWorldManager::UNetworkPredictionWorldManager()
{

}

void UNetworkPredictionWorldManager::Initialize(FSubsystemCollectionBase& Collection)
{
	UWorld* World = GetWorld();
	check(World);

	if (World->WorldType == EWorldType::PIE || World->WorldType == EWorldType::Game)
	{
		// Settings first: the tick phase mode is latched from them below.
		SyncNetworkPredictionSettings(GetDefault<UNetworkPredictionSettingsObject>());
		ResolvedTickPhaseMode = Settings.TickPhaseMode;

		// Claim ActiveInstance here rather than waiting for the first OnWorldPreTick. Everything that runs during
		// world init and BeginPlay (including anything looking up the phase tick functions to hang a prerequisite
		// on) happens before the world's first tick, and would otherwise see a null.
		//
		// Note this is still a single global shared by every PIE/Game world, so it remains last-writer-wins. Code
		// that needs the manager for a *specific* world should ask that world for the subsystem instead.
		ActiveInstance = this;

		PreTickDispatchHandle = FWorldDelegates::OnWorldTickStart.AddUObject(this, &UNetworkPredictionWorldManager::OnWorldPreTick);

		// Reconcile stays on OnPostTickDispatch in both tick phase modes. It has to run after the network dispatch and before
		// anything in the world has ticked, otherwise a rollback would invalidate state that actors already
		// consumed earlier in the same frame.
		PostTickDispatchHandle = World->OnPostTickDispatch().AddUObject(this, &UNetworkPredictionWorldManager::ReconcileSimulationsPostNetworkUpdate);

		// The phase tick functions need the persistent level and the tick task manager, neither of which is ready
		// yet for EWorldType::Game, so PhasedTickFunctions defers registration to OnWorldBeginPlay.
		if (ResolvedTickPhaseMode == ENetworkPredictionTickPhaseMode::UnifiedWorldPreActorTick)
		{
			BindBeginNewSimulationFrameDelegate();
		}
	}
}

void UNetworkPredictionWorldManager::BindBeginNewSimulationFrameDelegate()
{
	if (!PreWorldActorTickHandle.IsValid())
	{
		PreWorldActorTickHandle = FWorldDelegates::OnWorldPreActorTick.AddUObject(this, &UNetworkPredictionWorldManager::BeginNewSimulationFrame);
	}
}

void UNetworkPredictionWorldManager::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	if (ResolvedTickPhaseMode != ENetworkPredictionTickPhaseMode::PhasedTickFunctions)
	{
		return;
	}

	// Anything that goes wrong here falls back to the UnifiedWorldPreActorTick delegate. A world with no scheduler at all would silently
	// stop simulating, which is much worse than ignoring the requested tick groups.
	if (!Settings.AreTickGroupsCorrectlyOrdered())
	{
		UE_LOGF(LogNetworkPrediction, Error, "TickPhaseMode is PhasedTickFunctions but the tick groups are out of order (ProduceInput: %d, Simulation: %d, FinalizeFrame: %d). Falling back to UnifiedWorldPreActorTick.",
			(int32)Settings.ProduceInputTickGroup.GetValue(), (int32)Settings.SimulationTickGroup.GetValue(), (int32)Settings.FinalizeFrameTickGroup.GetValue());
	}
	else if (RegisterPhaseTickFunctions(InWorld))
	{
		UE_LOGF(LogNetworkPrediction, Log, "Registered phase tick functions in tick groups ProduceInput: %d, Simulation: %d, FinalizeFrame: %d.",
			(int32)Settings.ProduceInputTickGroup.GetValue(), (int32)Settings.SimulationTickGroup.GetValue(), (int32)Settings.FinalizeFrameTickGroup.GetValue());
		return;
	}
	else
	{
		UE_LOGF(LogNetworkPrediction, Error, "Failed to register the NetworkPrediction phase tick functions. Falling back to UnifiedWorldPreActorTick.");
	}

	UnregisterPhaseTickFunctions();
	ResolvedTickPhaseMode = ENetworkPredictionTickPhaseMode::UnifiedWorldPreActorTick;
	BindBeginNewSimulationFrameDelegate();
}

void UNetworkPredictionWorldManager::OnWorldEndPlay(UWorld& InWorld)
{
	UnregisterPhaseTickFunctions();

	Super::OnWorldEndPlay(InWorld);
}

bool UNetworkPredictionWorldManager::RegisterPhaseTickFunctions(UWorld& InWorld)
{
	// A world subsystem has no owning actor or component, so there is no level to inherit from. The phases are
	// global to the world, which makes the persistent level the right owner.
	ULevel* Level = InWorld.PersistentLevel;
	if (!Level)
	{
		return false;
	}

	ProduceInputTickFunction.Target = this;
	SimulationTickFunction.Target = this;
	FinalizeFrameTickFunction.Target = this;

	bool bAllRegistered = true;
	bAllRegistered &= RegisterPhaseTickFunction(ProduceInputTickFunction, Settings.ProduceInputTickGroup, Level, TEXT("ProduceInput"));
	bAllRegistered &= RegisterPhaseTickFunction(SimulationTickFunction, Settings.SimulationTickGroup, Level, TEXT("Simulation"));
	bAllRegistered &= RegisterPhaseTickFunction(FinalizeFrameTickFunction, Settings.FinalizeFrameTickGroup, Level, TEXT("FinalizeFrame"));

	if (!bAllRegistered)
	{
		return false;
	}

	// Prerequisites, not just tick groups: the phases have to stay ordered even when two of them are configured
	// into the same group.
	SimulationTickFunction.AddPrerequisite(this, ProduceInputTickFunction);
	FinalizeFrameTickFunction.AddPrerequisite(this, SimulationTickFunction);

	return true;
}

bool UNetworkPredictionWorldManager::RegisterPhaseTickFunction(FTickFunction& TickFunction, ETickingGroup TickGroup, ULevel* Level, const TCHAR* PhaseName)
{
	TickFunction.bCanEverTick = true;
	TickFunction.bStartWithTickEnabled = true;
	TickFunction.bAllowTickOnDedicatedServer = true;
	TickFunction.bHighPriority = true;

	// The phases write component transforms and mutate the shared service registry, so they stay on the game thread.
	TickFunction.bRunOnAnyThread = false;

	// EndTickGroup has to move with TickGroup, otherwise it can end up earlier than TickGroup and the registration
	// is rejected.
	TickFunction.TickGroup = TickGroup;
	TickFunction.EndTickGroup = TickGroup;

	TickFunction.RegisterTickFunction(Level);

	if (!TickFunction.IsTickFunctionRegistered())
	{
		UE_LOGF(LogNetworkPrediction, Warning, "Could not register the %ls phase tick function.", PhaseName);
		return false;
	}

	TickFunction.SetTickFunctionEnable(true);
	return true;
}

void UNetworkPredictionWorldManager::UnregisterPhaseTickFunctions()
{
	FinalizeFrameTickFunction.RemovePrerequisite(this, SimulationTickFunction);
	SimulationTickFunction.RemovePrerequisite(this, ProduceInputTickFunction);

	// UnRegisterTickFunction already no-ops when the function is not registered, which is what makes this safe to call
	// on the UnifiedWorldPreActorTick path where the phases were never registered in the first place.
	ProduceInputTickFunction.UnRegisterTickFunction();
	SimulationTickFunction.UnRegisterTickFunction();
	FinalizeFrameTickFunction.UnRegisterTickFunction();
}

void UNetworkPredictionWorldManager::Deinitialize()
{
	UnregisterPhaseTickFunctions();

	// Only give up the global if we still own it. Another world may have claimed it since we did, and clearing it
	// unconditionally would leave that world's manager unreachable.
	if (ActiveInstance == this)
	{
		ActiveInstance = nullptr;
	}

	if (UWorld* World = GetWorld())
	{
		if (PreTickDispatchHandle.IsValid())
		{
			FWorldDelegates::OnWorldTickStart.Remove(PreTickDispatchHandle);
		}
		if (PostTickDispatchHandle.IsValid())
		{
			World->OnPostTickDispatch().Remove(PostTickDispatchHandle);
		}
		if (PreWorldActorTickHandle.IsValid())
		{
			FWorldDelegates::OnWorldPreActorTick.Remove(PreWorldActorTickHandle);
		}
	}
}

void UNetworkPredictionWorldManager::SyncNetworkPredictionSettings(const UNetworkPredictionSettingsObject* SettingsObj)
{
	this->Settings = SettingsObj->Settings;
}

// -----------------------------------------------------------------------------------------------
//
// -----------------------------------------------------------------------------------------------

void UNetworkPredictionWorldManager::OnWorldPreTick(UWorld* InWorld, ELevelTick InLevelTick, float InDeltaSeconds)
{
	if (InWorld != GetWorld())
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(NetworkPrediction::OnWorldPreTick);
	UE_NP_TRACE_WORLD_FRAME_START(InWorld->GetGameInstance(), InDeltaSeconds);

	// Defer to the engine ticking rate, if fixed. Otherwise use NPP's setting.
	const float FixedTickFrameRate = (GEngine && GEngine->bUseFixedFrameRate) ? GEngine->FixedFrameRate : Settings.FixedTickFrameRate;

	OnWorldPreTick_Internal(InDeltaSeconds, FixedTickFrameRate);

	// Instantiate replicated manager on server
	if (!ReplicatedManager && InWorld->GetNetMode() != NM_Client)
	{
		UClass* ReplicatedManagerClass = GetDefault<UNetworkPredictionSettingsObject>()->Settings.ReplicatedManagerClassOverride.Get();
		ReplicatedManager = ReplicatedManagerClass ? InWorld->SpawnActor<ANetworkPredictionReplicatedManager>(ReplicatedManagerClass) : InWorld->SpawnActor<ANetworkPredictionReplicatedManager>();
	}
}

void UNetworkPredictionWorldManager::OnWorldPreTick_Internal(float InDeltaSeconds, float InFixedFrameRate)
{
	// Note this deliberately does not cache InDeltaSeconds as the frame delta. This runs from OnWorldTickStart, which
	// UWorld::Tick broadcasts before it applies time dilation and frame time clamping, so InDeltaSeconds is the raw
	// delta. The simulation has to advance on the dilated and clamped value instead, which the entry points driving
	// each frame supply.

	// Update fixed tick rate, this can be changed via editor settings
	FixedTickState.FixedStepRealTimeMS = (1.f /  InFixedFrameRate) * 1000.f;
	FixedTickState.FixedStepMS = (int32)FixedTickState.FixedStepRealTimeMS;

	// Time Dilation (Fixed Tick only) : happens only on autonomous clients as a throttle up/down of the client's simulation frequency in order to minimize server-side input buffering.
	// Higher latency network conditions require more input buffering, and the buffer should grow/shrink as network latency changes.
	// This is calculated by the server based on its input buffer count and sent to autonomous proxy via TFixedTickReplicator_AP NetSend().
	FixedTickState.FixedStepDilatedRealTimeMS = FixedTickState.FixedStepRealTimeMS;
	
	if (NetworkPredictionCVars::EnableTimeDilation->GetBool())
	{
		FixedTickState.FixedStepDilatedRealTimeMS = FixedTickState.FixedStepRealTimeMS * FixedTickState.SuggestedTimeDilation;
	}

	ActiveInstance = this;
}

void UNetworkPredictionWorldManager::ReconcileSimulationsPostNetworkUpdate()
{
	UWorld* World = GetWorld();
	if (World->GetNetMode() != NM_Client)
	{
		return;
	}

	ReconcileSimulationsPostNetworkUpdate_Internal();
}

void UNetworkPredictionWorldManager::ReconcileSimulationsPostNetworkUpdate_Internal()
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_NP_RECONCILE);
	TRACE_CPUPROFILER_EVENT_SCOPE(NetworkPrediction::Reconcile);

	ActiveInstance = this;
	bLockServices = true;

	// Trace Local->Server offset. We need to trace this so that we can flag reconciles that happened
	// due to this (usually caused by server being starved for input)
	const bool OffsetChanged = (LastFixedTickOffset != FixedTickState.Offset);
	UE_NP_TRACE_FIXED_TICK_OFFSET(FixedTickState.Offset, OffsetChanged);
	LastFixedTickOffset = FixedTickState.Offset;

	// -------------------------------------------------------------------------
	//	Non-rollback reconcile services
	// -------------------------------------------------------------------------

	// Don't reconcile FixedTick interpolates until we've started interpolation
	// This makes the service's implementation easier if it can rely on a known
	// ToFrame while reconciling network updates
	if (FixedTickState.Interpolation.ToFrame != INDEX_NONE)
	{
		for (TUniquePtr<IFixedInterpolateService>& Ptr : Services.FixedInterpolate.Array)
		{
			Ptr->Reconcile(&FixedTickState);
		}
	}

	for (TUniquePtr<IIndependentInterpolateService>& Ptr : Services.IndependentInterpolate.Array)
	{
		Ptr->Reconcile(&VariableTickState);
	}

	// -------------------------------------------------------------------------
	//	Fixed Tick rollback
	// -------------------------------------------------------------------------

	// Does anyone need to rollback?
	int32 RollbackFrame = INDEX_NONE;
	for (TUniquePtr<IFixedRollbackService>& Ptr : Services.FixedRollback.Array)
	{
		const int32 ReqFrame = Ptr->QueryRollback(&FixedTickState);
		if (ReqFrame != INDEX_NONE)
		{
			RollbackFrame = (RollbackFrame == INDEX_NONE ? ReqFrame : FMath::Min(RollbackFrame, ReqFrame));
		}
	}

	if (RollbackFrame != INDEX_NONE)
	{
		QUICK_SCOPE_CYCLE_COUNTER(STAT_NP_ROLLBACK);
		TRACE_CPUPROFILER_EVENT_SCOPE(NetworkPrediction::Rollback);

		if (RollbackFrame < FixedTickState.PendingFrame)
		{
			// Common case: rollback to previously ticked frame and resimulate

			const int32 EndFrame = FixedTickState.PendingFrame;
			const int32 NumFrames = EndFrame - RollbackFrame;
			npEnsureSlow(NumFrames > 0);

			bool bFirstStep = true;

			// Do rollback as necessary
			for (int32 Frame=RollbackFrame; Frame < EndFrame; ++Frame)
			{
				FixedTickState.PendingFrame = Frame;
				FNetSimTimeStep Step = FixedTickState.GetNextTimeStep();
				FServiceTimeStep ServiceStep = FixedTickState.GetNextServiceTimeStep();

				const int32 ServerInputFrame = Frame + FixedTickState.Offset;
				UE_NP_TRACE_PUSH_TICK(Step.TotalSimulationTime, FixedTickState.FixedStepMS, Step.Frame);

				// Everyone must apply corrections and flush as necessary before anyone runs the next sim tick
				// bFirstStep will indicate that even if they don't have a correction, they need to rollback their historic state
				for (TUniquePtr<IFixedRollbackService>& Ptr : Services.FixedRollback.Array)
				{
					Ptr->PreStepRollback(Step, ServiceStep, FixedTickState.Offset, bFirstStep);
				}

				// Run Sim ticks
				for (TUniquePtr<IFixedRollbackService>& Ptr : Services.FixedRollback.Array)
				{
					Ptr->StepRollback(Step, ServiceStep);
				}

				bFirstStep = false;
			}

			FixedTickState.PendingFrame = EndFrame;

		}
		else if (RollbackFrame == FixedTickState.PendingFrame)
		{
			// Correction is at the PendingFrame (frame we haven't ticked yet)
			// For now, just do nothing. We are either in a really bad state of PL or are just starting up
			// As our input frames make the round trip, we'll get some slack and be doing corrections in the above code block
			// (Setting the correction data now most likely is still wrong and not worth the iteration time)

			UE_LOGF(LogNetworkPrediction, Warning, "RollbackFrame %d EQUAL PendingFrame %d... Offset: %d", RollbackFrame, FixedTickState.PendingFrame, FixedTickState.Offset);
		}
		else if (RollbackFrame > FixedTickState.PendingFrame)
		{
			// Most likely we haven't had a confirmed frame yet so our local frame -> server mapping hasn't been set yet
			UE_LOGF(LogNetworkPrediction, Log, "RollbackFrame %d AHEAD of PendingFrame %d... Offset: %d", RollbackFrame, FixedTickState.PendingFrame, FixedTickState.Offset);
		}
	}

	// -------------------------------------------------------------------------
	//	Independent Tick rollback
	// -------------------------------------------------------------------------
	for (TUniquePtr<IIndependentRollbackService>& Ptr : Services.IndependentRollback.Array)
	{
		Ptr->Reconcile(&VariableTickState);
	}

	bLockServices = false;
	DeferredServiceConfigDelegate.Broadcast(this);
	DeferredServiceConfigDelegate.Clear();
}

void UNetworkPredictionWorldManager::BeginNewSimulationFrame(UWorld* InWorld, ELevelTick InLevelTick, float DeltaTimeSeconds)
{
	if (InWorld != GetWorld() || !InWorld->HasBegunPlay())
	{
		return;
	}

	BeginNewSimulationFrame_Internal(DeltaTimeSeconds);
}

void UNetworkPredictionWorldManager::BeginNewSimulationFrame_Internal(float DeltaTimeSeconds)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_NP_TICK);
	TRACE_CPUPROFILER_EVENT_SCOPE(NetworkPrediction::Tick);

	// This is also the unit test entry point, so take the delta from the caller rather than assuming
	// OnWorldPreTick has already cached it.
	CachedFrameDeltaTimeSeconds = DeltaTimeSeconds;

	LockServicesForFrame();

	// Deliberately not written as ProduceInputPhase/SimulationTickPhase/FinalizeFramePhase. This 'unified' tick phase mode 
	// has to keep polling a fixed step's input immediately before that step ticks, whereas the individual phase functions 
	// hoist the frame's first poll out of the loop so it can live in its own tick group. Composing from the smaller pieces
	// is what keeps the two orderings from drifting apart.
	AccumulateFixedTickTime();
	TickFixedSimulations(/*bProduceInputForFirstStep*/ true);

	AccumulateIndependentTickTime();
	ProduceIndependentTickInput();
	TickIndependentSimulations();

	RunInterpolation();
	DrainDeferredServiceConfig();
	FinalizeSimulations();
	CallServerRPCs();
}

// -----------------------------------------------------------------------------------------------
//	Phases (ENetworkPredictionTickPhaseMode::PhasedTickFunctions)
// -----------------------------------------------------------------------------------------------

void UNetworkPredictionWorldManager::ProduceInputPhase(float DeltaTimeSeconds)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_NP_PRODUCE_INPUT);

	CachedFrameDeltaTimeSeconds = DeltaTimeSeconds;

	// Opened here and drained in FinalizeFramePhase. Holding it across all three phases is what makes it safe for
	// unrelated actors to tick in between them: any instance they register or unregister is deferred to the drain
	// instead of mutating the service registry or the pending frame partway through a simulation frame.
	LockServicesForFrame();

	AccumulateFixedTickTime();

	// Only poll when SimulationTickPhase is actually going to run a step, matching the unified path where the
	// poll lives inside the fixed tick loop and therefore cannot happen on a frame that ticks nothing. The answer
	// is recorded rather than recomputed later so that the poll can never be stranded without a step to consume it,
	// or repeated by the loop, if anything ever starts touching the accumulator between the two tick groups.
	bFixedInputProducedThisFrame = IsFixedTickStepDue();
	if (bFixedInputProducedThisFrame)
	{
		ProduceFixedTickInput();
	}

	AccumulateIndependentTickTime();
	ProduceIndependentTickInput();
}

void UNetworkPredictionWorldManager::SimulationTickPhase(float DeltaTimeSeconds)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_NP_SIMULATION_TICK);

	// Re-applied in every phase rather than trusting an earlier one to have done it, so that a phase which runs without
	// its predecessor cannot advance time by a stale delta.
	CachedFrameDeltaTimeSeconds = DeltaTimeSeconds;

	// Consumed rather than just read, because the flag describes one frame only. If ProduceInputPhase is ever skipped
	// for a frame while this phase still runs, a leftover true would suppress this frame's first-step poll and tick on
	// the previous frame's input cmd, whereas false makes the loop poll for itself and stay correct.
	const bool bFirstStepInputAlreadyProduced = bFixedInputProducedThisFrame;
	bFixedInputProducedThisFrame = false;

	TickFixedSimulations(/*bProduceInputForFirstStep*/ !bFirstStepInputAlreadyProduced);
	TickIndependentSimulations();
}

void UNetworkPredictionWorldManager::FinalizeFramePhase(float DeltaTimeSeconds)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_NP_FINALIZE_FRAME);

	CachedFrameDeltaTimeSeconds = DeltaTimeSeconds;

	RunInterpolation();
	DrainDeferredServiceConfig();
	FinalizeSimulations();
	CallServerRPCs();
}

// -----------------------------------------------------------------------------------------------
//	Phase building blocks
// -----------------------------------------------------------------------------------------------

void UNetworkPredictionWorldManager::LockServicesForFrame()
{
	ActiveInstance = this;
	bLockServices = true;
}

void UNetworkPredictionWorldManager::DrainDeferredServiceConfig()
{
	//-------------------------------------------------------------------------------------------------------------
	// Handle newly spawned services right now, so that they can Finalize/SendRPCs on the very first frame of life
	//-------------------------------------------------------------------------------------------------------------

	bLockServices = false;
	DeferredServiceConfigDelegate.Broadcast(this);
	DeferredServiceConfigDelegate.Clear();
}

void UNetworkPredictionWorldManager::AccumulateFixedTickTime()
{
	if (Services.FixedTick.Array.Num() == 0)
	{
		return;
	}

	FixedTickState.UnspentTimeMS += (CachedFrameDeltaTimeSeconds * 1000.f);
}

bool UNetworkPredictionWorldManager::IsFixedTickStepDue() const
{
	if (Services.FixedTick.Array.Num() == 0)
	{
		return false;
	}

	// The epsilon lets an accumulator sitting exactly on the step boundary count as due. It has to stay identical to
	// the TickFixedSimulations loop condition, which is why both go through this one function.
	return (FixedTickState.UnspentTimeMS + KINDA_SMALL_NUMBER) >= FixedTickState.FixedStepDilatedRealTimeMS;
}

void UNetworkPredictionWorldManager::ProduceFixedTickInput()
{
	const int32 ServerInputFrame = FixedTickState.PendingFrame + FixedTickState.Offset;

	UE_NP_TRACE_PUSH_INPUT_FRAME(ServerInputFrame);
	for (TUniquePtr<IInputService>& Ptr : Services.FixedInputRemote.Array)
	{
		Ptr->ProduceInput(FixedTickState.FixedStepMS);
	}

	for (TUniquePtr<IInputService>& Ptr : Services.FixedInputLocal.Array)
	{
		Ptr->ProduceInput(FixedTickState.FixedStepMS);
	}
}

// -------------------------------------------------------------------------
//	Fixed Tick
// -------------------------------------------------------------------------
void UNetworkPredictionWorldManager::TickFixedSimulations(bool bProduceInputForFirstStep)
{
	if (Services.FixedTick.Array.Num() == 0)
	{
		return;
	}

	QUICK_SCOPE_CYCLE_COUNTER(STAT_NP_TICK_FIXED);
	TRACE_CPUPROFILER_EVENT_SCOPE(NetworkPrediction::FixedTick);

	bool bProduceInputForThisStep = bProduceInputForFirstStep;

	while (IsFixedTickStepDue())
	{
		FixedTickState.UnspentTimeMS -= FixedTickState.FixedStepDilatedRealTimeMS;
		if (FMath::IsNearlyZero(FixedTickState.UnspentTimeMS))
		{
			FixedTickState.UnspentTimeMS = 0.f;
		}

		FNetSimTimeStep Step = FixedTickState.GetNextTimeStep();
		FServiceTimeStep ServiceStep = FixedTickState.GetNextServiceTimeStep();

		if (bProduceInputForThisStep)
		{
			ProduceFixedTickInput();
		}

		// Every step past the first polls here regardless of tick phase mode. A fixed simulation can run several
		// steps in one engine frame and each step consumes its own input cmd, so the later steps cannot be served
		// by a single poll hoisted into the ProduceInput phase.
		bProduceInputForThisStep = true;

		UE_NP_TRACE_PUSH_TICK(Step.TotalSimulationTime, FixedTickState.FixedStepMS, Step.Frame);

		// Should we increment PendingFrame before or after the tick?
		// Before: sims that are spawned during Tick (of other sims) will not be ticked this frame.
		// So we want their seed state/cached pending frame to be set to the next pending frame, not this one.
		FixedTickState.PendingFrame++;

		for (TUniquePtr<ILocalTickService>& Ptr : Services.FixedTick.Array)
		{
			Ptr->Tick(Step, ServiceStep);
		}

		if (Settings.bEnableFixedTickSmoothing)
		{
			for (TUniquePtr<IFixedSmoothingService>& Ptr : Services.FixedSmoothing.Array)
			{
				Ptr->UpdateSmoothing(ServiceStep, &FixedTickState);
			}
		}
	}
}

void UNetworkPredictionWorldManager::AccumulateIndependentTickTime()
{
	// Update VariableTickState
	constexpr int32 MinStepMS = 1;
	constexpr int32 MaxStepMS = 100;

	VariableTickState.UnspentTimeMS += (CachedFrameDeltaTimeSeconds * 1000.f);
	const float fDeltaMS = FMath::FloorToFloat(VariableTickState.UnspentTimeMS);
	VariableTickState.UnspentTimeMS -= fDeltaMS;

	const int32 DeltaSimMS = FMath::Clamp((int32)fDeltaMS, MinStepMS, MaxStepMS);

	VariableTickState.Frames[VariableTickState.PendingFrame].DeltaMS = DeltaSimMS;
}

void UNetworkPredictionWorldManager::ProduceIndependentTickInput()
{
	// Input
	const int32 DeltaSimMS = VariableTickState.Frames[VariableTickState.PendingFrame].DeltaMS;

	UE_NP_TRACE_PUSH_INPUT_FRAME(VariableTickState.PendingFrame);
	for (TUniquePtr<IInputService>& Ptr : Services.IndependentLocalInput.Array)
	{
		Ptr->ProduceInput(DeltaSimMS);
	}
}

// -------------------------------------------------------------------------
//	Local Independent Tick
// -------------------------------------------------------------------------
void UNetworkPredictionWorldManager::TickIndependentSimulations()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(NetworkPrediction::IndependentTick);

	FVariableTickState::FFrame& PendingFrameData = VariableTickState.Frames[VariableTickState.PendingFrame];

	// -------------------------------------------------------------------------
	// LocalTick
	// -------------------------------------------------------------------------

	FNetSimTimeStep Step = VariableTickState.GetNextTimeStep(PendingFrameData);
	FServiceTimeStep ServiceStep = VariableTickState.GetNextServiceTimeStep(PendingFrameData);
	UE_NP_TRACE_PUSH_TICK(Step.TotalSimulationTime, Step.StepMS, Step.Frame);

	for (TUniquePtr<ILocalTickService>& Ptr : Services.IndependentLocalTick.Array)
	{
		Ptr->Tick(Step, ServiceStep);
	}

	// -------------------------------------------------------------------------
	//	Remote Independent Tick
	// -------------------------------------------------------------------------
	for (TUniquePtr<IRemoteIndependentTickService>& Ptr : Services.IndependentRemoteTick.Array)
	{
		Ptr->Tick(CachedFrameDeltaTimeSeconds, &VariableTickState);
	}

	// Increment local PendingFrame and set (next) pending frame's TotalMS
	const int32 EndTotalSimTimeMS = PendingFrameData.TotalMS + PendingFrameData.DeltaMS;
	VariableTickState.Frames[++VariableTickState.PendingFrame].TotalMS = EndTotalSimTimeMS;
}

// -------------------------------------------------------------------------
// Interpolation
// -------------------------------------------------------------------------
void UNetworkPredictionWorldManager::RunInterpolation()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(NetworkPrediction::Interpolation);

	const float DeltaTimeSeconds = CachedFrameDeltaTimeSeconds;
	const float fEngineFrameDeltaTimeMS = DeltaTimeSeconds * 1000.f;

	if (Services.FixedInterpolate.Array.Num() > 0)
	{
		const int32 LatestRecvFrame = FMath::Max(FixedTickState.Interpolation.LatestRecvFrameAP, FixedTickState.Interpolation.LatestRecvFrameSP);
		if (LatestRecvFrame != INDEX_NONE)
		{
			// We want 100ms of buffered time. As long a actors replicate at >= 10hz, this is should be good
			// Its better to keep this simple with a single time rather than trying to coordinate lowest amount of buffered time
			// between all the registered instances in the different ModelDefs
			const int32 DesiredBufferedMS = Settings.FixedTickInterpolationBufferedMS;

			float InterpolateRate = 1.f;
			if (FixedTickState.Interpolation.ToFrame == INDEX_NONE)
			{
				const int32 NumBufferedFrames = LatestRecvFrame;
				const int32 BufferedMS = NumBufferedFrames * FixedTickState.FixedStepMS;

				//UE_LOGF(LogTemp, Warning, "BufferedMS: %d Frames: %d (No ToFrame)", BufferedMS, NumBufferedFrames);

				if (BufferedMS < DesiredBufferedMS)
				{
					// Not enough time buffered yet to start interpolating
					InterpolateRate = 0.f;
				}
				else
				{
					// Begin interpolation
					const int32 DesiredNumBufferedFrames = (DesiredBufferedMS / FixedTickState.FixedStepMS);
					FixedTickState.Interpolation.ToFrame = LatestRecvFrame - DesiredNumBufferedFrames;

					FixedTickState.Interpolation.PCT = 0.f;
					FixedTickState.Interpolation.AccumulatedTimeMS = 0.f;

					// We need to force a reconcile here since we suppress the call until interpolation starts
					for (TUniquePtr<IFixedInterpolateService>& Ptr : Services.FixedInterpolate.Array)
					{
						Ptr->Reconcile(&FixedTickState);
					}
				}
			}
			else
			{
				const int32 NumBufferedFrames = LatestRecvFrame - FixedTickState.Interpolation.ToFrame;
				const int32 BufferedMS = NumBufferedFrames * FixedTickState.FixedStepMS;

				//UE_LOGF(LogTemp, Warning, "BufferedMS: %d Frames: %d", BufferedMS, NumBufferedFrames);

				if (NumBufferedFrames <= 0)
				{
					InterpolateRate = 0.f;
				}
			}

			int32 AdvanceFrames = 0;
			if (InterpolateRate > 0.f)
			{
				const float fScaledDeltaTimeMS = (InterpolateRate * fEngineFrameDeltaTimeMS);

				FixedTickState.Interpolation.AccumulatedTimeMS += fScaledDeltaTimeMS;
				AdvanceFrames = (int32)FixedTickState.Interpolation.AccumulatedTimeMS / FixedTickState.FixedStepRealTimeMS;
				if (AdvanceFrames > 0)
				{
					FixedTickState.Interpolation.ToFrame += AdvanceFrames;
					FixedTickState.Interpolation.AccumulatedTimeMS -= (AdvanceFrames * FixedTickState.FixedStepRealTimeMS);
				}
				const float RawPCT = FixedTickState.Interpolation.AccumulatedTimeMS / (float)FixedTickState.FixedStepRealTimeMS;
				FixedTickState.Interpolation.PCT = FMath::Clamp<float>(RawPCT, 0.f, 1.f);
				npEnsureMsgf(FixedTickState.Interpolation.PCT >= 0.f && FixedTickState.Interpolation.PCT <= 1.f, TEXT("Interpolation PCT out of range. %f"), FixedTickState.Interpolation.PCT);

				const float PCTms = FixedTickState.Interpolation.PCT * (float)FixedTickState.FixedStepMS;
				FixedTickState.Interpolation.InterpolatedTimeMS = ((FixedTickState.Interpolation.ToFrame-1) * FixedTickState.FixedStepMS) + (int32)PCTms;

				//UE_LOGF(LogTemp, Warning, "[Interpolate] %ls Interpolating ToFrame %d. PCT: %.2f. Buffered: %d", *GetPathName(), FixedTickState.Interpolation.ToFrame, FixedTickState.Interpolation.PCT, FixedTickState.Interpolation.LatestRecvFrame - FixedTickState.Interpolation.ToFrame);

				{
					TRACE_CPUPROFILER_EVENT_SCOPE(NetworkPrediction::FinalizeFrame);
					for (TUniquePtr<IFixedInterpolateService>& Ptr : Services.FixedInterpolate.Array)
					{
						Ptr->FinalizeFrame(DeltaTimeSeconds, &FixedTickState);
					}
				}
			}
		}
	}

	if (Services.IndependentInterpolate.Array.Num() > 0)
	{
		const int32 DesiredBufferedMS = Settings.IndependentTickInterpolationBufferedMS;
		const int32 MaxBufferedMS = Settings.IndependentTickInterpolationMaxBufferedMS;

		if (VariableTickState.Interpolation.LatestRecvTimeMS > DesiredBufferedMS)
		{
			float InterpolationRate = 1.f;

			const int32 BufferedMS = VariableTickState.Interpolation.LatestRecvTimeMS - (int32)VariableTickState.Interpolation.fTimeMS;
			if (BufferedMS > MaxBufferedMS)
			{
				UE_LOGF(LogNetworkPrediction, Warning, "Independent Interpolation fell behind. BufferedMS: %d", BufferedMS);
				VariableTickState.Interpolation.fTimeMS = (float)(VariableTickState.Interpolation.LatestRecvTimeMS - DesiredBufferedMS);
			}
			else if (BufferedMS <= 0)
			{
				UE_LOGF(LogNetworkPrediction, Warning, "Independent Interpolation starved: %d", BufferedMS);
				InterpolationRate = 0.f;
			}

			if (InterpolationRate > 0.f)
			{
				const float fScaledDeltaTimeMS = (InterpolationRate * fEngineFrameDeltaTimeMS);
				VariableTickState.Interpolation.fTimeMS += fScaledDeltaTimeMS;
			}

			{
				TRACE_CPUPROFILER_EVENT_SCOPE(NetworkPrediction::FinalizeFrame);
				for (TUniquePtr<IIndependentInterpolateService>& Ptr : Services.IndependentInterpolate.Array)
				{
					Ptr->FinalizeFrame(DeltaTimeSeconds, &VariableTickState);
				}
			}
		}
	}
}

// -------------------------------------------------------------------------
//	Finalize
// -------------------------------------------------------------------------
void UNetworkPredictionWorldManager::FinalizeSimulations()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(NetworkPrediction::FinalizeFrame);

	const float DeltaTimeSeconds = CachedFrameDeltaTimeSeconds;

	const int32 FixedTotalSimTimeMS = FixedTickState.GetTotalSimTimeMS();
	const int32 FixedServerFrame = FixedTickState.PendingFrame + FixedTickState.Offset;
	for (TUniquePtr<IFinalizeService>& Ptr : Services.FixedFinalize.Array)
	{
		Ptr->FinalizeFrame(DeltaTimeSeconds, FixedServerFrame, FixedTotalSimTimeMS, FixedTickState.FixedStepMS);
	}

	if (Settings.bEnableFixedTickSmoothing)
	{
		for (TUniquePtr<IFixedSmoothingService>& Ptr : Services.FixedSmoothing.Array)
		{
			Ptr->FinalizeSmoothingFrame(&FixedTickState);
		}
	}

	const int32 IndependentTotalSimTimeMS = VariableTickState.Frames[VariableTickState.PendingFrame].TotalMS;
	const int32 IndependentFrame = VariableTickState.PendingFrame;
	for (TUniquePtr<IFinalizeService>& Ptr : Services.IndependentLocalFinalize.Array)
	{
		Ptr->FinalizeFrame(DeltaTimeSeconds, IndependentFrame, IndependentTotalSimTimeMS, 0);
	}

	for (TUniquePtr<IRemoteFinalizeService>& Ptr : Services.IndependentRemoteFinalize.Array)
	{
		Ptr->FinalizeFrame(DeltaTimeSeconds);
	}
}

// -------------------------------------------------------------------------
// Call server RPC (common)
// -------------------------------------------------------------------------
void UNetworkPredictionWorldManager::CallServerRPCs()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(NetworkPrediction::CallServerRPC);
	for (TUniquePtr<IServerRPCService>& Ptr : Services.ServerRPC.Array)
	{
		Ptr->CallServerRPC(CachedFrameDeltaTimeSeconds);
	}
}

ENetworkPredictionTickingPolicy UNetworkPredictionWorldManager::PreferredDefaultTickingPolicy() const
{
	return Settings.PreferredTickingPolicy;
}

TMap<FString, int32> UNetworkPredictionWorldManager::GetActiveSimulationCounts() const
{
	TMap<FString, int32> Counts;
	Services.ForEachDataStore([&Counts](const TCHAR* ModelDefName, int32 NumActiveInstances)
	{
		Counts.FindOrAdd(ModelDefName ? ModelDefName : TEXT("unnamed ModelDef")) += NumActiveInstances;
	});
	return Counts;
}

