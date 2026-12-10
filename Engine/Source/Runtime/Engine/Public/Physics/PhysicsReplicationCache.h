// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	PhysicsReplicationCache.h
	Cache physics state from PT on GT for actors using physics replication.
=============================================================================*/

#pragma once

#include "Chaos/SimCallbackObject.h"
#include "Engine/ReplicatedState.h"
#include "Physics/PhysicsInterfaceDeclares.h"
#include "PhysicsReplicationInterface.h"

class FPhysScene_Chaos;
class UPrimitiveComponent;
class FPhysicsReplicationCacheAsync;

// -------------- Game Thread --------------

class FPhysicsReplicationCache
{
public:
	FPhysicsReplicationCache(FPhysScene_Chaos* InPhysicsScene);

	virtual ~FPhysicsReplicationCache();

	/** Get cached state for replication */
	const FRigidBodyState* GetStateFromReplicationCache(UPrimitiveComponent* RootComponent, int32& OutSolverFrame);

	/** Get cached state for replication */
	const FRigidBodyState* GetStateFromReplicationCache(Chaos::FPhysicsObjectHandle PhysicsObject, int32& OutSolverFrame);

	/** Register a component for physics replication state caching, the component will unregister automatically if cache is not accessed within time limit set by CVar: np2.ReplicationCache.LingerForNSeconds */
	void RegisterForReplicationCache(UPrimitiveComponent* RootComponent);

	/** Unregister a component from physics replication state caching */
	void UnregisterForReplicationCache(UPrimitiveComponent* RootComponent);

	/** Register a teleport for replication, Game thread only. No-op on clients */
	static ENGINE_API void RegisterTeleport(UPrimitiveComponent* RootComponent, FPhysScene* Scene);

	/** Register a teleport for replication, Game thread only. No-op on clients */
	static ENGINE_API void RegisterTeleport(Chaos::FPhysicsObjectHandle PhysicsObject, FPhysScene* Scene);

	/** Register a teleport for replication, Game thread only. No-op on clients */
	static ENGINE_API void RegisterTeleport(const FPhysicsActorHandle& ActorHandle, FPhysScene* Scene);

	/** Register a teleport for replication, Physics thread only. No-op on clients */
	static ENGINE_API void RegisterTeleport_Internal(Chaos::FConstPhysicsObjectHandle Handle, FPhysicsReplicationCacheAsync* AsyncCache);

	/** Accessor for PT-side sim-callback users that need to call RegisterTeleport_Internal. Stash the result during setup. */
	FPhysicsReplicationCacheAsync* GetAsyncCache() const { return AsyncPhysicsReplicationCache; }

	/** True when this cache's owning world is a server (or standalone). Cached at construction. */
	bool IsServer() const { return bIsServer; }

private:
	/** Process marshaled data from the physics thread */
	void ProcessAsyncOutput();

	/** Resolve scene to a cache and dispatch the bump. Returns early if the world is a net client. */
	static void RegisterTeleportInternal(Chaos::FPhysicsObjectHandle PhysicsObject, FPhysScene* Scene);

private:
	int32 SolverFrame = 0;
	TMap<Chaos::FConstPhysicsObjectHandle, FRigidBodyState> ReplicationCache_External;

	FPhysScene_Chaos* PhysicsScene;
	FDelegateHandle DelegateInjectInputs_External;

	/** Cached at construction from the owning world's NetMode. Server caches do real work; client caches no-op. */
	bool bIsServer = false;

	/** Async part of the replication cache, only access on Physics Thread except for initialize and uninitialize */
	FPhysicsReplicationCacheAsync* AsyncPhysicsReplicationCache;
};



// -------------- Async Marshaling --------------

/** Async Marshal Input */
struct FPhysicsReplicationCacheAsyncInput : public Chaos::FSimCallbackInput
{
	mutable TArray<Chaos::FConstPhysicsObjectHandle> AccessedObjects;
	TArray<Chaos::FConstPhysicsObjectHandle> UnregisterObjects;

	mutable TArray<Chaos::FConstPhysicsObjectHandle> BumpTeleportSeq;

	void Reset()
	{
		AccessedObjects.Reset();
		UnregisterObjects.Reset();
		BumpTeleportSeq.Reset();
	}
};

/** Async Marshal Output */
struct FPhysicsReplicationCacheAsyncOutput : public Chaos::FSimCallbackOutput
{
	int32 SolverFrame;
	TArray<Chaos::FConstPhysicsObjectHandle> ReplicationCache_Key_Marshal;
	TArray<FRigidBodyState> ReplicationCache_Value_Marshal;

	void Reset()
	{
		SolverFrame = 0;
	}
};



// -------------- Physics Thread --------------

/** Replication cache data holding state and access time */
struct FPhysicsReplicationCacheData
{
public:
	FPhysicsReplicationCacheData()
	{ }

	void SetAccessTime(double Time) { AccessTime = Time; }
	const double GetAccessTime() const { return AccessTime; }
	FRigidBodyState& GetState() { return StateData; }

	uint8 OutboundTeleportSeq = 0;

private:
	double AccessTime = 0.0;
	FRigidBodyState StateData;
};

/** Async replication cache class */
class FPhysicsReplicationCacheAsync : public Chaos::TSimCallbackObject<
	FPhysicsReplicationCacheAsyncInput,
	FPhysicsReplicationCacheAsyncOutput,
	Chaos::ESimCallbackOptions::Presimulate | Chaos::ESimCallbackOptions::PostSolve | Chaos::ESimCallbackOptions::PhysicsObjectUnregister>
{
public:
	// Run callbacks late and after FPhysicsReplicationQuantizationAsync
	FPhysicsReplicationCacheAsync()
	{
		ExecutionOrder = static_cast<int16>(EPhysicsReplicationCallbackOrder::PhysicsReplicationCache);
	}

	void SetIsServer(bool bInIsServer) { bIsServer = bInIsServer; }
	bool IsServer() const { return bIsServer; }

	/** Register a teleport for replication, Physics thread only. No-op on clients */
	ENGINE_API void RegisterTeleport_Internal(Chaos::FConstPhysicsObjectHandle Handle);

private:
	virtual void OnPreSimulate_Internal() override;
	virtual void OnPostSolve_Internal() override;

	/** Callback when a physics object is removed */
	virtual void OnPhysicsObjectUnregistered_Internal(Chaos::FConstPhysicsObjectHandle PhysicsObject) override;

	/** Process incoming async input data from GameThread, register and unregister particles to/from cache */
	void ProcessAsyncInputs();

	/** Populate replication cache by iterating over particles and populating async output with data */
	void PopulateReplicationCache_Internal();

	TMap<Chaos::FConstPhysicsObjectHandle, FPhysicsReplicationCacheData> ReplicationCache_Internal;
	TArray<Chaos::FConstPhysicsObjectHandle> PendingDeleteFromReplicationCache_Internal;
	bool bUpdateAfterRemoval = false;

	/** Mirrors the GT-side cache's bIsServer; suppresses client-side no-op work in RegisterTeleport_Internal. */
	bool bIsServer = false;
};

