// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DisplayClusterEnums.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Blueprints/IDisplayClusterBlueprintAPI.h"
#include "Blueprints/DisplayClusterScriptTypes.h"
#include "DisplayClusterBlueprintLib.generated.h"

class ADisplayClusterChromakeyCardActor;
class ADisplayClusterLightCardActor;
class ADisplayClusterRootActor;
class IDisplayClusterClusterEventListener;
class UDisplayClusterConfigurationData;
struct FDisplayClusterClusterEventBinary;
struct FDisplayClusterClusterEventJson;


namespace UE::DisplayCluster::BlueprintLib::Private
{
	/**
	 * Why dropping NodeId from a cluster running Config would end the whole cluster instead of failing over: failover is
	 * disabled, or NodeId is a critical node. Empty if the node can be dropped. Used by DropClusterNode; exported for tests.
	 */
	DISPLAYCLUSTER_API FString GetDropClusterNodeBlocker(const UDisplayClusterConfigurationData& Config, const FString& NodeId);
}


/**
 * Blueprint API function library
 */
UCLASS()
class UDisplayClusterBlueprintLib
	: public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:

	/** [DEPRECATED] Return Display Cluster API interface. */
	UE_DEPRECATED(5.4, "GetAPI function has been deprecated. All functions are now available in UDisplayClusterBlueprintLib.")
	UFUNCTION(BlueprintPure, meta = (DeprecatedFunction, DeprecationMessage = "GetAPI has been deprecated. All functions are now available in the main blueprint functions list under 'nDisplay' category."))
	static void GetAPI(TScriptInterface<IDisplayClusterBlueprintAPI>& OutAPI);

public:

	/** Returns current operation mode. */
	UFUNCTION(BlueprintPure, meta = (DisplayName = "Get Operation Mode"), Category = "NDisplay")
	static DISPLAYCLUSTER_API EDisplayClusterOperationMode GetOperationMode();

	/** Returns currently active root actor. */
	UFUNCTION(BlueprintPure, meta = (DisplayName = "Get Active Root Actor"), Category = "NDisplay")
	static DISPLAYCLUSTER_API ADisplayClusterRootActor* GetRootActor();

public:

	/** Returns Id of the current node in a cluster. */
	UFUNCTION(BlueprintPure, meta = (DisplayName = "Get Node ID"), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API FString GetNodeId();

	/** Returns List of the active nodes in the runtime cluster node in a cluster. */
	UFUNCTION(BlueprintPure, meta = (DisplayName = "Get Cluster Node IDs"), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API void GetActiveNodeIds(TArray<FString>& OutNodeIds);

	/** Returns amount of active nodes in a cluster. */
	UFUNCTION(BlueprintPure, meta = (DisplayName = "Get Cluster Nodes Amount"), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API int32 GetActiveNodesAmount();

	/** Returns true if current node is a primary node in a cluster. */
	UFUNCTION(BlueprintPure, meta = (DisplayName = "Is Primary Node"), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API bool IsPrimary();

	/** Returns true if current node is a secondary node in a cluster. */
	UFUNCTION(BlueprintPure, meta = (DisplayName = "Is Secondary Node"), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API bool IsSecondary();

	/** Returns true if current node is a backup node in a cluster. */
	UFUNCTION(BlueprintPure, meta = (DisplayName = "Is Backup Node"), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API bool IsBackup();

	/** Checks if the node has a specific role. */
	UFUNCTION(BlueprintPure, meta = (DisplayName = "Has a Role"), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API bool HasClusterRole(EDisplayClusterNodeRole Role);

	/** Returns the role of the current cluster node. */
	UFUNCTION(BlueprintPure, meta = (DisplayName = "Get Cluster Node Role"), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API EDisplayClusterNodeRole GetClusterRole();

	/**
	 * Adds cluster event listener.
	 * Python classes can't implement the listener interface; from Python, create an unreal.DisplayClusterClusterEventReceiver
	 * and bind to its on_cluster_event_json / on_cluster_event_binary delegates with add_callable.
	 */
	UFUNCTION(BlueprintCallable, meta = (DisplayName = "Add Cluster Event Listener"), Category = "NDisplay|Cluster|Events")
	static DISPLAYCLUSTER_API void AddClusterEventListener(TScriptInterface<IDisplayClusterClusterEventListener> Listener);

	/** Removes cluster event listener. */
	UFUNCTION(BlueprintCallable, meta = (DisplayName = "Remove Cluster Event Listener"), Category = "NDisplay|Cluster|Events")
	static DISPLAYCLUSTER_API void RemoveClusterEventListener(TScriptInterface<IDisplayClusterClusterEventListener> Listener);

	/** Emits JSON cluster event. */
	UFUNCTION(BlueprintCallable, meta = (DisplayName = "Emit JSON Cluster Event"), Category = "NDisplay|Cluster|Events")
	static DISPLAYCLUSTER_API void EmitClusterEventJson(const FDisplayClusterClusterEventJson& Event, bool bPrimaryOnly);

	/** Emits binary cluster event. */
	UFUNCTION(BlueprintCallable, meta = (DisplayName = "Emit Binary Cluster Event"), Category = "NDisplay|Cluster|Events")
	static DISPLAYCLUSTER_API void EmitClusterEventBinary(const FDisplayClusterClusterEventBinary& Event, bool bPrimaryOnly);

	/** Sends JSON cluster event to a specific target (may be outside of the cluster). */
	UFUNCTION(BlueprintCallable, meta = (DisplayName = "Send JSON Event To Host"), Category = "NDisplay|Cluster|Events")
	static DISPLAYCLUSTER_API void SendClusterEventJsonTo(const FString& Address, const int32 Port, const FDisplayClusterClusterEventJson& Event, bool bPrimaryOnly);

	/** Sends binary cluster event to a specific target (may be outside of the cluster). */
	UFUNCTION(BlueprintCallable, meta = (DisplayName = "Send Binary Event To Host"), Category = "NDisplay|Cluster|Events")
	static DISPLAYCLUSTER_API void SendClusterEventBinaryTo(const FString& Address, const int32 Port, const FDisplayClusterClusterEventBinary& Event, bool bPrimaryOnly);

public:
	// Script API. Functions that need a cluster session (a -game -dc_cluster node) raise outside one with
	// "not in an nDisplay cluster session"; getters return empty or default values instead.

	/** Id of the cluster's current primary node (changes after a failover). Empty when not in a cluster session. */
	UFUNCTION(meta = (PythonCallable), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API FString GetPrimaryNodeId();

	/** Path of the config file this node was launched with (-dc_cfg). Empty when not in a cluster session. */
	UFUNCTION(meta = (PythonCallable), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API FString GetConfigPath();

	/** Registered render sync policy types (e.g. "none", "ethernet", "ethernet_barrier", "nvidia"): the values of the config's render sync policy type. */
	UFUNCTION(meta = (PythonCallable), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API TArray<FString> GetRenderSyncPolicyTypes();

	/** Input sync policy types ("None", "ReplicatePrimary"): the values of the config's input sync policy type. */
	UFUNCTION(meta = (PythonCallable), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API TArray<FString> GetInputSyncPolicyTypes();

	/**
	 * Runs a console command on cluster nodes (all active nodes when NodeIds is empty) at the next cluster frame sync.
	 * Executor names a console command executor such as "Python"; empty runs it as an Unreal console command.
	 * Fire-and-forget: there is no result or acknowledgement.
	 * Raises if not in a cluster session, Command is empty, or a node id isn't active or contains a comma.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API void ExecuteConsoleCommandOnCluster(const FString& Command, const TArray<FString>& NodeIds, const FString& Executor = TEXT(""));

	/** Asks nodes to exit (all active nodes when NodeIds is empty) at the next cluster frame sync. Raises if not in a cluster session or a node id isn't active or contains a comma. */
	UFUNCTION(meta = (PythonCallable), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API void QuitCluster(const TArray<FString>& NodeIds);

	/**
	 * Drops a node from the running cluster; the other nodes keep running (failover). Primary node only. Needs failover
	 * enabled in the cluster's config, since without it a dropped node ends the whole cluster.
	 * Raises if not in a cluster session, called on a non-primary node, NodeId isn't active, failover is disabled, or
	 * NodeId is one of the config's critical nodes (whose failure also ends the cluster).
	 */
	UFUNCTION(meta = (PythonCallable), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API void DropClusterNode(const FString& NodeId);

	/** Render sync policy of this node and its health. A default status with an empty PolicyType when not in a cluster session. */
	UFUNCTION(meta = (PythonCallable), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API FDisplayClusterSyncStatus GetSyncStatus();

	/**
	 * Render state of viewports.
	 * With no RootActor (or the active one) in a cluster session: the viewports this node renders this frame, ICVFX viewports included.
	 * With another RootActor: its preview viewports for the previewed nodes (empty until its preview has been configured).
	 * Empty with no RootActor outside a cluster session.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API TArray<FDisplayClusterViewportRenderState> GetViewportRenderStates(ADisplayClusterRootActor* RootActor = nullptr);

	/**
	 * Sets a string value that the primary node replicates to every node. It is visible on every node, the primary
	 * included, from the next cluster frame sync (normally the next frame). Values last until the session ends.
	 * Raises if not in a cluster session, not called on the primary node, or Key is empty.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API void SetClusterValue(const FString& Key, const FString& Value);

	/** The replicated value of Key on this frame (the same on every node). Raises if not in a cluster session or Key isn't set. */
	UFUNCTION(meta = (PythonCallable), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API FString GetClusterValue(const FString& Key);

	/** Keys of the replicated values on this frame, sorted. Empty when not in a cluster session. */
	UFUNCTION(meta = (PythonCallable), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API TArray<FString> GetClusterValueKeys();

	/** Removes a replicated value from the next cluster frame sync; no-op if Key isn't set. Raises like SetClusterValue. */
	UFUNCTION(meta = (PythonCallable), Category = "NDisplay|Cluster")
	static DISPLAYCLUSTER_API void RemoveClusterValue(const FString& Key);

public:

	/**
	 * Create a new light card parented to the given nDisplay root actor.
	 * For scripted editing with positions, templates and types, use unreal.DisplayClusterLightCardEditorSubsystem.spawn_light_card.
	 */
	UFUNCTION(BlueprintPure, meta = (DisplayName = "Create Light Card"), Category = "NDisplay|LC & CK")
	static ADisplayClusterLightCardActor* CreateLightCard(ADisplayClusterRootActor* RootActor);

	/** Create duplicates of a list of existing light cards. */
	UFUNCTION(BlueprintPure, meta = (DisplayName = "Duplicate Light Cards"), Category = "NDisplay|LC & CK")
	static void DuplicateLightCards(TArray<ADisplayClusterLightCardActor*> OriginalLightcards, TArray<ADisplayClusterLightCardActor*>& OutNewLightCards);

	/** Gets a list of all light card actors on the level linked to the specified root actor. */
	UFUNCTION(BlueprintPure, meta = (DisplayName = "Find Light Cards"), Category = "NDisplay|LC & CK")
	static DISPLAYCLUSTER_API void FindLightCardsForRootActor(const ADisplayClusterRootActor* RootActor, TSet<ADisplayClusterLightCardActor*>& OutLightCards);

	/** Gets a list of all chromakey card actors on the level linked to the specified root actor. */
	UFUNCTION(BlueprintPure, meta = (DisplayName = "Find Chromakey Cards"), Category = "NDisplay|LC & CK")
	static DISPLAYCLUSTER_API void FindChromakeyCardsForRootActor(const ADisplayClusterRootActor* RootActor, TSet<ADisplayClusterChromakeyCardActor*>& OutChromakeyCards);
};
