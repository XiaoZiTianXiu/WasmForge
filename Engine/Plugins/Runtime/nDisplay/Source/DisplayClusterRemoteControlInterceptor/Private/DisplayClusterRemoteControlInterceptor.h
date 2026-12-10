// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IRemoteControlInterceptionFeature.h"
#include "Cluster/IDisplayClusterClusterManager.h"

struct FDisplayClusterClusterEventBinary;


/**
 * Remote control interceptor feature
 */
class FDisplayClusterRemoteControlInterceptor :
	public IRemoteControlInterceptionFeatureInterceptor
{
public:
	FDisplayClusterRemoteControlInterceptor();
	virtual ~FDisplayClusterRemoteControlInterceptor();

public:
	// IRemoteControlInterceptionCommands interface
	virtual ERCIResponse SetObjectProperties(FRCIPropertiesMetadata& InProperties) override;
	virtual ERCIResponse ResetObjectProperties(FRCIObjectMetadata& InObject) override;
	virtual ERCIResponse InvokeCall(FRCIFunctionMetadata& InFunction) override;
	virtual ERCIResponse SetPresetController(FRCIControllerMetadata& InController) override;
	// ~IRemoteControlInterceptionCommands interface

public:
	/** Commands held back since the last frame end; they are sent to the cluster at the end of every frame. */
	int32 GetNumQueuedCommands() const;

	/** Commands this node received from Remote Control and held back, since it started. */
	int32 GetNumInterceptedCommands() const
	{
		return NumInterceptedCommands;
	}

	/** Commands this node sent to the cluster as cluster events, since it started. */
	int32 GetNumSentCommands() const
	{
		return NumSentCommands;
	}

	/** Commands this node held back and didn't send because only the primary node replicates commands. */
	int32 GetNumDroppedCommands() const
	{
		return NumDroppedCommands;
	}

	/** Replicated commands this node received from the cluster and passed to at least one Remote Control processor. */
	int32 GetNumAppliedCommands() const
	{
		return NumAppliedCommands;
	}

private:
	// Cluster events handler/dispatcher
	void OnClusterEventBinaryHandler(const FDisplayClusterClusterEventBinary& Event);

	// Queue unique intercept event for sending on next engine tick
	void QueueInterceptEvent(const FName& InterceptEventType, const FName& InUniquePath, TArray<uint8>&& InBuffer);

private:
	// Process SetObjectProperties command replication data
	void OnReplication_SetObjectProperties   (const TArray<uint8>& Buffer);
	// Process ResetObjectProperties command replication data
	void OnReplication_ResetObjectProperties (const TArray<uint8>& Buffer);
	// Process InvokeCall command replication data
	void OnReplication_InvokeCall (const TArray<uint8>& Buffer);
	// Process SetPresetController command replication data
	void OnReplication_SetPresetController(const TArray<uint8>& Buffer);
	// Send the queue of replication events at the end of the tick
	void SendReplicationQueue();

private:
	// Replicate on the primary node only (settings, or the PrimaryOnly CVar)
	const bool bInterceptOnPrimaryOnly;
	// Cluster events listener
	FOnClusterEventBinaryListener EventsListener;
	// Force Apply the ERCIResponse
	bool bForceApply;

	/**
	 * FName name of the metadata struct
	 * FName unique object path + field path
	 * TArray<uint8> Metadata struct buffer
	 */
	TMap<FName, TMap<FName, TArray<uint8>>> InterceptQueueMap;

	// Command counts since this node started, for scripts (game thread only, like the queue)
	int32 NumInterceptedCommands = 0;
	int32 NumSentCommands = 0;
	int32 NumDroppedCommands = 0;
	int32 NumAppliedCommands = 0;
};
