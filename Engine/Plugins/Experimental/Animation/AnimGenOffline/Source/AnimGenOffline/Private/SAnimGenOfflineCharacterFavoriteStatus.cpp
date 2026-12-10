// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAnimGenOfflineAddCharacterDialog.h"

#include "AnimGenOfflineCharacterFavoriteStore.h"
#include "Containers/Set.h"
#include "ISourceControlModule.h"
#include "ISourceControlOperation.h"
#include "ISourceControlProvider.h"
#include "ISourceControlState.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "SourceControlOperations.h"

namespace UE::AnimGenOffline
{
	void SAnimGenOfflineAddCharacterDialog::RefreshFavoriteSourceControlStatus()
	{
		if (bClosing || !FavoriteStore.IsValid() || !FavoriteStore->IsSourceControlAvailable())
		{
			return;
		}

		TArray<FString> Filenames;
		FavoriteStore->GetFavoriteFilenames(Filenames);
		if (Filenames.IsEmpty())
		{
			return;
		}

		ISourceControlProvider& Provider = ISourceControlModule::Get().GetProvider();
		const FName ProviderName = Provider.GetName();
		const TWeakPtr<SAnimGenOfflineAddCharacterDialog> WeakDialog = SharedThis(this);
		const auto ApplyCachedStatus = [WeakDialog, ProviderName](const TArray<FString>& StatusFilenames)
			{
				const TSharedPtr<SAnimGenOfflineAddCharacterDialog> Dialog = WeakDialog.Pin();
				if (!Dialog || Dialog->bClosing || !Dialog->FavoriteStore.IsValid())
				{
					return;
				}
				if (!Dialog->FavoriteStore->IsSourceControlAvailable())
				{
					return;
				}

				ISourceControlProvider& CurrentProvider = ISourceControlModule::Get().GetProvider();
				if (CurrentProvider.GetName() != ProviderName)
				{
					return;
				}

				TSet<FName> LocalFavoriteIds;
				Dialog->FavoriteStore->GetLocalFavoriteIds(LocalFavoriteIds, EStateCacheUsage::Use);
				TArray<FSourceControlStateRef> States;
				States.Reserve(StatusFilenames.Num());
				if (CurrentProvider.GetState(StatusFilenames, States, EStateCacheUsage::Use) != ECommandResult::Succeeded)
				{
					return;
				}

				TSet<FString> KnownFilenames;
				KnownFilenames.Reserve(States.Num());
				for (const FSourceControlStateRef& State : States)
				{
					if (State->IsUnknown())
					{
						continue;
					}
					FString Filename = FPaths::ConvertRelativePathToFull(State->GetFilename());
					FPaths::NormalizeFilename(Filename);
					KnownFilenames.Add(MoveTemp(Filename));
				}

				TSet<FName> KnownFavoriteIds;
				KnownFavoriteIds.Reserve(KnownFilenames.Num());
				for (const FAnimGenOfflineStoredCharacterFavorite& StoredFavorite : Dialog->FavoriteStore->GetFavorites())
				{
					if (StoredFavorite.Asset.IsNull())
					{
						continue;
					}
					FString Filename = FPackageName::LongPackageNameToFilename(
						StoredFavorite.Asset.ToSoftObjectPath().GetLongPackageName(), FPackageName::GetAssetPackageExtension());
					Filename = FPaths::ConvertRelativePathToFull(Filename);
					FPaths::NormalizeFilename(Filename);
					if (KnownFilenames.Contains(Filename))
					{
						KnownFavoriteIds.Add(StoredFavorite.Favorite.FavoriteId);
					}
				}

				bool bStatusChanged = false;
				for (const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& Item : Dialog->FavoriteItems)
				{
					if (!Item || !KnownFavoriteIds.Contains(Item->Favorite.FavoriteId))
					{
						continue;
					}
					const bool bIsLocalOnly = LocalFavoriteIds.Contains(Item->Favorite.FavoriteId);
					if (Item->bIsLocalOnly != bIsLocalOnly)
					{
						Item->bIsLocalOnly = bIsLocalOnly;
						Item->ToolTipText = FText::GetEmpty();
						bStatusChanged = true;
					}
				}
				if (bStatusChanged && Dialog->FavoriteTileView.IsValid())
				{
					Dialog->FavoriteTileView->RequestListRefresh();
				}
			};

		ApplyCachedStatus(Filenames);
		const FSourceControlOperationComplete Completion = FSourceControlOperationComplete::CreateLambda(
			[ApplyCachedStatus, Filenames](const FSourceControlOperationRef& Operation, ECommandResult::Type Result)
			{
				if (Result == ECommandResult::Succeeded)
				{
					ApplyCachedStatus(Filenames);
				}
			});
		Provider.Execute(ISourceControlOperation::Create<FUpdateStatus>(), Filenames, EConcurrency::Asynchronous, Completion);
	}
}
