// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMoverInputStateHandler.h"

#include "ChaosMover/Backends/ChaosMoverBackend.h"
#include "UObject/StrongObjectPtr.h"

void FChaosMoverInputStateHandler::BuildInput_Internal(FNetworkChaosMoverInputData& Input) const
{
	if (TStrongObjectPtr<UChaosMoverBackend> PinnedBackend = Backend.Pin())
	{
		if (UChaosMoverSimulation* Sim = PinnedBackend->GetSimulation())
		{
			Sim->BuildNetInputData(Input.InputCmdContext);
		}
	}
}

void FChaosMoverInputStateHandler::ValidateInput_Internal(FNetworkChaosMoverInputData& /*Input*/) const
{
	// No-op: ChaosMover accepts inputs from clients as-is.
}

void FChaosMoverInputStateHandler::ApplyInput_Internal(const FNetworkChaosMoverInputData& Input)
{
	if (TStrongObjectPtr<UChaosMoverBackend> PinnedBackend = Backend.Pin())
	{
		if (UChaosMoverSimulation* Sim = PinnedBackend->GetSimulation())
		{
			Sim->ApplyNetInputData(Input.InputCmdContext);
		}
	}
}

void FChaosMoverInputStateHandler::BuildState_Internal(FNetworkChaosMoverStateData& State) const
{
	if (TStrongObjectPtr<UChaosMoverBackend> PinnedBackend = Backend.Pin())
	{
		if (UChaosMoverSimulation* Sim = PinnedBackend->GetSimulation())
		{
			Sim->BuildNetStateData(State.SyncState);
		}
	}
}

void FChaosMoverInputStateHandler::ApplyState_Internal(const FNetworkChaosMoverStateData& State)
{
	if (TStrongObjectPtr<UChaosMoverBackend> PinnedBackend = Backend.Pin())
	{
		if (UChaosMoverSimulation* Sim = PinnedBackend->GetSimulation())
		{
			Sim->ApplyNetStateData(State.SyncState);
		}
	}
}
