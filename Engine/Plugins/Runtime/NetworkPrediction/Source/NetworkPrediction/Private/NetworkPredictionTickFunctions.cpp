// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NetworkPredictionTickFunctions.h"
#include "NetworkPredictionWorldManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NetworkPredictionTickFunctions)

// -----------------------------------------------------------------------------------------------
//	ProduceInput
// -----------------------------------------------------------------------------------------------

void FNetworkPredictionProduceInputTickFunction::ExecuteTick(float DeltaTime, ELevelTick TickType, ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent)
{
	if (UNetworkPredictionWorldManager* Manager = Target.Get())
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(NetworkPrediction::ProduceInputTick);

		// DeltaTime is the world's dilated and clamped delta, the same value OnWorldPreActorTick receives, so the two
		// tick phase modes advance the simulation by the same amount.
		Manager->ProduceInputPhase(DeltaTime);
	}
}

FString FNetworkPredictionProduceInputTickFunction::DiagnosticMessage()
{
	if (UNetworkPredictionWorldManager* Manager = Target.Get())
	{
		return Manager->GetPathName() + TEXT("[NetworkPredictionProduceInputTick]");
	}

	return TEXT("FNetworkPredictionProduceInputTickFunction[null]");
}

FName FNetworkPredictionProduceInputTickFunction::DiagnosticContext(bool bDetailed)
{
	if (bDetailed)
	{
		if (UNetworkPredictionWorldManager* Manager = Target.Get())
		{
			return FName(*FString::Printf(TEXT("NetworkPredictionProduceInputTickFunction/%s"), *Manager->GetPathName()));
		}
	}

	static const FName StaticContext(TEXT("NetworkPredictionProduceInputTickFunction"));
	return StaticContext;
}

// -----------------------------------------------------------------------------------------------
//	Simulation
// -----------------------------------------------------------------------------------------------

void FNetworkPredictionSimulationTickFunction::ExecuteTick(float DeltaTime, ELevelTick TickType, ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent)
{
	if (UNetworkPredictionWorldManager* Manager = Target.Get())
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(NetworkPrediction::SimulationTick);
		Manager->SimulationTickPhase(DeltaTime);
	}
}

FString FNetworkPredictionSimulationTickFunction::DiagnosticMessage()
{
	if (UNetworkPredictionWorldManager* Manager = Target.Get())
	{
		return Manager->GetPathName() + TEXT("[NetworkPredictionSimulationTick]");
	}

	return TEXT("FNetworkPredictionSimulationTickFunction[null]");
}

FName FNetworkPredictionSimulationTickFunction::DiagnosticContext(bool bDetailed)
{
	if (bDetailed)
	{
		if (UNetworkPredictionWorldManager* Manager = Target.Get())
		{
			return FName(*FString::Printf(TEXT("NetworkPredictionSimulationTickFunction/%s"), *Manager->GetPathName()));
		}
	}

	static const FName StaticContext(TEXT("NetworkPredictionSimulationTickFunction"));
	return StaticContext;
}

// -----------------------------------------------------------------------------------------------
//	FinalizeFrame
// -----------------------------------------------------------------------------------------------

void FNetworkPredictionFinalizeFrameTickFunction::ExecuteTick(float DeltaTime, ELevelTick TickType, ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent)
{
	if (UNetworkPredictionWorldManager* Manager = Target.Get())
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(NetworkPrediction::FinalizeFrameTick);
		Manager->FinalizeFramePhase(DeltaTime);
	}
}

FString FNetworkPredictionFinalizeFrameTickFunction::DiagnosticMessage()
{
	if (UNetworkPredictionWorldManager* Manager = Target.Get())
	{
		return Manager->GetPathName() + TEXT("[NetworkPredictionFinalizeFrameTick]");
	}

	return TEXT("FNetworkPredictionFinalizeFrameTickFunction[null]");
}

FName FNetworkPredictionFinalizeFrameTickFunction::DiagnosticContext(bool bDetailed)
{
	if (bDetailed)
	{
		if (UNetworkPredictionWorldManager* Manager = Target.Get())
		{
			return FName(*FString::Printf(TEXT("NetworkPredictionFinalizeFrameTickFunction/%s"), *Manager->GetPathName()));
		}
	}

	static const FName StaticContext(TEXT("NetworkPredictionFinalizeFrameTickFunction"));
	return StaticContext;
}
