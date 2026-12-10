// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Backends/MoverStandaloneLiaison.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Controller.h"
#include "MoverComponent.h"
#include "MoverSimulationExtension.h"
#include "KinematicActorSimulation.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MoverStandaloneLiaison)


UMoverStandaloneLiaisonComponent::UMoverStandaloneLiaisonComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
	PrimaryComponentTick.bCanEverTick = false;

	ProduceInputTickFunction.bCanEverTick = true;
	ProduceInputTickFunction.bStartWithTickEnabled = true;
	ProduceInputTickFunction.SetTickFunctionEnable(true);
	ProduceInputTickFunction.TickGroup = TG_PrePhysics;
	ProduceInputTickFunction.bAllowTickBatching = true;
	ProduceInputTickFunction.bRunOnAnyThread = bUseAsyncProduceInput;

	// Enabled at registration, once bUseAsyncMovementSimulationTick has its final value
	PreSimulateTickFunction.bCanEverTick = true;
	PreSimulateTickFunction.bStartWithTickEnabled = false;
	PreSimulateTickFunction.TickGroup = TG_PrePhysics;
	PreSimulateTickFunction.bRunOnAnyThread = false;
	PreSimulateTickFunction.bHighPriority = true;

	SimulateMovementTickFunction.bCanEverTick = true;
	SimulateMovementTickFunction.bStartWithTickEnabled = true;
	SimulateMovementTickFunction.SetTickFunctionEnable(true);
	SimulateMovementTickFunction.TickGroup = TG_PrePhysics;
	SimulateMovementTickFunction.bRunOnAnyThread = bUseAsyncMovementSimulationTick;
	SimulateMovementTickFunction.bHighPriority = true;

	ApplyStateTickFunction.bCanEverTick = true;
	ApplyStateTickFunction.bStartWithTickEnabled = true;
	ApplyStateTickFunction.SetTickFunctionEnable(true);
	ApplyStateTickFunction.TickGroup = TG_PrePhysics;
	ApplyStateTickFunction.bHighPriority = true;	

	bWantsInitializeComponent = true;
	bAutoActivate = true;
	SetIsReplicatedByDefault(false);

	SimulationClass = UKinematicActorSimulation::StaticClass();

	CurrentSimTimeMs = 0.0;
	CurrentSimFrame = 0;

}

double UMoverStandaloneLiaisonComponent::GetCurrentSimTimeMs()
{
	return CurrentSimTimeMs;
}

int32 UMoverStandaloneLiaisonComponent::GetCurrentSimFrame()
{
	return CurrentSimFrame;
}


bool UMoverStandaloneLiaisonComponent::ReadPendingSyncState(OUT FMoverSyncState& OutSyncState)
{
	{
		FRWScopeLock Lock(StateDataLock, SLT_ReadOnly);
		OutSyncState = CachedLastSyncState;
	}

	return true;
}

bool UMoverStandaloneLiaisonComponent::WritePendingSyncState(const FMoverSyncState& SyncStateToWrite)
{
	if (bIsInApplySimulationState)
	{
		UE_LOGF(LogMover, Log, "Attempted to WritePendingSyncState during ApplySimulationState. Skipping. (%ls)", *GetNameSafe(GetOwner()));
		return false;	// can't write to the sync state while it's being applied. Any changes from this will be overwritten anyway.
	}

	{
		FRWScopeLock Lock(StateDataLock, SLT_Write);
		CachedLastSyncState = SyncStateToWrite;
		bIsCachedStateDirty = true;
	}

	return true;
}

void UMoverStandaloneLiaisonComponent::ResetSimulation()
{ 
	if (Simulation)
	{
		Simulation->Uninit();
		Simulation = nullptr;
	}

	SetupSimulation();
}

void UMoverStandaloneLiaisonComponent::InitializeComponent()
{
	SetupSimulation();
	
	Super::InitializeComponent();
}

void UMoverStandaloneLiaisonComponent::UninitializeComponent()
{
	if (Simulation)
	{
		Simulation->Uninit();
		Simulation = nullptr;
	}
	
	MoverComp = nullptr;
	
	Super::UninitializeComponent();
}


void UMoverStandaloneLiaisonComponent::BeginPlay()
{
	Super::BeginPlay();

	UpdateSimulationTime();

	if (const AActor* OwnerActor = GetOwner())
	{
		ensureMsgf(OwnerActor->GetNetMode() == NM_Standalone, TEXT("UMoverStandaloneLiaisonComponent is only valid for use in Standalone projects. Movement will not work properly in networked play."));

		if (UMoverComponent* FoundMoverComp = OwnerActor->FindComponentByClass<UMoverComponent>())
		{
			MoverComp = FoundMoverComp;

			FRWScopeLock Lock(StateDataLock, SLT_Write);
			check(Simulation);
			Simulation->InitializeSimulationState(OUT CachedLastSyncState, OUT CachedLastAuxState);

			MoverComp->OnSimulationStateInitialized(CachedLastSyncState, CachedLastAuxState);

			bIsCachedStateDirty = true;
		}
		else
		{
			ensureMsgf(MoverComp, TEXT("Owning actor %s does not have a MoverComponent."), *GetNameSafe(GetOwner()));

			// Disable tick if we don't have mover for some reason..
			SetComponentTickEnabled(false);
			ProduceInputTickFunction.SetTickFunctionEnable(false);
			PreSimulateTickFunction.SetTickFunctionEnable(false);
			SimulateMovementTickFunction.SetTickFunctionEnable(false);
			ApplyStateTickFunction.SetTickFunctionEnable(false);
		}
	}
}

void UMoverStandaloneLiaisonComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Simulation)
	{
		Simulation->Uninit();
		Simulation = nullptr;
	}

	MoverComp = nullptr;

	Super::EndPlay(Reason);
}


FMoverTickFunctionRef UMoverStandaloneLiaisonComponent::FindTickFunction(EMoverTickPhase MoverTickPhase)
{
	FMoverTickFunctionRef FoundRef;

	switch (MoverTickPhase)
	{
		case EMoverTickPhase::ProduceInput:
			FoundRef.TickFunction = &ProduceInputTickFunction;
			break;

		case EMoverTickPhase::SimulateMovement:
			FoundRef.TickFunction = &SimulateMovementTickFunction;
			// When async simulation is enabled, OnPreSimulate runs in the pre-simulate tick, so anything ordered before the simulation must also
			// come before it. While it's disabled, the tick graph ignores it as a prerequisite.
			FoundRef.PrecedingTickFunction = &PreSimulateTickFunction;
			break;

		case EMoverTickPhase::ApplyState:
			FoundRef.TickFunction = &ApplyStateTickFunction;
			break;
			
		default:
			break;
	}

	if (FoundRef.TickFunction)
	{
		// This component owns its phase tick functions directly.
		FoundRef.Owner = this;
	}

	return FoundRef;
}

void UMoverStandaloneLiaisonComponent::AddTickDependency(UActorComponent* OtherComponent, EMoverTickDependencyOrder TickOrder, EMoverTickPhase TickPhase)
{
	ensure(OtherComponent);
	const FMoverTickFunctionRef PhaseRef = FindTickFunction(TickPhase);
	if (OtherComponent && PhaseRef.IsValid())
	{
		switch (TickOrder)
		{
			case EMoverTickDependencyOrder::After:
				PhaseRef.RemoveEarlierTickFunction(OtherComponent, OtherComponent->PrimaryComponentTick);
				PhaseRef.AddLaterTickFunction(OtherComponent->PrimaryComponentTick);
				break;
			case EMoverTickDependencyOrder::Before:
				PhaseRef.RemoveLaterTickFunction(OtherComponent->PrimaryComponentTick);
				PhaseRef.AddEarlierTickFunction(OtherComponent, OtherComponent->PrimaryComponentTick);
				break;
			
			default:
				break;
		}
	}
}

void UMoverStandaloneLiaisonComponent::SetUseAsyncProduceInput(bool bUseAsyncInputProduction)
{
	bUseAsyncProduceInput = bUseAsyncInputProduction;
	ProduceInputTickFunction.bRunOnAnyThread = bUseAsyncProduceInput;
}

bool UMoverStandaloneLiaisonComponent::GetUseAsyncProduceInput() const
{
	return bUseAsyncProduceInput;
}

void UMoverStandaloneLiaisonComponent::SetEnableProduceInput(bool bEnableInputProduction)
{
	ProduceInputTickFunction.SetTickFunctionEnable(bEnableInputProduction);
	ProduceInputTickFunction.bStartWithTickEnabled = bEnableInputProduction;

	if (HasBegunPlay())
	{
		if (!bEnableInputProduction && ProduceInputTickFunction.IsTickFunctionRegistered())
		{
			ProduceInputTickFunction.UnRegisterTickFunction();
		}
		else if (bEnableInputProduction && !ProduceInputTickFunction.IsTickFunctionRegistered())
		{
			const AActor* Owner = GetOwner();
			ULevel* ComponentLevel = (Owner ? Owner->GetLevel() : ToRawPtr(GetWorld()->PersistentLevel));
			ProduceInputTickFunction.RegisterTickFunction(ComponentLevel);
		}
	}
}

bool UMoverStandaloneLiaisonComponent::GetEnableProduceInput() const
{
	return ProduceInputTickFunction.IsTickFunctionEnabled();
}

void UMoverStandaloneLiaisonComponent::SetUseAsyncMovementSimulationTick(bool bUseAsyncMovementSim)
{
	bUseAsyncMovementSimulationTick = bUseAsyncMovementSim;
	SimulateMovementTickFunction.bRunOnAnyThread = bUseAsyncMovementSimulationTick;

	if (PreSimulateTickFunction.IsTickFunctionRegistered())
	{
		PreSimulateTickFunction.SetTickFunctionEnable(bUseAsyncMovementSimulationTick);
	}
}

bool UMoverStandaloneLiaisonComponent::GetUseAsyncMovementSimulationTick() const
{
	return bUseAsyncMovementSimulationTick;
}


void UMoverStandaloneLiaisonComponent::RegisterComponentTickFunctions(bool bRegister)
{
	Super::RegisterComponentTickFunctions(bRegister);

	if (bRegister)
	{
		if (SetupActorComponentTickFunction(&ProduceInputTickFunction))
		{
			// Set up tick dependencies so this order always holds true:
			//   1) Controller update, which triggers input events
			//   2) Mover input production for the next movement simulation step
			//   3) Perform simulation step to generate new state
			//   4) Apply new state to actor/components

			ProduceInputTickFunction.Target = this;

			// Input production should always wait for the controller update, and we will watch for controller changes
			if (APawn* OwnerPawn = Cast<APawn>(GetOwner()))
			{
				if (AController* OwnerController = OwnerPawn->GetController())
				{
					ProduceInputTickFunction.AddPrerequisite(OwnerController, OwnerController->PrimaryActorTick);
				}

				OwnerPawn->ReceiveControllerChangedDelegate.AddDynamic(this, &UMoverStandaloneLiaisonComponent::OnControllerChanged);
			}

			if (SetupActorComponentTickFunction(&SimulateMovementTickFunction))
			{
				SimulateMovementTickFunction.Target = this;
				SimulateMovementTickFunction.AddPrerequisite(this, this->ProduceInputTickFunction);

				// Always registered so that switching async simulation on or off only needs an enable toggle. While disabled, the tick graph
				// ignores it as a prerequisite and the simulation tick prepares itself.
				PreSimulateTickFunction.bStartWithTickEnabled = bUseAsyncMovementSimulationTick;
				if (SetupActorComponentTickFunction(&PreSimulateTickFunction))
				{
					PreSimulateTickFunction.Target = this;
					PreSimulateTickFunction.SetTickFunctionEnable(bUseAsyncMovementSimulationTick);
					PreSimulateTickFunction.AddPrerequisite(this, this->ProduceInputTickFunction);
					SimulateMovementTickFunction.AddPrerequisite(this, this->PreSimulateTickFunction);
				}

				if (SetupActorComponentTickFunction(&ApplyStateTickFunction))
				{
					ApplyStateTickFunction.Target = this;
					ApplyStateTickFunction.AddPrerequisite(this, this->SimulateMovementTickFunction);
				}
			}
		}
	}
	else
	{
		if (APawn* OwnerPawn = Cast<APawn>(GetOwner()))
		{
			if (AController* OwnerController = OwnerPawn->GetController())
			{
				ProduceInputTickFunction.RemovePrerequisite(OwnerController, OwnerController->PrimaryActorTick);
			}

			OwnerPawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &UMoverStandaloneLiaisonComponent::OnControllerChanged);
		}

		if (ProduceInputTickFunction.IsTickFunctionRegistered())
		{
			ProduceInputTickFunction.UnRegisterTickFunction();
		}

		if (PreSimulateTickFunction.IsTickFunctionRegistered())
		{
			PreSimulateTickFunction.UnRegisterTickFunction();
		}

		if (SimulateMovementTickFunction.IsTickFunctionRegistered())
		{
			SimulateMovementTickFunction.UnRegisterTickFunction();
		}


		if (ApplyStateTickFunction.IsTickFunctionRegistered())
		{
			ApplyStateTickFunction.UnRegisterTickFunction();
		}
	}
}


void UMoverStandaloneLiaisonComponent::SetupSimulation()
{
	MoverComp = GetOwner()->FindComponentByClass<UMoverComponent>();

	if (ensureMsgf(MoverComp, TEXT("Use of UMoverStandaloneLiaisonComponent requires a sibling UMoverComponent. No movement will occur.")))
	{
		Simulation = NewObject<UKinematicActorSimulation>(MoverComp, SimulationClass, *SimulationClass->GetName(), RF_Transient);

		UKinematicActorSimulation::FInitParams SimInitParams;

		if (MoverComp)
		{
			MoverComp->SetSimulation(*Simulation);

			SimInitParams.StartingMovementMode = MoverComp->StartingMovementMode;
			SimInitParams.World = GetWorld();
			SimInitParams.MoverComp = MoverComp;
			SimInitParams.UpdatedComp = MoverComp->GetUpdatedComponent();

			for (const TPair<FName, TObjectPtr<UBaseMovementMode>>& Element : MoverComp->MovementModes)
			{
				if (Element.Key != NAME_None && Element.Value.Get() != nullptr)
				{
					SimInitParams.ModesToRegister.Add(Element.Key, TWeakObjectPtr<UBaseMovementMode>(Element.Value.Get()));
				}
			}

			for (const TObjectPtr<UBaseMovementModeTransition>& Transition : MoverComp->Transitions)
			{
				if (Transition != nullptr)
				{
					SimInitParams.TransitionsToRegister.Add(TWeakObjectPtr<UBaseMovementModeTransition>(Transition.Get()));
				}
			}
		}

		Simulation->Init(SimInitParams);
	}
}


void UMoverStandaloneLiaisonComponent::UpdateSimulationTime()
{
	CurrentSimTimeMs = GetWorld()->GetTimeSeconds() * 1000.0;
	CurrentSimFrame = GFrameCounter;
}

void UMoverStandaloneLiaisonComponent::TickInputProduction(float DeltaSeconds)
{
	check(MoverComp);
	UpdateSimulationTime();

	const int32 DeltaTimeMs = DeltaSeconds * 1000.f;

	FMoverInputCmdContext InputCmd;
	{
		SCOPED_NAMED_EVENT(StandaloneMoverBackendLiaison_Tick_ProduceInput, FColor::Yellow);
		MoverComp->ProduceInput(DeltaTimeMs, OUT & LastProducedInputCmd);
	}
}

void UMoverStandaloneLiaisonComponent::TickPreSimulate(float DeltaSeconds)
{
	if (!MoverComp || !Simulation)
	{
		return;
	}

	SCOPED_NAMED_EVENT(StandaloneMoverBackendLiaison_Tick_PreSimulate, FColor::Cyan);
	PrepareSimulationTick(DeltaSeconds);
	PreparedSimulationFrame = GFrameCounter;
}

void UMoverStandaloneLiaisonComponent::TickMovementSimulation(float DeltaSeconds)
{
	check(Simulation);
	check(MoverComp);

	SCOPED_NAMED_EVENT(StandaloneMoverBackendLiaison_Tick_MovementSimulation, FColor::Blue);

	// The pre-simulate tick only runs while async simulation is enabled. Otherwise, prepare the tick here. Comparing frames rather than using a
	// flag means a preparation is never reused by a later frame, even if this tick didn't run on the frame it was made for.
	if (PreparedSimulationFrame != GFrameCounter)
	{
		PrepareSimulationTick(DeltaSeconds);
	}

	{
		SCOPED_NAMED_EVENT(StandaloneMoverBackendLiaison_Tick_SimulationOnly, FColor::Blue);
		Simulation->SimulationTick(WorkingTimeStep, WorkingStartData, OUT WorkingEndData);
	}

	// OnPostSimulate must run on the game thread, so when this tick is on a worker thread, ApplyState finishes it instead. Until then, the pending
	// sync state still holds the previous results.
	if (IsInGameThread())
	{
		FinishSimulationTick();
	}
	else
	{
		bHasPendingFinishSimulationTick = true;
	}
}

void UMoverStandaloneLiaisonComponent::PrepareSimulationTick(float DeltaSeconds)
{
	if (!GetEnableProduceInput())
	{
		// If input production is turned off, we need to update current time ourselves
		UpdateSimulationTime();
	}

	WorkingTimeStep = FMoverTimeStep();
	WorkingTimeStep.ServerFrame = CurrentSimFrame;
	WorkingTimeStep.BaseSimTimeMs = CurrentSimTimeMs;
	WorkingTimeStep.StepMs = DeltaSeconds * 1000.f;

	WorkingStartData.InputCmd = LastProducedInputCmd;

	WorkingEndData.InitForNewFrame();

	{
		FRWScopeLock Lock(StateDataLock, SLT_ReadOnly);
		WorkingStartData.SyncState = CachedLastSyncState;
		WorkingStartData.AuxState = CachedLastAuxState;
	}

	// This can only be off the game thread on the frame async simulation is switched on, before the pre-simulate tick has run. Skipping
	// OnPreSimulate (and its paired OnPostSimulate) for that one tick is better than calling it off the game thread. The simulation also keeps
	// its previous up direction for that tick.
	bHasCalledOnPreSimulate = IsInGameThread();
	if (bHasCalledOnPreSimulate)
	{
		MoverComp->OnPreSimulate(WorkingTimeStep, WorkingStartData);

		// Read after OnPreSimulate so changes made by its listeners apply to this tick
		Simulation->SetUpDirection(MoverComp->GetUpDirection());
	}
}

void UMoverStandaloneLiaisonComponent::FinishSimulationTick()
{
	if (bHasCalledOnPreSimulate)
	{
		MoverComp->OnPostSimulate(WorkingTimeStep, WorkingStartData, WorkingEndData);
	}

	if (Simulation->HasSimulationExtensions() ||
		!CachedLastSyncState.HasSameContents(WorkingEndData.SyncState) ||
		!WorkingEndData.MovementEndState.bEndedWithNoChanges)
	{
		FRWScopeLock Lock(StateDataLock, SLT_Write);
		CachedLastSyncState = WorkingEndData.SyncState;
		CachedLastAuxState = WorkingEndData.AuxState;
		bIsCachedStateDirty = true;
	}
}

void UMoverStandaloneLiaisonComponent::TickApplySimulationState(float DeltaSeconds)
{
	if (bHasPendingFinishSimulationTick)
	{
		bHasPendingFinishSimulationTick = false;
		FinishSimulationTick();
	}

	TGuardValue<bool> InApplySimulationState(bIsInApplySimulationState, true);

	{
		SCOPED_NAMED_EVENT(StandaloneMoverBackendLiaison_Tick_FinalizeFrame, FColor::Green);

		if (bIsCachedStateDirty)
		{
			bIsCachedStateDirty = false;
			MoverComp->FinalizeFrame(&CachedLastSyncState, &CachedLastAuxState);
		}
		else
		{
			MoverComp->FinalizeUnchangedFrame();
		}
	}
}

void UMoverStandaloneLiaisonComponent::OnControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
	if (OldController)
	{
		ProduceInputTickFunction.RemovePrerequisite(OldController, OldController->PrimaryActorTick);
	}

	if (NewController)
	{
		ProduceInputTickFunction.AddPrerequisite(NewController, NewController->PrimaryActorTick);
	}
}


// FMoverStandaloneProduceInputTickFunction ---------------------

void FMoverStandaloneProduceInputTickFunction::ExecuteTick(float DeltaTime, enum ELevelTick TickType, ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent)
{
	// ExecuteTickHelper does the null check
	UMoverStandaloneLiaisonComponent* TargetComp = Target.Get();
	FActorComponentTickFunction::ExecuteTickHelper(TargetComp, /*bTickInEditor=*/ false, DeltaTime, TickType, [TargetComp](float DilatedTime)
		{
			TargetComp->TickInputProduction(DilatedTime);
		});
}

FString FMoverStandaloneProduceInputTickFunction::DiagnosticMessage()
{
	return Target->GetFullName() + TEXT("[UMoverStandaloneLiaisonComponent::ProduceInputTick]");
}

FName FMoverStandaloneProduceInputTickFunction::DiagnosticContext(bool bDetailed)
{
	if (bDetailed)
	{
		return FName(*FString::Printf(TEXT("MoverStandaloneProduceInputTickFunction/%s"), *GetFullNameSafe(Target.Get())));
	}

	static const FName MoverStandaloneProduceInputTickFunctionFName(TEXT("MoverStandaloneProduceInputTickFunction"));
	return MoverStandaloneProduceInputTickFunctionFName;
}

// FMoverStandalonePreSimulateTickFunction ---------------------

void FMoverStandalonePreSimulateTickFunction::ExecuteTick(float DeltaTime, enum ELevelTick TickType, ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent)
{
	UMoverStandaloneLiaisonComponent* TargetComp = Target.Get();
	FActorComponentTickFunction::ExecuteTickHelper(TargetComp, /*bTickInEditor=*/ false, DeltaTime, TickType, [TargetComp](float DilatedTime)
		{
			TargetComp->TickPreSimulate(DilatedTime);
		});
}

FString FMoverStandalonePreSimulateTickFunction::DiagnosticMessage()
{
	return Target->GetFullName() + TEXT("[UMoverStandaloneLiaisonComponent::PreSimulate]");
}

FName FMoverStandalonePreSimulateTickFunction::DiagnosticContext(bool bDetailed)
{
	if (bDetailed)
	{
		return FName(*FString::Printf(TEXT("MoverStandalonePreSimulateTickFunction/%s"), *GetFullNameSafe(Target.Get())));
	}

	static const FName MoverStandalonePreSimulateTickFunctionFName(TEXT("MoverStandalonePreSimulateTickFunction"));
	return MoverStandalonePreSimulateTickFunctionFName;
}


// FMoverStandaloneSimulateMovementTickFunction ---------------------

void FMoverStandaloneSimulateMovementTickFunction::ExecuteTick(float DeltaTime, enum ELevelTick TickType, ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent)
{
	UMoverStandaloneLiaisonComponent* TargetComp = Target.Get();
	FActorComponentTickFunction::ExecuteTickHelper(TargetComp, /*bTickInEditor=*/ false, DeltaTime, TickType, [TargetComp](float DilatedTime)
		{
			TargetComp->TickMovementSimulation(DilatedTime);
		});
}

FString FMoverStandaloneSimulateMovementTickFunction::DiagnosticMessage()
{
	return Target->GetFullName() + TEXT("[UMoverStandaloneLiaisonComponent::SimulateMovement]");
}

FName FMoverStandaloneSimulateMovementTickFunction::DiagnosticContext(bool bDetailed)
{
	if (bDetailed)
	{
		return FName(*FString::Printf(TEXT("MoverStandaloneSimulateMovementTickFunction/%s"), *GetFullNameSafe(Target.Get())));
	}

	static const FName MoverStandaloneSimulateMovementTickFunctionFName(TEXT("MoverStandaloneSimulateMovementTickFunction"));
	return MoverStandaloneSimulateMovementTickFunctionFName;
}


// FMoverStandaloneApplyStateTickFunction ---------------------

void FMoverStandaloneApplyStateTickFunction::ExecuteTick(float DeltaTime, enum ELevelTick TickType, ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent)
{
	UMoverStandaloneLiaisonComponent* TargetComp = Target.Get();
	FActorComponentTickFunction::ExecuteTickHelper(TargetComp, /*bTickInEditor=*/ false, DeltaTime, TickType, [TargetComp](float DilatedTime)
		{
			TargetComp->TickApplySimulationState(DilatedTime);
		});
}

FString FMoverStandaloneApplyStateTickFunction::DiagnosticMessage()
{
	return Target->GetFullName() + TEXT("[UMoverStandaloneLiaisonComponent::ApplyState]");
}

FName FMoverStandaloneApplyStateTickFunction::DiagnosticContext(bool bDetailed)
{
	if (bDetailed)
	{
		return FName(*FString::Printf(TEXT("MoverStandaloneApplyStateTickFunction/%s"), *GetFullNameSafe(Target.Get())));
	}

	static const FName MoverStandaloneApplyStateTickFunctionFName(TEXT("MoverStandaloneApplyStateTickFunction"));
	return MoverStandaloneApplyStateTickFunctionFName;
}
