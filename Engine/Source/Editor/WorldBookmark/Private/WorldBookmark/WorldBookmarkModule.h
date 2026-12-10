// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Delegates/IDelegateInstance.h"
#include "Modules/ModuleInterface.h"
#include "Templates/SharedPointer.h"
#include "UnrealEdMisc.h"
#include "WorldBookmark/IWorldBookmarkModule.h"

class FSpawnTabArgs;
class FTabManager;
class SDockTab;
class SWidget;

/**
 * Module dedicated to the World Bookmark feature
 */
class FWorldBookmarkModule : public IModuleInterface, public UE::WorldBookmark::IWorldBookmarkModule
{
public:
	/**
	 * Called right after the module DLL has been loaded and the module object has been created
	 */
	virtual void StartupModule();

	/**
	 * Called before the module is unloaded, right before the module object is destroyed.
	 */
	virtual void ShutdownModule();

    /** 
     * Capture a bookmark as a string, can be restored with RestoreFromString().
	 */
	static FString CaptureToString();

    /** 
     * Capture a bookmark to the clipboard, can be restored with RestoreFromClipboard().
	 */
	static void CaptureToClipboard();

    /** 
     * Restore a bookmark from the provided string.
	 */
	static bool RestoreFromString(const FString& InBookmarkAsString);

    /** 
     * Restore a bookmark from the clipboard.
	 */
	static bool RestoreFromClipboard();

	TConstArrayView<FColumnEntry> GetColumnEntries() const
	{
		return ColumnEntries;
	}

	/** Delegate broadcast when a column is registered or unregistered, so that open browsers can rebuild their columns and rows. */
	FSimpleMulticastDelegate::RegistrationType& OnColumnsChanged()
	{
		return ColumnsChangedDelegate;
	}

	//~ Begin IWorldBookmarkModule
	virtual void RegisterColumn(FColumnEntry InColumnEntry) override;
	virtual void UnregisterColumn(FName InColumnId) override;
	//~ End IWorldBookmarkModule

private:
	void RegisterWorldBookmarkBrowserTab(TSharedPtr<FTabManager> InTabManager);
	TSharedRef<SDockTab> SpawnWorldBookmarkBrowserTab(const FSpawnTabArgs& Args);
	TSharedRef<SWidget> CreateWorldBookmarkBrowser();

	void OnAddExtraObjectsToDelete(const TArray<UObject*>& InObjectsToDelete, TSet<UObject*>& OutSecondaryObjects);
	void OnMapChanged(UWorld* InWorld, EMapChangeType InMapChangeType);
	void OnDefaultBookmarkChanged(AWorldSettings* InWorldSettings);
	void OnEditorLoadDefaultStartupMap(FCanLoadMap& InOutCanLoadDefaultStartupMap);

	bool IsDefaultBookmarkValid(const AWorldSettings* InWorldSettings) const;
	void ShowInvalidDefaultBookmarkNotification(const FText& InNotificationTitle) const;

	FDelegateHandle OnAddExtraObjectsToDeleteDelegateHandle;
	FDelegateHandle OnMapChangedHandle;
	FDelegateHandle OnDefaultBookmarkChangedHandle;
	FDelegateHandle OnEditorLoadDefaultStartupMapHandle;

	TArray<FName> ClassesToUnregisterOnShutdown;
	TArray<FName> StructsToUnregisterOnShutdown;

	TArray<FColumnEntry> ColumnEntries;
	FSimpleMulticastDelegate ColumnsChangedDelegate;
};
