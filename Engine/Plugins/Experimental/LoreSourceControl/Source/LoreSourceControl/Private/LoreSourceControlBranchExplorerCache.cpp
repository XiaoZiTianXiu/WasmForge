// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlBranchExplorerCache.h"

FLoreBranchExplorerBranchContext* FLoreSourceControlBranchExplorerCache::FindContext(const FString& InRepositoryRoot, const FString& InBranchId)
{
	TMap<FString, FLoreBranchExplorerBranchContext>* RepositoryContexts = Contexts.Find(InRepositoryRoot);
	return RepositoryContexts != nullptr ? RepositoryContexts->Find(InBranchId) : nullptr;
}

const FLoreBranchExplorerBranchContext* FLoreSourceControlBranchExplorerCache::FindContext(const FString& InRepositoryRoot, const FString& InBranchId) const
{
	const TMap<FString, FLoreBranchExplorerBranchContext>* RepositoryContexts = Contexts.Find(InRepositoryRoot);
	return RepositoryContexts != nullptr ? RepositoryContexts->Find(InBranchId) : nullptr;
}

FLoreBranchExplorerBranchContext& FLoreSourceControlBranchExplorerCache::FindOrAddContext(const FString& InRepositoryRoot, const FString& InBranchId)
{
	return Contexts.FindOrAdd(InRepositoryRoot).FindOrAdd(InBranchId);
}

TSharedPtr<FLoreBranchExplorerRevisionData> FLoreSourceControlBranchExplorerCache::FindRevision(const FString& InRepositoryRoot, const FString& InRevisionId) const
{
	if (const TMap<FString, FLoreBranchExplorerBranchContext>* RepositoryContexts = Contexts.Find(InRepositoryRoot))
	{
		for (const TPair<FString, FLoreBranchExplorerBranchContext>& Entry : *RepositoryContexts)
		{
			if (const TSharedPtr<FLoreBranchExplorerRevisionData>* Revision = Entry.Value.Revisions.Find(InRevisionId))
			{
				return *Revision;
			}
		}
	}
	return nullptr;
}

void FLoreSourceControlBranchExplorerCache::RemoveContext(const FString& InRepositoryRoot, const FString& InBranchId)
{
	if (TMap<FString, FLoreBranchExplorerBranchContext>* RepositoryContexts = Contexts.Find(InRepositoryRoot))
	{
		RepositoryContexts->Remove(InBranchId);
	}
}

void FLoreSourceControlBranchExplorerCache::Reset()
{
	Contexts.Empty();
}
