// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "MassCommonTypes.h"
#include "Mass/EntityHandle.h"
#include "UObject/ScriptInterface.h"
#include "Delegates/Delegate.h"
#include "MassNetworkSubsystem.generated.h"

#define UE_API MASSNETWORK_API

class IMassNetEntityProvider;

DECLARE_LOG_CATEGORY_EXTERN(LogMassNetwork, Log, All);

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnMassNetEntityBound, FMassNetworkID, FMassEntityHandle);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnMassNetEntityUnbound, FMassNetworkID, FMassEntityHandle);

/**
 * Central coordinator for FMassNetworkID -> FMassEntityHandle resolution.
 *
 * Holds a list of registered IMassNetEntityProvider implementations and forwards
 * FindEntityByNetID queries to them. Owns the canonical OnEntityBound / OnEntityUnbound delegates
 * that consumers subscribe to; providers call NotifyEntity* after their internal staleness gates
 * accept a bind / unbind.
 *
 * Invariant: at any given time, at most one registered provider holds a binding for a given
 * NetID. Lookups are first-hit-wins and the iteration order is registration order; if two
 * providers ever claim the same NetID simultaneously the result is order-dependent.
 */
UCLASS(MinimalAPI)
class UMassNetworkSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	//~ USubsystem
	UE_API virtual void Deinitialize() override;
	UE_API virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	//~ End USubsystem

	// - Provider registry -

	/** Register a provider for NetID -> Entity resolution. Typically called from a provider's
	 *  Initialize. Idempotent; duplicate registrations are deduped. */
	UE_API void RegisterProvider(TScriptInterface<IMassNetEntityProvider> Provider);

	/** Unregister a provider. Typically called from a provider's Deinitialize. */
	UE_API void UnregisterProvider(TScriptInterface<IMassNetEntityProvider> Provider);

	/** First-hit-wins NetID -> Entity lookup. Iterates registered providers in registration order. */
	UE_API FMassEntityHandle FindEntityByNetID(FMassNetworkID NetID) const;

	// - Bind / Unbind notification -

	/** Providers call this after their internal staleness gate accepts a NetID -> Entity bind.
	 *  Fires OnEntityBound. */
	UE_API void NotifyEntityBound(FMassNetworkID NetID, FMassEntityHandle Entity);

	/** Mirror of NotifyEntityBound for unbind / removal. */
	UE_API void NotifyEntityUnbound(FMassNetworkID NetID, FMassEntityHandle Entity);

	// - Bind / Unbind events -

	FOnMassNetEntityBound   OnEntityBound;
	FOnMassNetEntityUnbound OnEntityUnbound;

	// - Server-side NetID generation -

	/**
	 * Process-global monotonically-increasing NetID counter. Despite living on a UWorldSubsystem
	 * the counter itself is process-scoped (a class-static); the function is a static member only
	 * for grouping. Single-threaded today (called from the GT MassNetworkIDFragmentInitializer
	 * observer); not safe for cross-thread generation.
	 */
	static UE_API FMassNetworkID GetNextAvailableMassNetID();

private:
	UPROPERTY(Transient)
	TArray<TScriptInterface<IMassNetEntityProvider>> RegisteredProviders;

	/** Process-global. Header-declared class-static so the linker emits a single definition. */
	static UE_API uint32 CurrentNetMassCounter;
};

#undef UE_API
