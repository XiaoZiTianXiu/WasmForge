// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/EngineBaseTypes.h"
#include "UObject/WeakObjectPtr.h"

#include "NetworkPredictionTickFunctions.generated.h"

class UNetworkPredictionWorldManager;

// These tick functions only exist in ENetworkPredictionTickPhaseMode::PhasedTickFunctions. They give each
// phase its own node in the tick graph so that other systems can declare tick prerequisites against a specific
// phase, which is impossible when the phases run from FWorldDelegates::OnWorldPreActorTick. Each one is owned by
// the UNetworkPredictionWorldManager and simply forwards to the matching phase function on it.
//
// The phases must run in the order ProduceInput -> Simulation -> FinalizeFrame. The manager enforces this with
// tick prerequisites, so sharing a tick group between phases is legal.

/** Produces the input cmds that the upcoming simulation steps will consume. */
USTRUCT()
struct FNetworkPredictionProduceInputTickFunction : public FTickFunction
{
	GENERATED_BODY()

	TWeakObjectPtr<UNetworkPredictionWorldManager> Target;

	virtual void ExecuteTick(float DeltaTime, ELevelTick TickType, ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent) override;
	virtual FString DiagnosticMessage() override;
	virtual FName DiagnosticContext(bool bDetailed) override;
};

template<>
struct TStructOpsTypeTraits<FNetworkPredictionProduceInputTickFunction> : public TStructOpsTypeTraitsBase2<FNetworkPredictionProduceInputTickFunction>
{
	enum
	{
		WithCopy = false
	};
};

/** Advances the fixed and independent simulations. */
USTRUCT()
struct FNetworkPredictionSimulationTickFunction : public FTickFunction
{
	GENERATED_BODY()

	TWeakObjectPtr<UNetworkPredictionWorldManager> Target;

	virtual void ExecuteTick(float DeltaTime, ELevelTick TickType, ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent) override;
	virtual FString DiagnosticMessage() override;
	virtual FName DiagnosticContext(bool bDetailed) override;
};

template<>
struct TStructOpsTypeTraits<FNetworkPredictionSimulationTickFunction> : public TStructOpsTypeTraitsBase2<FNetworkPredictionSimulationTickFunction>
{
	enum
	{
		WithCopy = false
	};
};

/** Interpolates, pushes the new simulation state out to the drivers, and sends the server RPCs. */
USTRUCT()
struct FNetworkPredictionFinalizeFrameTickFunction : public FTickFunction
{
	GENERATED_BODY()

	TWeakObjectPtr<UNetworkPredictionWorldManager> Target;

	virtual void ExecuteTick(float DeltaTime, ELevelTick TickType, ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent) override;
	virtual FString DiagnosticMessage() override;
	virtual FName DiagnosticContext(bool bDetailed) override;
};

template<>
struct TStructOpsTypeTraits<FNetworkPredictionFinalizeFrameTickFunction> : public TStructOpsTypeTraitsBase2<FNetworkPredictionFinalizeFrameTickFunction>
{
	enum
	{
		WithCopy = false
	};
};
