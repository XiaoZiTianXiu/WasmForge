// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EditorUndoClient.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "AssetRegistry/IAssetRegistry.h"

class AActor;

struct FAssetData;

class FLoreSourceControlFocus : public TSharedFromThis<FLoreSourceControlFocus>, public FEditorUndoClient
{
public:
	FLoreSourceControlFocus();
	~FLoreSourceControlFocus();

public:
	/** Initializes the component */
	void Initialize();

	/** Focuses the given file in the view port */
	bool FocusViewport(const FString& File);

	/** Focuses the given file in the content browser. */
	bool FocusContentBrowser(const FString& File);

	/** Focuses the given file in the reference viewer. */
	bool FocusReferenceViewer(const FString& File);

	/** Focuses the given file in the history viewer. */
	bool FocusHistoryViewer(const FString& File);

	/** Flags */
	bool IsFocusableInViewport(const FString& File);
	bool IsFocusableInContentBrowser(const FString& File);
	bool IsFocusableInReferenceViewer(const FString& File);
	bool IsFocusableInHistoryViewer(const FString& File);

private:
	void GatherFocusableData(const FString& Filename);
	bool GatherFileActors(TArray<AActor*>& OutActors, const FString& InFile);
	bool GatherFileReferencingActors(TArray<AActor*>& OutActors, const FString& InFile);
	bool GatherFileAssetDatas(TArray<FAssetData>& OutAssets, const FString& InFile);
	bool GatherFileAssetIdentifiers(TArray<FAssetIdentifier>& OutAssetIdentifiers, const FString& InFile);

	void OnActorAdded(AActor* InActor);
	void OnActorRemoved(AActor* InActor);
	void OnActorListChanged();
	void OnActorListAccess();

	void PostUndo(bool bSuccess);
	void PostRedo(bool bSuccess);

	void OnMapOpened(const FString& InFilename, bool bAsTemplate);
	void OnMapChanged(uint32 Flags);
	void OnPackageSavedWithContextEvent(const FString& InFilename, UPackage* InPackage, FObjectPostSaveContext InContext);

	void OnAssetAdded(const FAssetData& InAssetData);
	void OnAssetRemoved(const FAssetData& InAssetData);

	void InvalidateCache();
	void InvalidateCache(const FAssetData& InAssetData);
	void InvalidateCache(const FString& InFilename);

	bool ShowLoadLevelModal();

	/** The source files and their associated actors */
	TMultiMap<FString, TWeakObjectPtr<AActor>> SourceFileActors;

	/** The actor and its associated source file */
	TMap<TWeakObjectPtr<AActor>, FString> ActorSourceFiles;

	/** The actor currently being focused on */
	FString FocusMapFilename;
	FString FocusActorFilename;

	/** The cycle count of actors in the viewport */
	int32 FocusActorCycleCount;

	/** The map containing focus information */
	TMap<FString, bool> FocusableInViewport;
	TMap<FString, bool> FocusableInContentBrowser;
	TMap<FString, bool> FocusableInReferenceViewer;

	/** The delegate handles for various events */
	FDelegateHandle OnActorDeletedHandle;
	FDelegateHandle OnActorAddedHandle;
	FDelegateHandle OnActorListChangedHandle;

	/** Flags */
	bool bActorListChanged = false;
};