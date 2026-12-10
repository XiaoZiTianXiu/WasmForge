// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MoverSimulationExtension.h"

/**
 * Syncs the graph step runner state between the Mover sync state and the simulation host, for hosts that use sync
 * state storage (UsesSyncStateStorage returns true). Pre-step exposes the sync state entries as the previous step
 * state and clears the step state. Post-step writes what the step produced into the sync state.
 */
class MOVERANIMNEXT_API FUAFMoverSyncStateSyncExtension : public IMoverSimulationExtension
{
public:
	virtual void OnPreStep(FMoverPreStepContext& Context) const override;
	virtual void OnPostStep(FMoverPostStepContext& Context) const override;
};
