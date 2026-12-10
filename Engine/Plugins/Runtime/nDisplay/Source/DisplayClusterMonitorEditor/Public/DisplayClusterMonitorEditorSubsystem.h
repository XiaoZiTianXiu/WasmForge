// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "Templates/SharedPointer.h"

#include "DisplayClusterMonitorEditorSubsystem.generated.h"

#define UE_API DISPLAYCLUSTERMONITOREDITOR_API

class IClusterMonitorController;
class IClusterObservable;
class IClusterResidence;

/** A cluster node found by the nDisplay Monitor, as returned by UDisplayClusterMonitorEditorSubsystem::GetObservedNodes. */
USTRUCT(BlueprintType)
struct DISPLAYCLUSTERMONITOREDITOR_API FDisplayClusterMonitorNodeInfo
{
	GENERATED_BODY()

	/** Cluster node id (the node's key in its config's Cluster.Nodes). */
	UPROPERTY(BlueprintReadOnly, Category = "nDisplay")
	FString NodeId;

	/** Name of the cluster the node belongs to, as the panel's tree shows it. */
	UPROPERTY(BlueprintReadOnly, Category = "nDisplay")
	FString ClusterName;

	/** Machine name of the computer the node runs on. */
	UPROPERTY(BlueprintReadOnly, Category = "nDisplay")
	FString Host;

	UPROPERTY(BlueprintReadOnly, Category = "nDisplay")
	bool bOffscreen = false;

	/** False once the node stopped answering (the panel greys it out). */
	UPROPERTY(BlueprintReadOnly, Category = "nDisplay")
	bool bResponsive = false;

	/** Whether any of the node's streams has a session running in this editor. */
	UPROPERTY(BlueprintReadOnly, Category = "nDisplay")
	bool bStreaming = false;

	/** Streams the node offers: "Backbuffer", "UI", viewport ids, ICVFX camera names, and "<Camera>/Tile [X:Y]" for camera tiles.
	 *  Empty until the node has sent its stream list, shortly after it is discovered. */
	UPROPERTY(BlueprintReadOnly, Category = "nDisplay")
	TArray<FString> Streams;

	/** The streams of Streams that have a session running in this editor. */
	UPROPERTY(BlueprintReadOnly, Category = "nDisplay")
	TArray<FString> ActiveStreams;
};

/**
 * Script API for the nDisplay Monitor (Window > Virtual Production > nDisplay Monitor): discovers running cluster nodes
 * over MessageBus, streams their output to this editor and sends them console commands. The panel and this API share
 * one monitor: opening the panel starts monitoring, and monitoring runs while the panel is open or a script started it.
 * A node is identified by its cluster node id. If two observed clusters have a node with the same id, functions act on
 * the first one and log a warning.
 * Every node running in an nDisplay cluster session is found if its MessageBus reaches this editor (UDP Messaging,
 * same network).
 * Nothing here is transacted: it is view state, not level or asset data.
 * Failures raise (RuntimeError in Python).
 */
UCLASS(MinimalAPI)
class UDisplayClusterMonitorEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/** Starts discovering cluster nodes. Discovery is asynchronous: nodes appear in GetObservedNodes over the next
	 *  seconds. Does nothing if monitoring already runs. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void StartMonitoring();

	/** Stops the monitoring started by StartMonitoring. Monitoring, and every stream session (started by script or
	 *  in the panel), keeps running while the nDisplay Monitor panel is open; the last of the two to stop ends both. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void StopMonitoring();

	UFUNCTION(meta = (PythonCallable))
	UE_API bool IsMonitoring();

	/** Forgets every node and stream session and discovers again, like the panel's Rescan button. Discovery restarts
	 *  after about 0.5 s, so GetObservedNodes is empty right after this call. Raises if monitoring isn't running. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void Rescan();

	/** Nodes discovered so far, sorted by cluster name and node id; empty if none were found yet.
	 *  Raises if monitoring isn't running. */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<FDisplayClusterMonitorNodeInfo> GetObservedNodes();

	/** Starts streaming one of the node's streams (NDI) into this editor, as double-clicking it in the panel does.
	 *  Stream is a name from FDisplayClusterMonitorNodeInfo.Streams; empty = "Backbuffer". Does nothing if that session
	 *  already runs. Raises if monitoring isn't running, the node or stream is unknown, or several of the node's streams
	 *  have that name (the error lists them). */
	UFUNCTION(meta = (PythonCallable))
	UE_API void StartStreamSession(const FString& NodeId, const FString& Stream = TEXT(""));

	/** Stops a stream session of the node; empty Stream stops all of the node's sessions. Raises if monitoring isn't
	 *  running, or the node or stream is unknown. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void StopStreamSession(const FString& NodeId, const FString& Stream = TEXT(""));

	/** Sends a console command to observed nodes (all when NodeIds is empty), like the panel's console box.
	 *  Executor names the command executor on the nodes, e.g. "Python"; empty uses the Unreal console.
	 *  Fire-and-forget: there's no result or acknowledgement.
	 *  Raises if monitoring isn't running, Command is empty, or a node id is unknown or not responding. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void ExecuteConsoleCommand(const FString& Command, const TArray<FString>& NodeIds, const FString& Executor = TEXT(""));

public:
	/** The controller the nDisplay Monitor panel and this API share. */
	UE_API TSharedRef<IClusterMonitorController> GetController();

	/** Keeps monitoring running on behalf of Client (e.g. the panel) until ReleaseMonitoring(Client). */
	UE_API void AcquireMonitoring(const void* Client);

	/** Releases Client's hold. Monitoring and stream sessions stop when nothing holds monitoring anymore. */
	UE_API void ReleaseMonitoring(const void* Client);

	//~ Begin USubsystem interface
	UE_API virtual void Deinitialize() override;
	//~ End USubsystem interface

private:
	/** Raises and returns false if monitoring isn't running. FunctionName is used in the error message. */
	bool CheckMonitoring(const TCHAR* FunctionName);

	/** The residence of the node with NodeId (the first one if several clusters have it); raises and returns null if unknown. */
	TSharedPtr<IClusterResidence> FindNodeOrRaise(const FString& NodeId, const TCHAR* FunctionName);

	/** The observables of a residence, in name order. */
	TArray<TSharedRef<IClusterObservable>> GetNodeObservables(const TSharedRef<IClusterResidence>& Residence);

	/** The stream name of an observable, as listed in FDisplayClusterMonitorNodeInfo.Streams. */
	static FString GetStreamName(const IClusterObservable& Observable);

private:
	/** The controller, created on first use */
	TSharedPtr<IClusterMonitorController> Controller;

	/** Holders that keep monitoring running (the panel, this subsystem for scripts) */
	TSet<const void*> MonitoringClients;
};

#undef UE_API
