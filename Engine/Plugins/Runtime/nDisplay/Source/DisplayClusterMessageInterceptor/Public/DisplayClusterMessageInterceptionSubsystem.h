// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Subsystems/EngineSubsystem.h"

#include "DisplayClusterMessageInterceptionSubsystem.generated.h"

#define UE_API DISPLAYCLUSTERMESSAGEINTERCEPTION_API

/**
 * Script API for nDisplay MessageBus synchronization ("nDisplay.MessageBusSync.*" console commands). In a cluster session,
 * each render node holds back intercepted MessageBus messages (Multi-User session events) until every node received
 * them, so that all nodes apply them on the same frame. Settings: unreal.DisplayClusterMessageInterceptionSettings
 * (the primary node's settings are used by the whole cluster).
 * Interception exists only in -game render nodes of a cluster session; in the editor the queries return false and 0 and
 * Start/Stop raise. Windows only.
 */
UCLASS(MinimalAPI)
class UDisplayClusterMessageInterceptionSubsystem : public UEngineSubsystem
{
	GENERATED_BODY()

public:
	/** Whether this node's interceptor is running. It is running even if the settings list no message types to hold back. */
	UFUNCTION(meta = (PythonCallable))
	UE_API bool IsMessageBusInterceptionActive();

	/** Intercepted messages this node is holding until every other node received them; 0 outside a cluster session. */
	UFUNCTION(meta = (PythonCallable))
	UE_API int32 GetQueuedMessageBusMessageCount();

	/** Starts interception on this node at the next cluster frame, once the primary node's interception settings arrived
	 *  (nDisplay starts it at session start, so this is only needed after StopMessageBusSync). Does nothing when those
	 *  settings disable interception. Affects only the node it runs on: run it on every node.
	 *  Raises outside a cluster session. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void StartMessageBusSync();

	/** Stops interception on this node (and a pending start) and immediately delivers the messages it was holding.
	 *  Affects only the node it runs on. Raises outside a cluster session. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void StopMessageBusSync();
};

#undef UE_API
