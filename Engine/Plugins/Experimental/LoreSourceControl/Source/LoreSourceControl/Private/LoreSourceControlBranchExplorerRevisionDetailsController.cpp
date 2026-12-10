// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlBranchExplorerRevisionDetailsController.h"
#include "AssetDefinition.h"
#include "AssetDefinitionRegistry.h"
#include "LoreSourceControlBranchExplorerUtils.h"
#include "LoreSourceControlModule.h"
#include "LoreSourceControlProvider.h"
#include "Misc/Paths.h"
#include "SourceControlOperations.h"
#include "UObject/Class.h"
#include "UObject/TopLevelAssetPath.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogLoreBranchExplorerRevisionDetails, Log, All);

FLoreSourceControlBranchExplorerRevisionDetailsController::FLoreSourceControlBranchExplorerRevisionDetailsController(FLoreSourceControlBranchExplorerCache& InCache)
	: Cache(InCache)
{
}

void FLoreSourceControlBranchExplorerRevisionDetailsController::RequestDetails(const FString& InRepositoryRoot, const FString& InBranchId, const FString& InRevisionId)
{
	FLoreBranchExplorerBranchContext* Context = Cache.FindContext(InRepositoryRoot, InBranchId);
	if (Context == nullptr || InRevisionId.IsEmpty())
	{
		return;
	}

	TSharedPtr<FLoreBranchExplorerRevisionData> Revision = Context->Revisions.FindRef(InRevisionId);
	if (!Revision.IsValid())
	{
		Revision = Cache.FindRevision(InRepositoryRoot, InRevisionId);
		if (Revision.IsValid())
		{
			Context->Revisions.Add(InRevisionId, Revision);
		}
	}

	if (!Revision.IsValid())
	{
		FetchRevision(InRepositoryRoot, InBranchId, InRevisionId);
	}
	else if (!Revision->Files.IsSet())
	{
		FetchFiles(InRepositoryRoot, InRevisionId);
	}

	OnDetailsChangedDelegate.Broadcast(InRevisionId);
}

bool FLoreSourceControlBranchExplorerRevisionDetailsController::IsRevisionLoading(const FString& InRepositoryRoot, const FString& InRevisionId) const
{
	return RevisionsInFlight.Contains(TPair<FString, FString>(InRepositoryRoot, InRevisionId));
}

bool FLoreSourceControlBranchExplorerRevisionDetailsController::IsFilesLoading(const FString& InRepositoryRoot, const FString& InRevisionId) const
{
	return FilesInFlight.Contains(TPair<FString, FString>(InRepositoryRoot, InRevisionId));
}

void FLoreSourceControlBranchExplorerRevisionDetailsController::Reset()
{
	RevisionsInFlight.Empty();
	FilesInFlight.Empty();
}

FLoreSourceControlBranchExplorerRevisionDetailsChanged& FLoreSourceControlBranchExplorerRevisionDetailsController::OnDetailsChanged()
{
	return OnDetailsChangedDelegate;
}

void FLoreSourceControlBranchExplorerRevisionDetailsController::FetchRevision(const FString& InRepositoryRoot, const FString& InBranchId, const FString& InRevisionId)
{
	const TPair<FString, FString> RequestKey(InRepositoryRoot, InRevisionId);
	if (RevisionsInFlight.Contains(RequestKey))
	{
		return;
	}

	TSharedRef<FGetChangelistDetails> Operation = ISourceControlOperation::Create<FGetChangelistDetails>();
	Operation->SetChangelistNumber(InRevisionId);

	RevisionsInFlight.Add(RequestKey);
	FLoreSourceControlModule::Get().GetProvider().Execute(Operation, TArray<FString>{ InRepositoryRoot }, EConcurrency::Asynchronous,
		FSourceControlOperationComplete::CreateSPLambda(this,
			[this, RequestKey, InRepositoryRoot, InBranchId, InRevisionId](const FSourceControlOperationRef& InOperation, ECommandResult::Type InResult)
			{
				// Dropped when a reset happened since the request
				if (RevisionsInFlight.Remove(RequestKey) == 0)
				{
					return;
				}

				// Left uncached so the next request tries again
				const TArray<TMap<FString, FString>>& Details = StaticCastSharedRef<FGetChangelistDetails>(InOperation)->GetChangelistDetails();
				if (InResult != ECommandResult::Succeeded || Details.IsEmpty())
				{
					UE_LOGF(LogLoreBranchExplorerRevisionDetails, Warning, "Failed to fetch revision %ls.", *InRevisionId);
					OnDetailsChangedDelegate.Broadcast(InRevisionId);
					return;
				}

				// Gone when its branch was deleted since the request
				FLoreBranchExplorerBranchContext* Context = Cache.FindContext(InRepositoryRoot, InBranchId);
				if (Context == nullptr)
				{
					OnDetailsChangedDelegate.Broadcast(InRevisionId);
					return;
				}

				// A history may have listed it meanwhile
				TSharedPtr<FLoreBranchExplorerRevisionData> Revision = Cache.FindRevision(InRepositoryRoot, InRevisionId);
				if (!Revision.IsValid())
				{
					Revision = LoreSourceControlBranchExplorerUtils::MakeRevisionData(Details[0]);
				}
				Context->Revisions.Add(InRevisionId, Revision);

				if (!Revision->Files.IsSet())
				{
					FetchFiles(InRepositoryRoot, InRevisionId);
				}
				OnDetailsChangedDelegate.Broadcast(InRevisionId);
			}
		)
	);
}

void FLoreSourceControlBranchExplorerRevisionDetailsController::FetchFiles(const FString& InRepositoryRoot, const FString& InRevisionId)
{
	const TPair<FString, FString> RequestKey(InRepositoryRoot, InRevisionId);
	if (FilesInFlight.Contains(RequestKey))
	{
		return;
	}

	TSharedRef<FLoreGetSnapshotFileList> Operation = ISourceControlOperation::Create<FLoreGetSnapshotFileList>();
	Operation->SetTargetSnapshot(FString(InRevisionId));
	Operation->SetTargetMetadataRequested(true);

	FilesInFlight.Add(RequestKey);
	FLoreSourceControlModule::Get().GetProvider().Execute(Operation, TArray<FString>{ InRepositoryRoot }, EConcurrency::Asynchronous,
		FSourceControlOperationComplete::CreateSPLambda(this,
			[this, RequestKey, InRepositoryRoot, InRevisionId](const FSourceControlOperationRef& InOperation, ECommandResult::Type InResult)
			{
				// Dropped when a reset happened since the request
				if (FilesInFlight.Remove(RequestKey) == 0)
				{
					return;
				}

				// Left unset so the next request tries again
				if (InResult != ECommandResult::Succeeded)
				{
					UE_LOGF(LogLoreBranchExplorerRevisionDetails, Warning, "Failed to fetch the files of revision %ls.", *InRevisionId);
					OnDetailsChangedDelegate.Broadcast(InRevisionId);
					return;
				}

				// Gone when its contexts were dropped since the request
				if (const TSharedPtr<FLoreBranchExplorerRevisionData> Revision = Cache.FindRevision(InRepositoryRoot, InRevisionId))
				{
					OnFilesFetched(*Revision, StaticCastSharedRef<FLoreGetSnapshotFileList>(InOperation)->GetAssetsList());
				}
				OnDetailsChangedDelegate.Broadcast(InRevisionId);
			}
		)
	);
}

void FLoreSourceControlBranchExplorerRevisionDetailsController::OnFilesFetched(FLoreBranchExplorerRevisionData& InOutRevision, const TArray<FLoreSourceControlAssetRef>& InAssets)
{
	TArray<TSharedPtr<FLoreBranchExplorerRevisionFileData>>& Files = InOutRevision.Files.Emplace();
	Files.Reserve(InAssets.Num());

	for (const FLoreSourceControlAssetRef& Asset : InAssets)
	{
		TSharedPtr<FLoreBranchExplorerRevisionFileData> File = MakeShared<FLoreBranchExplorerRevisionFileData>();
		if (Asset->SnapshotState == TEXT("add"))
		{
			File->State = ELoreBranchExplorerFileState::Added;
		}
		else if (Asset->SnapshotState == TEXT("removed"))
		{
			File->State = ELoreBranchExplorerFileState::Removed;
		}
		else if (Asset->SnapshotState == TEXT("modified"))
		{
			File->State = ELoreBranchExplorerFileState::Modified;
		}
		else
		{
			UE_LOGF(LogLoreBranchExplorerRevisionDetails, Warning, "Unknown state '%ls' for file %ls of revision %ls.", *Asset->SnapshotState, *Asset->FilePath, *InOutRevision.Id);
			continue;
		}

		File->Name = Asset->AssetName.IsEmpty() ? FPaths::GetCleanFilename(Asset->FilePath) : Asset->AssetName;
		File->AssetType = GetAssetType(Asset->AssetClass);
		File->RelativeFilePath = Asset->FilePath;
		Files.Add(MoveTemp(File));
	}

	// Grouped by state, then files that hold no asset, which have no type, go first
	Files.Sort([](const TSharedPtr<FLoreBranchExplorerRevisionFileData>& Lhs, const TSharedPtr<FLoreBranchExplorerRevisionFileData>& Rhs)
	{
		if (Lhs->State != Rhs->State)
		{
			return Lhs->State < Rhs->State;
		}
		if (Lhs->AssetType.IsEmpty() != Rhs->AssetType.IsEmpty())
		{
			return Lhs->AssetType.IsEmpty();
		}
		return Lhs->Name < Rhs->Name;
	});
}

FString FLoreSourceControlBranchExplorerRevisionDetailsController::GetAssetType(const FString& InAssetClass)
{
	if (const FString* AssetType = AssetTypes.Find(InAssetClass))
	{
		return *AssetType;
	}

	FString AssetType = InAssetClass;
	if (const UClass* AssetClass = FindObject<UClass>(FTopLevelAssetPath(InAssetClass)))
	{
		AssetType = AssetClass->GetName();
		if (const UAssetDefinitionRegistry* AssetDefinitionRegistry = UAssetDefinitionRegistry::Get())
		{
			if (const UAssetDefinition* AssetDefinition = AssetDefinitionRegistry->GetAssetDefinitionForClass(AssetClass))
			{
				AssetType = AssetDefinition->GetAssetDisplayName().ToString();
			}
		}
	}

	AssetTypes.Add(InAssetClass, AssetType);
	return AssetType;
}
