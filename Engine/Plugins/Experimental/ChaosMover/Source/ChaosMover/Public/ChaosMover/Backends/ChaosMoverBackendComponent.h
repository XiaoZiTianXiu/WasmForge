// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ChaosMover/Backends/ChaosMoverBackend.h"

#include "ChaosMoverBackendComponent.generated.h"

// Thin UActorComponent adapter for the registered actor-component path.
// Creates and owns a UChaosMoverBackend and forwards all lifecycle calls and
// IMoverBackendLiaisonInterface methods to it.
UCLASS(MinimalAPI)
class UChaosMoverBackendComponent : public UActorComponent, public IMoverBackendLiaisonInterface
{
	GENERATED_BODY()

public:
	CHAOSMOVER_API UChaosMoverBackendComponent();

	CHAOSMOVER_API virtual void InitializeComponent() override;
	CHAOSMOVER_API virtual void UninitializeComponent() override;
	CHAOSMOVER_API virtual void BeginPlay() override;
	CHAOSMOVER_API virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// IMoverBackendLiaisonInterface
	CHAOSMOVER_API virtual bool IsAsync() const override;
	CHAOSMOVER_API virtual bool IsFixedDt() const override;
	CHAOSMOVER_API virtual bool ShouldResim() const override;
	CHAOSMOVER_API virtual float GetEventSchedulingMinDelaySeconds() const override;
	CHAOSMOVER_API virtual FMoverTime GetScheduledNetworkTime(const FMoverTime& Time) const override;
	CHAOSMOVER_API virtual double GetCurrentSimTimeMs() override;
	CHAOSMOVER_API virtual int32 GetCurrentSimFrame() override;

	CHAOSMOVER_API virtual void OnSimulationRollback(const FMoverSyncState& NewSyncState, const FMoverTimeStep& NewBaseTimeStep, const FMoverTimeStep& InPreRollbackTimeStep) override;
	CHAOSMOVER_API virtual void ResetSimulation() override;
	CHAOSMOVER_API virtual FMoverTickFunctionRef FindTickFunction(EMoverTickPhase MoverTickPhase) override;

	CHAOSMOVER_API void SetUpdatedObjectOverride(const TScriptInterface<IPhysicsBodyInstanceOwnerResolver>& InUpdatedObjectOverride);

	// Game-thread access to the controlled body's owner, including any updated object override. Forwards to the
	// inner backend; null before InitializeComponent.
	CHAOSMOVER_API IPhysicsBodyInstanceOwner* GetPhysicsBodyInstanceOwner() const;

	CHAOSMOVER_API UChaosMoverSimulation* GetSimulation();
	CHAOSMOVER_API const UChaosMoverSimulation* GetSimulation() const;

	// The inner backend's last forward-simulated time step before the latest rollback; a default step when there is no
	// backend.
	CHAOSMOVER_API const FMoverTimeStep& GetPreRollbackTimeStep() const;

	UChaosMoverBackend* GetInnerBackend() const { return InnerBackend; }

protected:
	// Override handed to SetUpdatedObjectOverride before InitializeComponent created the inner backend; applied to it
	// as soon as it exists, so callers can set the override from the owning actor's construction or pre-init.
	UPROPERTY(Transient)
	TScriptInterface<IPhysicsBodyInstanceOwnerResolver> PendingUpdatedObjectOverride;

	// Class of the backend this component creates in InitializeComponent. A subclass of this component sets it in its
	// constructor to run a UChaosMoverBackend subclass (custom SimulationClass, physics creation, input generation).
	UPROPERTY(EditDefaultsOnly, Category = "ChaosMover")
	TSubclassOf<UChaosMoverBackend> InnerBackendClass;

	UPROPERTY(Transient)
	TObjectPtr<UChaosMoverBackend> InnerBackend;
};
