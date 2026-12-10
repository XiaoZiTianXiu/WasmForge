// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"

#include "DisplayClusterLaunchEditorSubsystem.generated.h"

#define UE_API DISPLAYCLUSTERLAUNCHEDITOR_API

class ADisplayClusterRootActor;
class UAsyncFunctionResultStringArray;

/**
 * Script API for nDisplay Launch: starts nodes of a stage's config as local -game processes, as the nDisplay Launch
 * toolbar button does, with the project's nDisplay Launch settings (unreal.DisplayClusterLaunchEditorProjectSettings).
 * The toolbar's node selection is neither used nor changed. Not transacted (processes, not level data).
 */
UCLASS(MinimalAPI)
class UDisplayClusterLaunchEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/**
	 * Launches the given nodes of a stage's config as local -game processes with the project's nDisplay Launch settings
	 * (unreal.DisplayClusterLaunchEditorProjectSettings). Empty PrimaryNodeId keeps the config's primary node if launched,
	 * else the first of NodeIds. Completes with the launched node ids once the processes have started (after the
	 * Multi-User session is ready when connect_to_multi_user is set; that waits at most 120 seconds). Never shows dialogs:
	 * fails if the level, the stage or its config asset has unsaved changes (save them first).
	 * Errors: RootActor null or not placed in the editor's level, empty, unknown or repeated node ids, PrimaryNodeId not
	 * in NodeIds, unsaved changes, a launch already in progress or launched nodes still running, a process that fails to start.
	 */
	UFUNCTION(meta = (PythonCallable))
	UE_API UAsyncFunctionResultStringArray* LaunchNodes(ADisplayClusterRootActor* RootActor, const TArray<FString>& NodeIds, const FString& PrimaryNodeId = TEXT(""));

	/** Terminates the processes started by nDisplay Launch (also from its toolbar) and cancels a launch still waiting for
	 *  Multi-User. Does nothing when nothing is running. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void TerminateLaunchedNodes();

	/** Node ids of processes started by nDisplay Launch (also from its toolbar) that are still running. */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<FString> GetLaunchedNodeIds();
};

#undef UE_API
