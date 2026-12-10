// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"
#include "ILoreSourceControlBranchExplorerController.h"

/** What the branch explorer loaded of a branch */
struct FLoreBranchExplorerBranchContext
{
	/** The loaded history, newest revision first */
	TArray<TSharedPtr<FLoreBranchExplorerRevisionData>> History;
	/** The listed revisions and the ones fetched on their own, keyed by revision; shared with the other contexts of the repository */
	TMap<FString, TSharedPtr<FLoreBranchExplorerRevisionData>> Revisions;
	/** The revision number each listed restore brought back, keyed by the restore revision */
	TMap<FString, int64> RestoredNumbers;
	/** The branch heads when the first page was last fetched */
	FString HeadLocal;
	FString HeadRemote;
	/** Identifies the latest history request, older responses are dropped */
	uint32 RequestId = 0;
	bool bRequestInFlight = false;
	bool bLastRevisionLoaded = false;
	/** Stops the paging until the history is requested again or the branch list refreshes */
	bool bNextPageFailed = false;
};

/** Everything the branch explorer loaded, keyed by repository root and then by branch */
class FLoreSourceControlBranchExplorerCache
{
public:
	FLoreBranchExplorerBranchContext* FindContext(const FString& InRepositoryRoot, const FString& InBranchId);
	const FLoreBranchExplorerBranchContext* FindContext(const FString& InRepositoryRoot, const FString& InBranchId) const;
	FLoreBranchExplorerBranchContext& FindOrAddContext(const FString& InRepositoryRoot, const FString& InBranchId);
	/** The given revision when any context of the repository holds it, null otherwise */
	TSharedPtr<FLoreBranchExplorerRevisionData> FindRevision(const FString& InRepositoryRoot, const FString& InRevisionId) const;
	void RemoveContext(const FString& InRepositoryRoot, const FString& InBranchId);
	void Reset();

private:
	TMap<FString, TMap<FString, FLoreBranchExplorerBranchContext>> Contexts;
};
