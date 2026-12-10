// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Cluster/CustomStates/DisplayClusterCustomStateShared.h"

class IDisplayClusterCallbacks;


/**
 * Per-session state behind the script functions of UDisplayClusterBlueprintLib that need a cluster session:
 * the replicated cluster values.
 */
class FDisplayClusterScriptSession
{
public:
	/** Name of the custom state that replicates the cluster values */
	static const FName ClusterValuesStateName;

	static FDisplayClusterScriptSession& Get();

	/** Subscribes to the session start/end callbacks. Called on module startup. */
	void Initialize(IDisplayClusterCallbacks& Callbacks);

	/** Unsubscribes and releases the session state. Called on module shutdown. */
	void Shutdown(IDisplayClusterCallbacks& Callbacks);

	/** Whether this process runs an nDisplay cluster session (a -game -dc_cluster node) */
	static bool IsInClusterSession();

public:
	/** Cluster values on this frame (identical on every node). Empty outside a session. */
	TMap<FString, FString> GetClusterValues() const;

	/** Sets or removes (bRemove) a value for the next frame. Primary node only; returns false if it can't. */
	bool SetClusterValue(const FString& Key, const FString& Value, bool bRemove);

private:
	void OnStartSession();
	void OnEndSession();

	/** Game thread, each frame before the states sync: gives the replicated values back to the state when this node became primary */
	void OnStartFrame(uint64 FrameNum);

	/** Game thread, each frame right after the states synced: keeps the values a secondary node received on this frame */
	void OnPreTick();

private:
	using FClusterValuesState = TSharedCustomState<TMap<FString, FString>>;

	/** Replicated values (primary node -> every node) */
	TSharedPtr<FClusterValuesState> ClusterValues;

	/**
	 * The replicated values while this node is secondary. A node that becomes primary after a failover sets them again,
	 * because the state then advances its own next-frame values, which a secondary node never wrote.
	 */
	TMap<FString, FString> LastReplicatedClusterValues;
	bool bWasPrimary = false;

	/** Values for the next frame on the primary node, and the frame they were started on */
	TMap<FString, FString> PendingClusterValues;
	uint64 PendingClusterValuesFrame = MAX_uint64;

	FDelegateHandle StartSessionHandle;
	FDelegateHandle EndSessionHandle;
	FDelegateHandle StartFrameHandle;
	FDelegateHandle PreTickHandle;
};
