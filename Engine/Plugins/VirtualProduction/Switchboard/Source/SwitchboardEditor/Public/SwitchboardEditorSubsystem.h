// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "SwitchboardTypes.h"

#include "SwitchboardEditorSubsystem.generated.h"

#define UE_API SWITCHBOARDEDITOR_API

/**
 * Script API for the Switchboard toolbar: starts Switchboard and SwitchboardListener and creates Switchboard configs,
 * without dialogs. Switchboard runs in the Python virtual environment of
 * unreal.SwitchboardEditorSettings.virtual_environment_path; install it once from the Switchboard toolbar menu.
 * Switchboard and the listener keep running after the editor exits. StopSwitchboard and StopSwitchboardListener end the
 * ones this editor started; others can only be closed from their own windows.
 * Failures raise (RuntimeError in Python).
 */
UCLASS(MinimalAPI)
class USwitchboardEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/** Starts Switchboard with Arguments (e.g. "--config <path>"). Raises if Switchboard isn't installed (run its installer
	 *  from the Switchboard toolbar first) or it fails to start. Checking the installation can take a few seconds the
	 *  first time, or after virtual_environment_path changes. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void LaunchSwitchboard(const FString& Arguments = TEXT(""));

	/** Starts this engine's SwitchboardListener (Development build) with the listener arguments of
	 *  unreal.SwitchboardEditorSettings. Raises if SwitchboardListener hasn't been compiled or fails to start. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void LaunchSwitchboardListener();

	/** Whether a Switchboard process of the configured virtual environment is running on this machine, whether or not this
	 *  editor started it. On Linux this matches any process of that Python interpreter. */
	UFUNCTION(meta = (PythonCallable))
	UE_API bool IsSwitchboardRunning();

	/** Whether a SwitchboardListener process is running on this machine, whether or not this editor started it. */
	UFUNCTION(meta = (PythonCallable))
	UE_API bool IsSwitchboardListenerRunning();

	/** Ends the Switchboard processes that LaunchSwitchboard or CreateSwitchboardConfig started in this editor session,
	 *  together with the processes they started.
	 *  Switchboard takes a moment to start after LaunchSwitchboard returns: if it hasn't started yet, this raises and a
	 *  later call can still stop it. Raises if none of them is running; a Switchboard started another way keeps running,
	 *  so IsSwitchboardRunning can still return true afterwards. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void StopSwitchboard();

	/** Ends the SwitchboardListener processes that LaunchSwitchboardListener started in this editor session; the processes a
	 *  listener started, such as nDisplay nodes, keep running. Raises if none of them is running; a listener started
	 *  another way keeps running, so IsSwitchboardListenerRunning can still return true afterwards. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void StopSwitchboardListener();

	/** Starts Switchboard and has it write a new config for this project and the level open in the editor (the toolbar's
	 *  "Launch Switchboard with New Config" without the dialog). Options.dcra.dcra is the nDisplay stage the config's
	 *  nDisplay devices are made from; leave it unset for a config without nDisplay devices.
	 *  Raises if Switchboard isn't installed, NumEditorDevices is negative, the stage isn't a DisplayClusterRootActor or
	 *  its config asset isn't saved, or Switchboard fails to start. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void CreateSwitchboardConfig(const FSwitchboardNewConfigUserOptions& Options);
};

#undef UE_API
