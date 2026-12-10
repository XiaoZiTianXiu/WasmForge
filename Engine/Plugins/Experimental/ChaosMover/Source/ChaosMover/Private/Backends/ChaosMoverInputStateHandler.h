// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NetworkChaosMoverData.h"
#include "Physics/NetworkPhysicsComponent.h"
#include "UObject/WeakObjectPtr.h"

class UChaosMoverBackend;

// ChaosMover's implementation of TNetworkPhysicsInputState_Internal: the worker thread calls these five functions on
// every physics step to build and apply inputs and states, and they route straight to UChaosMoverSimulation. It is a
// standalone object rather than the backend or the simulation because the worker thread keeps a raw pointer to it,
// so it has to outlive any step still in flight when those UObjects are torn down; it reaches the backend through a
// weak pointer that each callback pins. Used by the entity path today.
//
// TODO: the actor path could use this handler too, through the TNetworkPhysicsInputState_Internal overload of
// UNetworkPhysicsComponent::CreateDataHistory instead of the legacy CreateDataHistory<FNetworkDataTraits>(UActorComponent*).
// That would remove the legacy route from ChaosMover: UE::ChaosMover::FNetworkDataTraits and the ApplyData / BuildData /
// ValidateData(UActorComponent*) overrides on FNetworkChaosMoverInputData and FNetworkChaosMoverStateData, which cast
// the component to UChaosMoverBackendComponent on the worker thread. Both paths would then share one dispatch to the
// simulation.
struct FChaosMoverInputStateHandler
	: public TNetworkPhysicsInputState_Internal<FNetworkChaosMoverInputData, FNetworkChaosMoverStateData>
{
	TWeakObjectPtr<UChaosMoverBackend> Backend;

	void BuildInput_Internal(FNetworkChaosMoverInputData& Input) const override;
	void ValidateInput_Internal(FNetworkChaosMoverInputData& Input) const override;
	void ApplyInput_Internal(const FNetworkChaosMoverInputData& Input) override;
	void BuildState_Internal(FNetworkChaosMoverStateData& State) const override;
	void ApplyState_Internal(const FNetworkChaosMoverStateData& State) override;
};
