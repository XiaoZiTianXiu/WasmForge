// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NetPredictionTestWorld.h"
#include "NetworkPredictionWorldManager.h"

namespace UE::Net::Private
{

FNetPredictionTestWorld::FNetPredictionTestWorld(UNetworkPredictionSettingsObject* Settings, ENetMode InNetMode, ENetworkPredictionTickPhaseMode InTickPhaseMode)
	: NetMode(InNetMode)
{
	WorldManager = NewObject<UNetworkPredictionWorldManager>();
	if (Settings)
	{
		WorldManager->SyncNetworkPredictionSettings(Settings);
	}

	// Initialize() is what normally latches this, but it needs a real world and subsystem collection and this harness
	// has neither. Writing it directly keeps GetTickPhaseMode() agreeing with the entry points Tick() actually drives.
	WorldManager->ResolvedTickPhaseMode = InTickPhaseMode;
}

void FNetPredictionTestWorld::PreTick(int32 FixedFrameRate)
{
	checkf(FixedFrameRate > 0, TEXT("FixedFrameRate must be > 0"));
	WorldManager->OnWorldPreTick_Internal(1.0f / FixedFrameRate, FixedFrameRate);
}

void FNetPredictionTestWorld::Tick(int32 FixedFrameRate)
{
	checkf(FixedFrameRate > 0, TEXT("FixedFrameRate must be > 0"));
	if (NetMode == NM_Client)
	{
		WorldManager->ReconcileSimulationsPostNetworkUpdate_Internal();
	}

	const float DeltaTimeSeconds = 1.0f / FixedFrameRate;

	if (WorldManager->GetTickPhaseMode() == ENetworkPredictionTickPhaseMode::UnifiedWorldPreActorTick)
	{
		WorldManager->BeginNewSimulationFrame_Internal(DeltaTimeSeconds);
	}
	else
	{
		// Drives the phases in the order the registered tick functions would, passing the delta the way those tick
		// functions pass the one the engine hands them.
		//
		// Note this cannot catch a raw-versus-dilated delta mismatch: there is no UWorld here applying time dilation or
		// frame time clamping, so both tick phase modes see the same number by construction. Confirming the phases
		// advance in step with a dilated world needs PIE.
		WorldManager->ProduceInputPhase(DeltaTimeSeconds);
		WorldManager->SimulationTickPhase(DeltaTimeSeconds);
		WorldManager->FinalizeFramePhase(DeltaTimeSeconds);
	}
}

}