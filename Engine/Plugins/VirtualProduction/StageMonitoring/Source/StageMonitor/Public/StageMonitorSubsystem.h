// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/DateTime.h"
#include "Misc/QualifiedFrameTime.h"
#include "Subsystems/EngineSubsystem.h"
#include "UObject/ObjectPtr.h"

#include "StageMonitorSubsystem.generated.h"

class IStageMonitorSessionManager;
class UAsyncFunctionResultVoid;

/** One event or message of a Stage Monitor session, as returned by UStageMonitorSubsystem::GetStageMonitorEvents. */
USTRUCT(BlueprintType)
struct STAGEMONITOR_API FStageMonitorEventInfo
{
	GENERATED_BODY()

	/** Name of the message struct without the F prefix, e.g. "NvidiaSyncEvent", "FramePerformanceProviderMessage". */
	UPROPERTY(BlueprintReadOnly, Category = "Stage Monitor")
	FString EventType;

	/** Friendly name of the provider (the Unreal instance) that sent it. */
	UPROPERTY(BlueprintReadOnly, Category = "Stage Monitor")
	FString ProviderName;

	/** Machine name of the provider. */
	UPROPERTY(BlueprintReadOnly, Category = "Stage Monitor")
	FString ProviderMachineName;

	/** Date and time the provider stamped on the message, by the provider's clock. */
	UPROPERTY(BlueprintReadOnly, Category = "Stage Monitor")
	FDateTime Time;

	/** The provider's frame time (timecode) when it sent the message. */
	UPROPERTY(BlueprintReadOnly, Category = "Stage Monitor")
	FQualifiedFrameTime FrameTime;

	/** One-line description, as the Stage Monitor's Description column shows it. */
	UPROPERTY(BlueprintReadOnly, Category = "Stage Monitor")
	FString Description;

	/** The whole message as a JSON object, with camelCase field names (FJsonObjectConverter). */
	UPROPERTY(BlueprintReadOnly, Category = "Stage Monitor")
	FString PayloadJson;
};

/**
 * Script API for the Stage Monitor (Window > Virtual Production > Stage Monitor): starts and stops monitoring the stage's
 * data providers (e.g. nDisplay render nodes with nDisplay stage monitoring, which report Nvidia and DWM sync events),
 * reads the events they sent, and saves or loads sessions as JSON files. The live session keeps every event received
 * since the editor started; a loaded session is a separate, read-only session.
 * Nothing here is transacted: monitoring is runtime state, not level or asset data.
 * Failures raise (RuntimeError in Python), except save and load failures, which complete the returned result with an error.
 */
UCLASS(MinimalAPI)
class UStageMonitorSubsystem : public UEngineSubsystem
{
	GENERATED_BODY()

public:
	/** Starts listening to data providers (the Stage Monitor's Start button). Does nothing if already active. */
	UFUNCTION(meta = (PythonCallable))
	STAGEMONITOR_API void StartStageMonitor();

	/** Stops listening to data providers. The live session keeps the events received so far. */
	UFUNCTION(meta = (PythonCallable))
	STAGEMONITOR_API void StopStageMonitor();

	UFUNCTION(meta = (PythonCallable))
	STAGEMONITOR_API bool IsStageMonitorActive();

	/** Whether a provider put the stage in critical state (e.g. Take Recorder is recording), in the live session. */
	UFUNCTION(meta = (PythonCallable))
	STAGEMONITOR_API bool IsStageInCriticalState();

	/** Events of the live session, or of the loaded session when bLoadedSession, oldest first. EventType keeps only one
	 *  message type (struct name with or without the F prefix, e.g. "NvidiaSyncEvent"); empty = all.
	 *  Raises if bLoadedSession and no session is loaded (load one with LoadStageMonitorSession). */
	UFUNCTION(meta = (PythonCallable))
	STAGEMONITOR_API TArray<FStageMonitorEventInfo> GetStageMonitorEvents(const FString& EventType = TEXT(""), bool bLoadedSession = false);

	/** Saves the live session to a JSON file (Project Settings > Stage Monitoring > Export settings apply), in the
	 *  background. The result completes when the file is written, or with an error if another save is running or the
	 *  file can't be written. Raises if FilePath is empty. */
	UFUNCTION(meta = (PythonCallable))
	STAGEMONITOR_API UAsyncFunctionResultVoid* SaveStageMonitorSession(const FString& FilePath);

	/** Loads a session saved by SaveStageMonitorSession (or the Stage Monitor's Export) as the loaded session, in the
	 *  background, replacing the previously loaded one. Read it with GetStageMonitorEvents(bLoadedSession=True). The
	 *  result completes when loading is done, or with an error if another load is running or the file can't be read or
	 *  parsed. Raises if FilePath is empty. */
	UFUNCTION(meta = (PythonCallable))
	STAGEMONITOR_API UAsyncFunctionResultVoid* LoadStageMonitorSession(const FString& FilePath);

	//~ Begin USubsystem interface
	STAGEMONITOR_API virtual void Deinitialize() override;
	//~ End USubsystem interface

private:
	/** Listens to the session manager's save and load completion, once */
	void BindToSessionManager(IStageMonitorSessionManager& SessionManager);

	/** Completes the pending save results with the session manager's last save error */
	void HandleSessionSaved();

	/** Completes the pending load results with the session manager's last load error */
	void HandleSessionLoaded();

	/** Completes and forgets Results, with Error if it isn't empty */
	static void CompleteResults(TArray<TObjectPtr<UAsyncFunctionResultVoid>>& Results, const FString& Error);

private:
	/** Results of save requests in flight; kept here so they outlive the request */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAsyncFunctionResultVoid>> PendingSaveResults;

	/** Results of load requests in flight */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAsyncFunctionResultVoid>> PendingLoadResults;

	/** Whether this subsystem listens to the session manager's completion delegates */
	bool bBoundToSessionManager = false;
};
