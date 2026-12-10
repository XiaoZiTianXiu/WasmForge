// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Engine/EngineBaseTypes.h"
#include "NetworkPredictionConfig.h"
#include "Templates/SubclassOf.h"

#include "NetworkPredictionSettings.generated.h"

class ANetworkPredictionReplicatedManager;
class FProperty;
struct FPropertyChangedEvent;

USTRUCT(meta=(ShowOnlyInnerProperties, PythonType))
struct FNetworkPredictionSettings
{
	GENERATED_BODY()

	// Which ticking policy to use in cases where both are supported by the underlying simulation.
	UPROPERTY(config, EditAnywhere, Category = Global)
	ENetworkPredictionTickingPolicy PreferredTickingPolicy = ENetworkPredictionTickingPolicy::Fixed;

	// Replicated Manager class
	UPROPERTY(config, EditAnywhere, Category = Global)
	TSubclassOf<ANetworkPredictionReplicatedManager> ReplicatedManagerClassOverride;

	// ------------------------------------------------------------------------------------------

	// How the tick phases are scheduled within the game frame. This is resolved once when a world starts up,
	// so changing it while a world is running has no effect until that world is reloaded. Changing this from the
	// default is experimental.
	UPROPERTY(config, EditAnywhere, Category = TickConfiguration, meta=(Experimental))
	ENetworkPredictionTickPhaseMode TickPhaseMode = ENetworkPredictionTickPhaseMode::UnifiedWorldPreActorTick;

	// Tick group that produces the input cmd for the upcoming simulation step.
	// Must be <= SimulationTickGroup.
	UPROPERTY(config, EditAnywhere, Category = TickConfiguration, meta=(Experimental, EditCondition="TickPhaseMode==ENetworkPredictionTickPhaseMode::PhasedTickFunctions", EditConditionHides))
	TEnumAsByte<ETickingGroup> ProduceInputTickGroup = TG_PrePhysics;

	// Tick group that advances the simulation.
	// Must be >= ProduceInputTickGroup and <= FinalizeFrameTickGroup.
	UPROPERTY(config, EditAnywhere, Category = TickConfiguration, meta=(Experimental, EditCondition="TickPhaseMode==ENetworkPredictionTickPhaseMode::PhasedTickFunctions", EditConditionHides))
	TEnumAsByte<ETickingGroup> SimulationTickGroup = TG_PrePhysics;

	// Tick group that interpolates, finalizes the frame onto the drivers, and sends the server RPCs.
	// Must be >= SimulationTickGroup.
	UPROPERTY(config, EditAnywhere, Category = TickConfiguration, meta=(Experimental, EditCondition="TickPhaseMode==ENetworkPredictionTickPhaseMode::PhasedTickFunctions", EditConditionHides))
	TEnumAsByte<ETickingGroup> FinalizeFrameTickGroup = TG_PrePhysics;

	// Returns whether the configured tick groups keep the phases in their required relative order.
	bool AreTickGroupsCorrectlyOrdered() const
	{
		return ProduceInputTickGroup.GetValue() <= SimulationTickGroup.GetValue()
			&& SimulationTickGroup.GetValue() <= FinalizeFrameTickGroup.GetValue();
	}

	// ------------------------------------------------------------------------------------------

	// Frame rate to use when running Fixed Tick simulations. Note: Engine::FixedFrameRate will take precedence if Engine::bUseFixedFrameRate is enabled.
	UPROPERTY(config, EditAnywhere, Category = FixedTick)
	int32 FixedTickFrameRate = 60;

	// Default NetworkLOD for simulated proxy simulations.
	UPROPERTY(config, EditAnywhere, Category = FixedTick)
	ENetworkLOD SimulatedProxyNetworkLOD = ENetworkLOD::ForwardPredict;

	// If enabled, the fixed tick smoothing service will be active, allowing drivers to receive smoothly interpolated updates for any locally-simulated objects (including forward-predicted sim proxies).
	UPROPERTY(config, EditAnywhere, Category = FixedTick)
	bool bEnableFixedTickSmoothing = false;

	// ------------------------------------------------------------------------------------------

	// How much buffered time to keep for fixed ticking interpolated sims (client only).
	UPROPERTY(config, EditAnywhere, Category = Interpolation)
	int32 FixedTickInterpolationBufferedMS = 100;

	// How much buffered time to keep for fixed independent interpolated sims (client only).
	UPROPERTY(config, EditAnywhere, Category = Interpolation)
	int32 IndependentTickInterpolationBufferedMS = 100;

	// Max buffered time to keep for fixed independent interpolated sims (client only).
	UPROPERTY(config, EditAnywhere, Category = Interpolation)
	int32 IndependentTickInterpolationMaxBufferedMS = 250;

	// ------------------------------------------------------------------------------------------

	// Clients should send this number of most recent input commands together per update, for a Fixed Tick simulation
	UPROPERTY(config, EditAnywhere, Category = Input)
	int32 FixedTickInputSendCount = 6;

	// Clients should send this number of most recent input commands together per update, for an Independent Tick simulation
	UPROPERTY(config, EditAnywhere, Category = Input)
	int32 IndependentTickInputSendCount = 6;

	// Cap the number of remote input commands required to be buffered before resuming input consumption after a fault
	UPROPERTY(config, EditAnywhere, Category = Input)
	int32 MaximumRemoteInputFaultLimit = 6;
};

USTRUCT(meta=(ShowOnlyInnerProperties, PythonType))
struct FNetworkPredictionDevHUDItem
{
	GENERATED_BODY();

	UPROPERTY(config, EditAnywhere, Category = DevHUD)
	FString DisplayName;

	UPROPERTY(config, EditAnywhere, Category = DevHUD)
	FString ExecCommand;

	// Return to to level HUD menu after selecting this
	UPROPERTY(config, EditAnywhere, Category = DevHUD)
	bool bAutoBack = true;

	// only works in PIE
	UPROPERTY(config, EditAnywhere, Category = DevHUD)
	bool bRequirePIE = false;

	// only works in non PIE
	UPROPERTY(config, EditAnywhere, Category = DevHUD)
	bool bRequireNotPIE = false;
};

USTRUCT(meta=(ShowOnlyInnerProperties, PythonType))
struct FNetworkPredictionDevHUD
{
	GENERATED_BODY()

	UPROPERTY(config, EditAnywhere, Category = DevHUD)
	FString HUDName;

	UPROPERTY(config, EditAnywhere, Category = DevHUD, meta=(ShowOnlyInnerProperties))
	TArray<FNetworkPredictionDevHUDItem> Items;

	// only works in PIE
	UPROPERTY(config, EditAnywhere, Category = DevHUD)
	bool bRequirePIE = false;

	// only works in non PIE
	UPROPERTY(config, EditAnywhere, Category = DevHUD)
	bool bRequireNotPIE = false;
};


UCLASS(config=NetworkPrediction, defaultconfig, meta=(DisplayName="Network Prediction", PythonType))
class UNetworkPredictionSettingsObject : public UObject
{
	GENERATED_BODY()

public:

	UPROPERTY(config, EditAnywhere, Category = "Network Prediction", meta=(ShowOnlyInnerProperties))
	FNetworkPredictionSettings Settings;

	UPROPERTY(config, EditAnywhere, Category = DevHUD, meta=(ShowOnlyInnerProperties))
	TArray<FNetworkPredictionDevHUD> DevHUDs;

	virtual void PostInitProperties() override;
	virtual void PostReloadConfig(FProperty* PropertyThatWasLoaded) override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
	void WarnIfTickGroupsMisordered() const;
};
