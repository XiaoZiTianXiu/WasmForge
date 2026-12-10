// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetRegistry/AssetData.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"

class AActor;
class UObject;

/**
 * The imports a drag of Unreal Canvas files makes for the level viewport, from the first hover to the end of the drag.
 *
 * The viewport places what it was given while the cursor moved over it, so it asks for assets on every drag-over,
 * before anything is dropped (UEditorAssetSubsystem::OnExtractAssetFromFile). The first ask imports the files into
 * the folder and every later ask gets the same assets. Only what an actor factory places (a mesh, a splat) is given;
 * an import with nothing placeable (a picture) is left to other listeners, such as Media Plate's. When the drag ends,
 * what the level was never given goes, and so does the rest unless an actor was placed meanwhile.
 *
 * Listens only for its own files, from construction to Finish.
 */
class FUnrealCanvasDragImports
{
public:
	FUnrealCanvasDragImports(TArray<FString> InFiles, FString InFolder);
	~FUnrealCanvasDragImports();

	FUnrealCanvasDragImports(const FUnrealCanvasDragImports&) = delete;
	FUnrealCanvasDragImports& operator=(const FUnrealCanvasDragImports&) = delete;

	/** Ends the drag: stops listening and deletes the imports it did not leave in the level. */
	void Finish();

	/**
	 * The file to import into Folder: File itself, or a copy beside it whose name nothing in Folder has yet. Interchange
	 * puts what a file makes in a folder named after the file, whatever name the task asks for, so a second drag of one
	 * file would collide with what the first made and import nothing. The copy takes the file's Content Credentials
	 * sidecar along. A name already used on disk beside File is skipped, so no file there is replaced.
	 */
	static FString MakeUniqueSource(const FString& File, const FString& Folder);

	const TArray<FString>& GetFiles() const
	{
		return Files;
	}

	const FString& GetFolder() const
	{
		return Folder;
	}

private:
	void ExtractAssetsFromFiles(const TArray<FString>& InFiles, TArray<FAssetData>& OutAssets);
	void HandleLevelActorAdded(AActor* Actor);
	void StopListening();

	TArray<FString> Files;
	FString Folder;
	/** What the viewport was given: imported on its first ask, given again on every later one. */
	TArray<FAssetData> Assets;
	/** Every object an import with something placeable made, deleted at the end unless an actor was placed. */
	TArray<TWeakObjectPtr<UObject>> Imported;
	/** What an import with nothing placeable made: never given to the level, deleted at the end. */
	TArray<TWeakObjectPtr<UObject>> Unplaceable;
	bool bImportTried = false;
	bool bPlacedActor = false;
	bool bFinished = false;
	FDelegateHandle ExtractAssetHandle;
	FDelegateHandle ActorAddedHandle;
};
