// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Subsystems/EngineSubsystem.h"

#include "DisplayClusterRemoteControlInterceptionSubsystem.generated.h"

#define UE_API DISPLAYCLUSTERREMOTECONTROLINTERCEPTOR_API

/** Remote Control commands handled by this node's nDisplay interceptor since the node started. */
USTRUCT(BlueprintType)
struct FDisplayClusterRemoteControlInterceptionCounts
{
	GENERATED_BODY()

	/** Commands this node received from Remote Control and held back. */
	UPROPERTY(BlueprintReadOnly, Category = "NDisplay|Remote Control")
	int32 Intercepted = 0;

	/** Commands this node sent to the cluster as cluster events. */
	UPROPERTY(BlueprintReadOnly, Category = "NDisplay|Remote Control")
	int32 Sent = 0;

	/** Commands this node held back and didn't send, because only the primary node replicates commands
	 *  (unreal.DisplayClusterRemoteControlInterceptorSettings.intercept_on_primary_only). */
	UPROPERTY(BlueprintReadOnly, Category = "NDisplay|Remote Control")
	int32 Dropped = 0;

	/** Replicated commands this node received from the cluster and handed to a Remote Control processor to apply. A command
	 *  that no processor received (none registered) isn't counted. */
	UPROPERTY(BlueprintReadOnly, Category = "NDisplay|Remote Control")
	int32 Applied = 0;
};

/**
 * Script API for nDisplay's Remote Control interception. In a cluster session, a node that receives a Remote Control
 * command holds it back and replicates it as a cluster event at the end of the frame, so that every node applies it on
 * the same frame. Settings: unreal.DisplayClusterRemoteControlInterceptorSettings.
 * Interception exists only in -game render nodes of a cluster session; in the editor the queries return false and 0.
 */
UCLASS(MinimalAPI)
class UDisplayClusterRemoteControlInterceptionSubsystem : public UEngineSubsystem
{
	GENERATED_BODY()

public:
	/** Whether this node intercepts Remote Control commands: true in render nodes of a cluster session. */
	UFUNCTION(meta = (PythonCallable))
	UE_API bool IsRemoteControlInterceptionActive();

	/** Commands held back since the last frame end. The queue is sent and emptied at the end of every frame, so a script
	 *  usually reads 0; GetRemoteControlInterceptionCounts shows the traffic. 0 when interception isn't active. */
	UFUNCTION(meta = (PythonCallable))
	UE_API int32 GetQueuedRemoteControlCommandCount();

	/** Commands this node intercepted, sent, dropped and handed on since it started; all 0 when interception isn't active. */
	UFUNCTION(meta = (PythonCallable))
	UE_API FDisplayClusterRemoteControlInterceptionCounts GetRemoteControlInterceptionCounts();
};

#undef UE_API
