// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/Backends/ChaosMoverBackendComponent.h"

#include "ChaosMover/ChaosMoverLog.h"
#include "MoverComponent.h"
#include "PBDRigidsSolver.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosMoverBackendComponent)

UChaosMoverBackendComponent::UChaosMoverBackendComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	bWantsInitializeComponent = true;
	bAutoActivate = true;
	InnerBackendClass = UChaosMoverBackend::StaticClass();

	if (Chaos::FPhysicsSolverBase::IsNetworkPhysicsPredictionEnabled())
	{
		SetIsReplicatedByDefault(/* bNewReplicates = */ true);

		UWorld* World = GetWorld();
		AActor* MyActor = GetOwner();
		if (MyActor && World && World->IsGameWorld() && (World->GetNetMode() != ENetMode::NM_Standalone))
		{
			if (MyActor->GetPhysicsReplicationMode() != EPhysicsReplicationMode::Resimulation)
			{
				MyActor->SetPhysicsReplicationMode(EPhysicsReplicationMode::Resimulation);
				UE_LOGF(LogChaosMover, Log, "ChaosMoverBackend: Setting Physics Replication Mode to Resimulation for %ls or movement will not replicate correctly", *GetNameSafe(MyActor));
			}
		}
	}
}

void UChaosMoverBackendComponent::InitializeComponent()
{
	Super::InitializeComponent();

	// The backend cannot exist without a mover to serve: every lifecycle call reaches GetMoverComponent(). Without one
	// no backend is created, and the other forwards in this class are no-ops on a null InnerBackend.
	UMoverComponent* MoverComp = GetOwner() ? GetOwner()->FindComponentByClass<UMoverComponent>() : nullptr;
	if (!ensureMsgf(MoverComp, TEXT("UChaosMoverBackendComponent on '%s' has no UMoverComponent on its owner; the ChaosMover backend will not be created."), *GetNameSafe(GetOwner())))
	{
		return;
	}

	if (!InnerBackend)
	{
		UClass* BackendClassToUse = InnerBackendClass ? InnerBackendClass.Get() : UChaosMoverBackend::StaticClass();
		InnerBackend = NewObject<UChaosMoverBackend>(this, BackendClassToUse, TEXT("ChaosMoverBackend"), RF_Transient);
	}

	InnerBackend->SetMoverComponent(MoverComp);
	if (PendingUpdatedObjectOverride)
	{
		// Must reach the backend before InitializeBackend, which reads the override to resolve the controlled body.
		InnerBackend->SetUpdatedObjectOverride(PendingUpdatedObjectOverride);
		PendingUpdatedObjectOverride = nullptr;
	}
	InnerBackend->InitializeBackend();
	InnerBackend->InitActorNetworkPhysics();
}

void UChaosMoverBackendComponent::UninitializeComponent()
{
	if (InnerBackend)
	{
		InnerBackend->UninitializeBackend();
	}
	Super::UninitializeComponent();
}

void UChaosMoverBackendComponent::BeginPlay()
{
	Super::BeginPlay();
	if (InnerBackend)
	{
		InnerBackend->StartBackend();
	}
}

void UChaosMoverBackendComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (InnerBackend)
	{
		InnerBackend->StopBackend(EndPlayReason);
	}
	Super::EndPlay(EndPlayReason);
}

bool UChaosMoverBackendComponent::IsAsync() const
{
	return InnerBackend ? InnerBackend->IsAsync() : false;
}

bool UChaosMoverBackendComponent::IsFixedDt() const
{
	return InnerBackend ? InnerBackend->IsFixedDt() : false;
}

bool UChaosMoverBackendComponent::ShouldResim() const
{
	return InnerBackend ? InnerBackend->ShouldResim() : IMoverBackendLiaisonInterface::ShouldResim();
}

float UChaosMoverBackendComponent::GetEventSchedulingMinDelaySeconds() const
{
	return InnerBackend ? InnerBackend->GetEventSchedulingMinDelaySeconds() : IMoverBackendLiaisonInterface::GetEventSchedulingMinDelaySeconds();
}

FMoverTime UChaosMoverBackendComponent::GetScheduledNetworkTime(const FMoverTime& Time) const
{
	return InnerBackend ? InnerBackend->GetScheduledNetworkTime(Time) : IMoverBackendLiaisonInterface::GetScheduledNetworkTime(Time);
}

double UChaosMoverBackendComponent::GetCurrentSimTimeMs()
{
	return InnerBackend ? InnerBackend->GetCurrentSimTimeMs() : 0.0;
}

int32 UChaosMoverBackendComponent::GetCurrentSimFrame()
{
	return InnerBackend ? InnerBackend->GetCurrentSimFrame() : 0;
}

void UChaosMoverBackendComponent::OnSimulationRollback(const FMoverSyncState& NewSyncState, const FMoverTimeStep& NewBaseTimeStep, const FMoverTimeStep& InPreRollbackTimeStep)
{
	if (InnerBackend)
	{
		InnerBackend->OnSimulationRollback(NewSyncState, NewBaseTimeStep, InPreRollbackTimeStep);
	}
}

void UChaosMoverBackendComponent::ResetSimulation()
{
	if (InnerBackend)
	{
		InnerBackend->ResetSimulation();
	}
}

FMoverTickFunctionRef UChaosMoverBackendComponent::FindTickFunction(EMoverTickPhase MoverTickPhase)
{
	return InnerBackend ? InnerBackend->FindTickFunction(MoverTickPhase) : FMoverTickFunctionRef();
}

void UChaosMoverBackendComponent::SetUpdatedObjectOverride(const TScriptInterface<IPhysicsBodyInstanceOwnerResolver>& InUpdatedObjectOverride)
{
	if (InnerBackend)
	{
		InnerBackend->SetUpdatedObjectOverride(InUpdatedObjectOverride);
	}
	else
	{
		PendingUpdatedObjectOverride = InUpdatedObjectOverride;
	}
}

IPhysicsBodyInstanceOwner* UChaosMoverBackendComponent::GetPhysicsBodyInstanceOwner() const
{
	return InnerBackend ? InnerBackend->GetPhysicsBodyInstanceOwner() : nullptr;
}

UChaosMoverSimulation* UChaosMoverBackendComponent::GetSimulation()
{
	return InnerBackend ? InnerBackend->GetSimulation() : nullptr;
}

const UChaosMoverSimulation* UChaosMoverBackendComponent::GetSimulation() const
{
	return InnerBackend ? InnerBackend->GetSimulation() : nullptr;
}

const FMoverTimeStep& UChaosMoverBackendComponent::GetPreRollbackTimeStep() const
{
	static const FMoverTimeStep DefaultTimeStep;
	return InnerBackend ? InnerBackend->GetPreRollbackTimeStep() : DefaultTimeStep;
}
