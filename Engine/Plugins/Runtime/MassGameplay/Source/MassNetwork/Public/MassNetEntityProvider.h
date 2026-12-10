// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "MassNetEntityProvider.generated.h"

struct FMassNetworkID;
struct FMassEntityHandle;

UINTERFACE(MinimalAPI)
class UMassNetEntityProvider : public UInterface
{
	GENERATED_BODY()
};

/**
 * Implemented by net-side subsystems that can resolve a FMassNetworkID to a FMassEntityHandle.
 *
 * Implementers register with UMassNetworkSubsystem on Initialize; consumers query the registry
 * rather than depending on any concrete provider directly.
 *
 * Staleness gating (mapping a removed-then-re-added NetID correctly) is each provider's internal
 * concern; the interface only exposes the resolved-handle query.
 */
class IMassNetEntityProvider
{
	GENERATED_BODY()

public:
	/**
	 * Resolve a NetID to a client-side FMassEntityHandle. Returns an invalid handle if this
	 * provider has no current binding for the NetID (caller should iterate other providers).
	 */
	virtual FMassEntityHandle FindEntityByNetID(FMassNetworkID NetID) const = 0;
};
