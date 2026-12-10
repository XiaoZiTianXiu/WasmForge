// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/Set.h"
#include "CoreMinimal.h"
#include "InstanceDataTypes.h"
#include "InstancedStaticMeshDelegates.h"
#include "Delegates/IDelegateInstance.h"
#include "Iris/ReplicationSystem/NetRefHandle.h"
#include "Net/Core/Connection/ConnectionHandle.h"
#include "MassCharacterClientConfig.h"
#include "MassCharacterComponent.h"
#include "MassCharacterTypes.h"
#include "MassSubsystemBase.h"
#include "MassRepresentationSubsystem.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "MassCharacterSubsystem.generated.h"

#define UE_API MASSCHARACTERSRUNTIME_API

class APlayerController;
class UReplicationSystem;
class UMassSpawnerSubsystem;
class UMassSimulationSubsystem;
class ACharacter;
class UMassCharacterPawnReplicationFilterProcessor;

/**
 *
 */
UCLASS(MinimalAPI)
class UMassCharacterSubsystem : public UMassRepresentationSubsystem
{
	GENERATED_BODY()

public:
	FMassEntityTemplateID RegisterCharacterComponent(UMassCharacterComponent* CharacterComponent);
	void UnregisterCharacterComponent(UMassCharacterComponent* CharacterComponent);

	void NotifyCharacterComponentReplicated(UMassCharacterComponent* CharacterComponent);
	void NotifyCharacterComponentDestroyed(const UMassCharacterComponent* CharacterComponent);
	bool IsPawnLocallySpawnedForEntity(FMassNetworkID EntityNetID) const;
	bool IsPawnVisualizationReadyForEntity(FMassNetworkID EntityNetID) const;
	void SetPawnVisualizationEnabledForEntity(FMassNetworkID EntityNetID, bool bVisible);
	bool IsPawnVisualizationEnabledForEntity(FMassNetworkID EntityNetID) const;
	ACharacter* GetPawnForEntity(FMassNetworkID EntityNetID) const;

	// Combined single-lookup version: checks readiness, sets mesh visibility, and returns the spawned pawn.
	// Returns true and sets OutPawn if visualization is ready; returns false (OutPawn = nullptr) otherwise.
	// Prefer this over calling IsPawnVisualizationReadyForEntity + SetPawnVisualizationEnabledForEntity + GetPawnForEntity separately.
	bool UpdatePawnVisualizationStatus(FMassNetworkID EntityNetID, ACharacter*& OutPawn);

	// Client-side suppression of the Mass entity's local visualization (ISM/ISKM instance).
	// Set true when game code is providing its own visual for the underlying pawn (e.g. a local
	// ragdoll on death) and the Mass instance would otherwise double up. The visualization processor
	// honors this on its next tick, tearing down any existing skinned-mesh instance.
	UE_API void SetLocalVisualizationDisabledForEntity(FMassNetworkID EntityNetID, bool bDisabled);
	UE_API bool IsLocalVisualizationDisabledForEntity(FMassNetworkID EntityNetID) const;

	FTransform GetSpawnedPawnTransformForEntity(FMassNetworkID EntityNetID) const;

	void SetPawnReplicatedToConnection(UE::Net::FNetRefHandle NetRefHandle, uint32 ConnectionId, bool bShouldReplicate);

	struct FPawnReplicationUpdateInfo
	{
		UE::Net::FNetRefHandle NetRefHandle;
		uint32 ConnectionId;
		bool bShouldReplicate;
	};
	const TArray<FPawnReplicationUpdateInfo>& GetPendingPawnReplicationUpdateInfos();
	void ClearPendingPawnReplicationUpdateInfos();
	
	void RegisterForIrisFilter(const UMassCharacterComponent* Component, UReplicationSystem* ReplicationSystem) const;

	bool MakeSkinnedMeshVisualizationDescFromDataAsset(const UMassCharacterISKMDataAsset* InDataAsset, FSkinnedMeshInstanceVisualizationDesc& OutDesc);

	/** Server-side. Clamps Config against the per-trait ranges and replaces the (PC, prefix) entry.
	 *  bOptedIn OFF->ON transitions are recorded for ConsumePendingReplicationInit. */
	UE_API void SetClientConfig(APlayerController* PC, FName CVarPrefix, const FMassCharacterClientConfig& Config);

	/** False signals "use trait fallback values, treat bOptedIn as false". */
	UE_API bool TryGetClientConfig(const APlayerController* PC, FName CVarPrefix, FMassCharacterClientConfig& OutConfig) const;

	/** Returns true exactly once per OFF->ON bOptedIn transition for (PC, prefix). */
	UE_API bool ConsumePendingReplicationInit(APlayerController* PC, FName CVarPrefix);

protected:

	// USubsystem BEGIN
	UE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	UE_API virtual void PostInitialize() override;
	UE_API virtual void Deinitialize() override;
	// USubsystem END

	void OnProcessingPhaseStarted(const float DeltaSeconds, const EMassProcessingPhase Phase);

private:
	// The replication filter processor consumes ConnectionId-keyed cleanup state queued here.
	friend class UMassCharacterPawnReplicationFilterProcessor;

	/** Called every PrePhysics tick. Resubscribes and full-resets on RepSystem create/destroy/recreate. */
	void SyncReplicationSystemSubscription();
	/** Cleans up subscription state when the current ReplicationSystem is being abandoned (destroyed, swapped, or torn down). */
	void UnsubscribeFromReplicationSystem();
	/** Subscribes to a freshly-discovered ReplicationSystem so we receive connection-removed events. */
	void SubscribeToReplicationSystem(UReplicationSystem* RepSystem);
	/** Handler invoked by Iris when a parent connection is removed. Strips queued replication updates
	 *  synchronously and queues per-entity cleanup for the next processor tick. */
	void HandleIrisConnectionRemoved(UE::Net::FConnectionHandle ConnectionHandle);

	/** Connection IDs that need per-entity PawnSpawnTime / OwningConnectionId cleanup on the next processor tick. */
	const TSet<uint32>& GetPendingConnectionRemovals() const;
	void ClearPendingConnectionRemovals();

	/** True when the ReplicationSystem was destroyed/recreated since the last processor tick. */
	bool IsFullResetPending() const;
	void ClearFullResetPending();

	TMap<FMassEntityTemplateID, TArray<UMassCharacterComponent*>> PendingCharacterEntities;
	
	TSharedPtr<FMassEntityManager> EntityManager;
	
	UPROPERTY(Transient)
	TObjectPtr<UMassSpawnerSubsystem> SpawnerSystem;

	UPROPERTY(Transient)
	TObjectPtr<UMassSimulationSubsystem> SimulationSystem;

	TMap<FMassNetworkID, TWeakObjectPtr<UMassCharacterComponent>> ReplicatedPawns;

	// Client-side NetIDs whose Mass visualization is currently suppressed by game code. The flag
	// outlives the owning character component (the pawn can be locally destroyed before the Mass
	// entity is); entries are cleared by UMassCharacterVisualizationInstanceRemover when the
	// underlying Mass entity is finally destroyed.
	TSet<FMassNetworkID> LocallyDisabledVisualizations;

	void HandlePendingInitialization();
	

	TArray<FPawnReplicationUpdateInfo> PendingPawnReplicationUpdateInfos;

	// Iris connection IDs that need per-entity PawnSpawnTime / OwningConnectionId cleanup on the next processor tick.
	TSet<uint32> PendingConnectionRemovals;

	// Handle for our subscription to UReplicationSystem::OnConnectionRemoved.
	FDelegateHandle ConnectionRemovedHandle;

	// The ReplicationSystem we subscribed to. Used to detect destroy/recreate (e.g. RestartIrisSystem,
	// TryUpgradeNetworkFeatures, hotfix flows) so we can resubscribe and trigger a full state reset.
	TWeakObjectPtr<UReplicationSystem> SubscribedReplicationSystem;

	// Set when the ReplicationSystem was destroyed/recreated. Processor consumes this on next tick.
	bool bFullResetPending = false;

	// Outer key PC, inner key cvar prefix. Per-prefix RPCs merge into the inner map without
	// disturbing other prefixes.
	TMap<TWeakObjectPtr<APlayerController>, TMap<FName, FMassCharacterClientConfig>> ClientConfigs;

	// One-shot flags for OFF->ON bOptedIn transitions; the filter processor consumes them to flush
	// bypass-mode state on the first opted-in tick.
	TMap<TWeakObjectPtr<APlayerController>, TSet<FName>> PendingReplicationInit;
};

template<>
struct TMassExternalSubsystemTraits<UMassCharacterSubsystem>
{
	enum
	{
		GameThreadOnly = true,
		ThreadSafeWrite = false,
	};
};

#undef UE_API
