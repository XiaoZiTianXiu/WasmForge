// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ISourceControlProvider.h"

class FLoreSourceControlClientInfo
{
public:
	FLoreSourceControlClientInfo();
	~FLoreSourceControlClientInfo();

public:
	/** Gives the component a chance to do periodic processing. */
	void Tick();

	/** Resets the client info. */
	void Reset();

	/** Returns the user information */
	FString GetUserId() const;
	FString GetUserName() const;

	/** Returns the latest project snapshot */
	FString GetLatestSnapshotId() const;
	FString GetLatestSnapshotId(const FString& InPath) const;
	uint64 GetLatestSnapshotSequence() const;
	uint64 GetLatestSnapshotSequence(const FString& InPath) const;

	/** Returns the local project snapshot */
	FString GetLocalSnapshotId() const;
	FString GetLocalSnapshotId(const FString& InPath) const;
	uint64 GetLocalSnapshotSequence() const;
	uint64 GetLocalSnapshotSequence(const FString& InPath) const;

	/** Returns whether the client is rewound */
	bool IsLocalRewound() const;
	bool IsLocalRewound(const FString& InPath) const;

private:
	/** Registers callbacks to monitor changes in the project directories */
	void RegisterProjectDirectoryWatchers();
	void RegisterProjectDirectoryWatcher(const FString& InDirectory);
	void RegisterProjectDirectoryWatcherHierarchical(const FString& InDirectory);
	void RegisterProjectDirectoryWatcherExcludingLore(const FString& InDirectory);

	/** Unregisters callbacks to monitor changes in the project directories */
	void UnregisterProjectDirectoryWatchers();

	/** Callback executed when a change happens in the project root directory */
	void OnProjectRootChanged(const TArray<struct FFileChangeData>& InChanges);
	/** Callback executed when a change happens in the project sub directories */
	void OnProjectSubFolderChanged(const TArray<struct FFileChangeData>& InChanges);

	/* To handle project directory changes */
	void UpdateProjectDirectory(const FString& NewProjectDirectory);

private:
	/** Register callback to monitor changes in custom projects */
	void RegisterCustomProjectsChangedDelegate();

	/** Unregister callback to monitor changes in custom projects */
	void UnregisterCustomProjectsChangedDelegate();

	/** Callback executed when a change happens in custom projects */
	void OnCustomProjectsChanged();

protected:
	/** Handle to the registered OnCustomProjectsChanged delegate */
	FDelegateHandle OnCustomProjectsChangedDelegateHandle;

	/** Handles to the registered OnDirectoryChanged delegates */
	TMap<FString, FDelegateHandle> OnDirectoryChangedHandles;

	/** ProjectDirectoryChange Files */
	TSet<FString> ProjectChanges;

	/** Project directory that is being watched */
	FString ProjectDirectory;

	/** ProjectDirectoryChange Timer */
	double SecondsLastDirectoryChange;

	/** Hard refresh */
	bool bHardRefreshRequested;
	bool bHardRefreshInFlight;
};