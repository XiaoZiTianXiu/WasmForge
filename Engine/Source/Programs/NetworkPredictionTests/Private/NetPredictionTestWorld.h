// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/EngineBaseTypes.h"
#include "NetworkPredictionConfig.h"

class UNetworkPredictionWorldManager;
class UNetworkPredictionSettingsObject;

namespace UE::Net::Private
{

struct FNetPredictionTestWorld
{
public:
	// InTickPhaseMode selects which of the world manager's entry points Tick() drives, so a scenario can be asserted
	// against both schedulers. The phases are called directly rather than through registered tick functions, because
	// registering those needs a UWorld with a tick task manager and this harness has neither.
	FNetPredictionTestWorld(UNetworkPredictionSettingsObject* Settings, ENetMode InNetMode, ENetworkPredictionTickPhaseMode InTickPhaseMode = ENetworkPredictionTickPhaseMode::UnifiedWorldPreActorTick);

	void PreTick(int32 FixedFrameRate);
	void Tick(int32 FixedFrameRate);

	UNetworkPredictionWorldManager* WorldManager = nullptr;

private:
	ENetMode NetMode;
};

}