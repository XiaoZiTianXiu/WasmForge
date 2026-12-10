// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAnimGenOfflineAddCharacterDialog.h"

#include "ProfilingDebugging/MiscTrace.h"
#include "AnimGenOfflineFavoriteThumbnailLoader.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/Texture2D.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ObjectTools.h"
#include "Styling/SlateBrush.h"
#include "ThumbnailExternalCache.h"

namespace UE::AnimGenOffline
{
	void SAnimGenOfflineAddCharacterDialog::CancelFavoriteThumbnails()
	{
		check(IsInGameThread());
		PendingThumbnailItems.Reset();
		ActiveThumbnailItems.Reset();
		TArray<TSharedPtr<FStreamableHandle>> PreviousHandles;
		PreviousHandles.Reserve(FavoriteItems.Num());
		for (const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& Item : FavoriteItems)
		{
			if (!Item)
			{
				continue;
			}
			if (Item->ThumbnailRequest)
			{
				if (!Item->ThumbnailRequest->bComplete.Load() && !Item->ThumbnailRequest->bCanceled.Load())
				{
					TRACE_BOOKMARK(TEXT("AnimGenOffline Thumbnail cancel requested Request=%p"), Item->ThumbnailRequest.Get());
				}
				Item->ThumbnailRequest->bCanceled.Store(true);
				Item->ThumbnailRequest.Reset();
			}
			if (Item->ThumbnailLoadHandle)
			{
				PreviousHandles.Add(MoveTemp(Item->ThumbnailLoadHandle));
			}
		}
		for (const TSharedPtr<FStreamableHandle>& Handle : PreviousHandles)
		{
			if (Handle)
			{
				Handle->CancelHandle();
			}
		}
	}

	EVisibility SAnimGenOfflineAddCharacterDialog::GetFavoriteProgressVisibility() const
	{
		if (bClosing)
		{
			return EVisibility::Collapsed;
		}
		const bool bDiscoveringFavorites = bAsyncInitialization && bInitializing && InitializationStage <= EInitializationStage::BuildFavorites;
		if (bDiscoveringFavorites)
		{
			return EVisibility::HitTestInvisible;
		}
		for (const TWeakPtr<FAnimGenOfflineCharacterFavoriteItem>& PendingItem : PendingThumbnailItems)
		{
			const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Item = PendingItem.Pin();
			if (Item && FavoriteItems.Contains(Item) && FilteredFavoriteItems.Contains(Item) &&
				!Item->CapturedThumbnailBrush && !Item->bThumbnailLoadRequested)
			{
				return EVisibility::HitTestInvisible;
			}
		}
		for (const TWeakPtr<FAnimGenOfflineCharacterFavoriteItem>& ActiveItem : ActiveThumbnailItems)
		{
			const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Item = ActiveItem.Pin();
			if (!Item || !FavoriteItems.Contains(Item))
			{
				continue;
			}
			if ((Item->ThumbnailRequest && !Item->ThumbnailRequest->bCanceled.Load()) ||
				(Item->ThumbnailLoadHandle && !Item->ThumbnailLoadHandle->HasLoadCompleted() && !Item->ThumbnailLoadHandle->WasCanceled()))
			{
				return EVisibility::HitTestInvisible;
			}
		}
		return EVisibility::Collapsed;
	}

	void SAnimGenOfflineAddCharacterDialog::QueueFavoriteThumbnail(const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& Item)
	{
		check(IsInGameThread());
		if (bClosing || !Item || Item->CapturedThumbnailBrush.IsValid() || Item->bThumbnailLoadRequested)
		{
			return;
		}
		const bool bAlreadyQueued = PendingThumbnailItems.ContainsByPredicate([&Item](const TWeakPtr<FAnimGenOfflineCharacterFavoriteItem>& PendingItem)
			{
				return PendingItem.Pin() == Item;
			});
		if (bAlreadyQueued || ApplyCachedFavoriteThumbnail(Item))
		{
			return;
		}
		PendingThumbnailItems.Add(Item);
		EnsureFavoriteThumbnailTimer();
	}

	void SAnimGenOfflineAddCharacterDialog::EnsureFavoriteThumbnailTimer()
	{
		if (!ThumbnailTimer)
		{
			ThumbnailTimer = RegisterActiveTimer(0.0f,
				FWidgetActiveTimerDelegate::CreateSP(this, &SAnimGenOfflineAddCharacterDialog::LoadFavoriteThumbnailOnTick));
		}
	}

	bool SAnimGenOfflineAddCharacterDialog::ApplyCachedFavoriteThumbnail(const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& Item)
	{
		check(IsInGameThread());
		if (!Item || Item->bThumbnailCacheChecked)
		{
			return false;
		}
		Item->bThumbnailCacheChecked = true;
		TArray<FAnimGenOfflineFavoriteThumbnailSource> Sources;
		GatherFavoriteThumbnailSources(*Item, Sources);
		if (Sources.IsEmpty())
		{
			return false;
		}
		const FAnimGenOfflineCachedFavoriteThumbnail Cached = FindCachedFavoriteThumbnail(Sources);
		if (!Cached.bResolved)
		{
			return false;
		}
		Item->bThumbnailLoadRequested = true;
		if (Cached.Texture)
		{
			AssignThumbnailTexture(*Item, *Cached.Texture);
		}
		const bool bFavoriteCapture = Item->bHasFavoriteThumbnailSource && Cached.SourceIndex == 0;
		if (!bFavoriteCapture && !Item->ThumbnailTexturePath.IsNull())
		{
			RequestFavoriteThumbnailTexture(Item);
			if (Item->ThumbnailLoadHandle)
			{
				ActiveThumbnailItems.Add(Item);
				EnsureFavoriteThumbnailTimer();
			}
		}
		return true;
	}

	EActiveTimerReturnType SAnimGenOfflineAddCharacterDialog::LoadFavoriteThumbnailOnTick(double CurrentTime, float DeltaTime)
	{
		check(IsInGameThread());
		if (bClosing)
		{
			CancelFavoriteThumbnails();
			ThumbnailTimer.Reset();
			return EActiveTimerReturnType::Stop;
		}
		PendingThumbnailItems.RemoveAll([this](const TWeakPtr<FAnimGenOfflineCharacterFavoriteItem>& PendingItem)
		{
			const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Item = PendingItem.Pin();
			return !Item || !FavoriteItems.Contains(Item) || !FilteredFavoriteItems.Contains(Item) ||
				Item->CapturedThumbnailBrush || Item->bThumbnailLoadRequested;
		});
		for (int32 ItemIndex = 0; ItemIndex < ActiveThumbnailItems.Num(); ++ItemIndex)
		{
			const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Item = ActiveThumbnailItems[ItemIndex].Pin();
			if (!Item || !FavoriteItems.Contains(Item))
			{
				ActiveThumbnailItems.RemoveAt(ItemIndex--, EAllowShrinking::No);
				continue;
			}
			if (Item->ThumbnailLoadHandle && Item->ThumbnailLoadHandle->WasCanceled())
			{
				Item->ThumbnailLoadHandle.Reset();
			}
			if (Item->ThumbnailRequest && Item->ThumbnailRequest->bComplete.Load())
			{
				const TSharedPtr<FAnimGenOfflineFavoriteThumbnailRequest, ESPMode::ThreadSafe> Request = MoveTemp(Item->ThumbnailRequest);
				if (!Request)
				{
					continue;
				}
				if (!Request->bCanceled.Load())
				{
					UTexture2D* ThumbnailTexture = CreateCapturedThumbnailBrush(*Item, Request->Thumbnail);
					if (ThumbnailTexture || Request->SourceIndex == INDEX_NONE)
					{
						AddCachedFavoriteThumbnail(*Request, ThumbnailTexture);
					}
				}
				const bool bFavoriteCapture = Item->bHasFavoriteThumbnailSource && Request->SourceIndex == 0;
				if (!bFavoriteCapture && !Item->ThumbnailTexturePath.IsNull())
				{
					RequestFavoriteThumbnailTexture(Item);
				}
			}
			if (!Item->ThumbnailRequest && !Item->ThumbnailLoadHandle)
			{
				ActiveThumbnailItems.RemoveAt(ItemIndex--, EAllowShrinking::No);
			}
		}
		while (!PendingThumbnailItems.IsEmpty() && CanStartFavoriteThumbnailLoad())
		{
			const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> Item = PendingThumbnailItems[0].Pin();
			PendingThumbnailItems.RemoveAt(0, EAllowShrinking::No);
			if (!Item || !FavoriteItems.Contains(Item) || !FilteredFavoriteItems.Contains(Item))
			{
				continue;
			}
			RequestFavoriteThumbnail(Item);
		}
		if (PendingThumbnailItems.IsEmpty() && ActiveThumbnailItems.IsEmpty())
		{
			ThumbnailTimer.Reset();
			return EActiveTimerReturnType::Stop;
		}
		return EActiveTimerReturnType::Continue;
	}

	void SAnimGenOfflineAddCharacterDialog::GatherFavoriteThumbnailSources(FAnimGenOfflineCharacterFavoriteItem& Item,
		TArray<FAnimGenOfflineFavoriteThumbnailSource>& OutSources)
	{
		check(IsInGameThread());
		OutSources.Reset(3);
		TArray<FSoftObjectPath, TInlineAllocator<3>> Paths;
		Paths.Add(Item.FavoriteAssetPath);
		Paths.AddUnique(Item.ThumbnailAssetPath);
		Paths.AddUnique(Item.ThumbnailMeshPath);
		const IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		const FString ProjectCacheFilename = FPaths::ProjectDir() / FThumbnailExternalCache::GetCachedEditorThumbnailsFilename();
		for (const FSoftObjectPath& Path : Paths)
		{
			if (Path.IsNull())
			{
				continue;
			}
			const FAssetData AssetData = Registry.GetAssetByObjectPath(Path);
			if (!AssetData.IsValid())
			{
				continue;
			}
			if (AssetData.IsInstanceOf(UTexture2D::StaticClass()) && Item.ThumbnailTexturePath.IsNull())
			{
				Item.ThumbnailTexturePath = Path;
			}
			Item.bHasFavoriteThumbnailSource |= Path == Item.FavoriteAssetPath;
			FAnimGenOfflineFavoriteThumbnailSource& Source = OutSources.AddDefaulted_GetRef();
			const FString AssetFullName = AssetData.GetFullName();
			if (const FObjectThumbnail* Cached = ThumbnailTools::FindCachedThumbnail(AssetFullName))
			{
				Source.CachedThumbnail = *Cached;
			}
			Source.AssetFullName = FName(*AssetFullName);
			FPackageName::TryConvertLongPackageNameToFilename(AssetData.PackageName.ToString(), Source.PackageFilename,
				FPackageName::GetAssetPackageExtension());
			Source.ExternalCacheFilenames.Add(ProjectCacheFilename);
			const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPluginFromPath(Path.ToString());
			if (Plugin)
			{
				Source.ExternalCacheFilenames.Add(Plugin->GetBaseDir() / FThumbnailExternalCache::GetCachedEditorThumbnailsFilename());
			}
		}
	}

	void SAnimGenOfflineAddCharacterDialog::RequestFavoriteThumbnail(const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& Item)
	{
		check(IsInGameThread());
		if (bClosing || !Item || Item->CapturedThumbnailBrush || Item->bThumbnailLoadRequested)
		{
			return;
		}
		Item->bThumbnailLoadRequested = true;
		TArray<FAnimGenOfflineFavoriteThumbnailSource> Sources;
		GatherFavoriteThumbnailSources(*Item, Sources);
		Item->ThumbnailRequest = LoadFavoriteThumbnailAsync(MoveTemp(Sources));
		if (Item->ThumbnailRequest)
		{
			ActiveThumbnailItems.Add(Item);
		}
		else
		{
			Item->bThumbnailLoadRequested = false;
			QueueFavoriteThumbnail(Item);
		}
	}

	void SAnimGenOfflineAddCharacterDialog::AssignThumbnailTexture(FAnimGenOfflineCharacterFavoriteItem& Item, UTexture2D& Texture)
	{
		Item.CapturedThumbnailTexture.Reset(&Texture);
		Item.CapturedThumbnailBrush = MakeShared<FSlateBrush>();
		Item.CapturedThumbnailBrush->SetResourceObject(&Texture);
		Item.CapturedThumbnailBrush->ImageSize = FVector2f(static_cast<float>(Texture.GetSizeX()), static_cast<float>(Texture.GetSizeY()));
	}

	void SAnimGenOfflineAddCharacterDialog::RequestFavoriteThumbnailTexture(const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& Item)
	{
		if (!Item || bClosing || !FavoriteItems.Contains(Item))
		{
			return;
		}
		const FSoftObjectPath TexturePath = Item->ThumbnailTexturePath;
		UTexture2D* LoadedTexture = Cast<UTexture2D>(TexturePath.ResolveObject());
		if (LoadedTexture)
		{
			AssignThumbnailTexture(*Item, *LoadedTexture);
			return;
		}
		const TWeakPtr<SAnimGenOfflineAddCharacterDialog> WeakDialog = SharedThis(this);
		const TWeakPtr<FAnimGenOfflineCharacterFavoriteItem> WeakItem = Item;
		const FStreamableDelegate Completion = FStreamableDelegate::CreateLambda([WeakDialog, WeakItem, TexturePath]()
			{
				const TSharedPtr<SAnimGenOfflineAddCharacterDialog> Dialog = WeakDialog.Pin();
				const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> LoadedItem = WeakItem.Pin();
				if (!Dialog || Dialog->bClosing || !LoadedItem || !Dialog->FavoriteItems.Contains(LoadedItem) ||
					LoadedItem->ThumbnailTexturePath != TexturePath)
				{
					return;
				}
				UTexture2D* Texture = Cast<UTexture2D>(TexturePath.ResolveObject());
				if (Texture)
				{
					AssignThumbnailTexture(*LoadedItem, *Texture);
				}
				LoadedItem->ThumbnailLoadHandle.Reset();
			});
		Item->ThumbnailLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(TexturePath, Completion);
	}
}
