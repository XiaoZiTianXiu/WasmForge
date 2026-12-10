// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"
#include "Templates/Tuple.h"
#include "ILoreSourceControlBranchExplorerController.h"
#include "LoreSourceControlBranchExplorerCache.h"
#include "LoreSourceControlSchema.h"

/** Loads the details and the files of the revisions shown in the branch explorer into the cache of the explorer */
class FLoreSourceControlBranchExplorerRevisionDetailsController : public TSharedFromThis<FLoreSourceControlBranchExplorerRevisionDetailsController>
{
public:
	/** The cache is owned by the explorer controller, which must outlive it */
	explicit FLoreSourceControlBranchExplorerRevisionDetailsController(FLoreSourceControlBranchExplorerCache& InCache);

	/** Broadcasts the details of the given revision, fetching what the context of the given branch is missing; the context must exist */
	void RequestDetails(const FString& InRepositoryRoot, const FString& InBranchId, const FString& InRevisionId);
	bool IsRevisionLoading(const FString& InRepositoryRoot, const FString& InRevisionId) const;
	bool IsFilesLoading(const FString& InRepositoryRoot, const FString& InRevisionId) const;
	/** Drops the responses of the requests in flight */
	void Reset();

	FLoreSourceControlBranchExplorerRevisionDetailsChanged& OnDetailsChanged();

private:
	/** Adds the revision to the context of the given branch, then fetches its files */
	void FetchRevision(const FString& InRepositoryRoot, const FString& InBranchId, const FString& InRevisionId);
	void FetchFiles(const FString& InRepositoryRoot, const FString& InRevisionId);
	void OnFilesFetched(FLoreBranchExplorerRevisionData& InOutRevision, const TArray<FLoreSourceControlAssetRef>& InAssets);
	/** Display name of the asset definition for the given class, the class path when unknown, empty for no class */
	FString GetAssetType(const FString& InAssetClass);

	FLoreSourceControlBranchExplorerCache& Cache;
	/** Keyed by repository root and revision, as revision ids repeat across repositories */
	TSet<TPair<FString, FString>> RevisionsInFlight;
	TSet<TPair<FString, FString>> FilesInFlight;
	TMap<FString, FString> AssetTypes;
	FLoreSourceControlBranchExplorerRevisionDetailsChanged OnDetailsChangedDelegate;
};
