// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Cluster/DisplayClusterClusterEvent.h"


/**
 * nDisplay system cluster events (quit, console exec). They are reserved for nDisplay internals; scripts send them with
 * UDisplayClusterBlueprintLib::ExecuteConsoleCommandOnCluster and QuitCluster.
 */
namespace UE::DisplayCluster::SystemEvents
{
	/** The event that runs Command with the named console command executor (empty = the console) on TargetNodes (empty = every node). */
	DISPLAYCLUSTER_API FDisplayClusterClusterEventJson MakeConsoleExecEvent(const FString& Command, const FString& Executor, const TArray<FString>& TargetNodes);

	/** The event that makes TargetNodes (empty = every node) exit. */
	DISPLAYCLUSTER_API FDisplayClusterClusterEventJson MakeQuitEvent(const TArray<FString>& TargetNodes);

	/** Whether the event's TargetNodes parameter names NodeId (case-insensitive). A missing or empty parameter targets every node. */
	DISPLAYCLUSTER_API bool IsEventForNode(const FDisplayClusterClusterEventJson& Event, const FString& NodeId);

	/** Handles a system event as node NodeId: ignores it if it targets other nodes, exits on quit, runs console exec.
	 *  Returns false if the event isn't a system event for NodeId. */
	DISPLAYCLUSTER_API bool HandleSystemEvent(const FDisplayClusterClusterEventJson& Event, const FString& NodeId);
}
