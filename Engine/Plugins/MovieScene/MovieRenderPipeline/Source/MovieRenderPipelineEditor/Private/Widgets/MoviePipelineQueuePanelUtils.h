// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UMoviePipelineExecutorJob;
class UMoviePipelineExecutorShot;
class UMoviePipelineQueue;
class UMovieGraphConfig;
struct FAssetData;
struct FSoftObjectPath;

namespace UE::MovieRenderPipelineEditor::Private
{
	/** Returns whether the map is registered and the editor is neither rendering nor playing. */
	bool CanOpenMap(const FSoftObjectPath& MapPath);

	/**
	 * Prompts to save dirty packages before switching maps; succeeds without reloading if the map is already open.
	 * Returns false on cancellation or failure.
	 */
	bool OpenMap(FSoftObjectPath MapPath);

	/** Returns whether the path identifies a registered level sequence, without loading it. */
	bool CanOpenSequence(const FSoftObjectPath& SequencePath);

	/** Opens a level sequence, reporting a load failure instead of silently doing nothing. */
	void OpenSequence(FSoftObjectPath SequencePath);

	/**
	 * Generates and returns a new shot subgraph based on the given job and shot. Returns nullptr if there was an issue creating the graph. If the
	 * graph was successfully created, it will be assigned to the shot.
	 */
	UMovieGraphConfig* GenerateNewShotSubgraph(const UMoviePipelineExecutorJob* InJob, UMoviePipelineExecutorShot* InShot);

	/** Copies the transient queue to the destination queue asset, registers it, and prompts for save. */
	void SaveTransientQueueToAsset(UMoviePipelineQueue* DestinationQueue);

	/** Saves the queue. If it has no known origin, falls through to SaveQueueAs(). */
	void SaveQueue();

	/** Prompts the user for a new package name and saves the queue as a new asset. */
	void SaveQueueAs();

	/** Loads a previously saved queue asset via the subsystem. Does NOT dismiss menus -- callers handle that. */
	void ImportSavedQueueAsset(const FAssetData& InPresetAsset);

	/** Returns true if the current queue has been modified since the last save. */
	bool IsQueueDirty();

	/** Returns the origin queue asset for the currently loaded queue, or nullptr. */
	UMoviePipelineQueue* GetQueueOrigin();

	/** Returns the short package name of the queue origin, or an empty string. */
	FString GetQueueOriginName();

	/** Opens a save-asset dialog for a queue. Returns true if the user selected a valid path. */
	bool OpenSaveDialog(const FString& InDefaultPath, const FString& InNewNameSuggestion, FString& OutPackageName);

	/** Determines the package name when saving a queue preset. Returns true on success. */
	bool GetSavePresetPackageName(const FString& InExistingName, FString& OutName);
}
