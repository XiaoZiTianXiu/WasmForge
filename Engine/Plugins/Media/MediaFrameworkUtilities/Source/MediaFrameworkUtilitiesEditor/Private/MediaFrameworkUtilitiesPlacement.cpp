// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaFrameworkUtilitiesPlacement.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "MediaBundle.h"
#include "Styling/AppStyle.h"


#define LOCTEXT_NAMESPACE "MediaFrameworkEditor"

namespace UE::MediaFrameworkUtilities::Private
{
	/** Also registered by the Media Plate editor, whichever loads first: keep both definitions identical. */
	static const FName MediaPlacementCategory("Media");

	bool FindOrRegisterMediaPlacementCategory()
	{
		IPlacementModeModule& PlacementModeModule = IPlacementModeModule::Get();
		if (PlacementModeModule.GetRegisteredPlacementCategory(MediaPlacementCategory))
		{
			return true;
		}

		const FPlacementCategoryInfo CategoryInfo(
			LOCTEXT("PlacementMode_Media", "Media"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "ClassIcon.MediaPlayer"),
			MediaPlacementCategory,
			TEXT("PMMedia"),
			26);
		return PlacementModeModule.RegisterPlacementCategory(CategoryInfo);
	}
}

FMediaFrameworkUtilitiesPlacement::FMediaFrameworkUtilitiesPlacement()
{
	if (!UE::MediaFrameworkUtilities::Private::FindOrRegisterMediaPlacementCategory())
	{
		return;
	}

	IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();

	TArray<FAssetData> Bundles;
	AssetRegistry.GetAssetsByClass(UMediaBundle::StaticClass()->GetClassPathName(), Bundles, true);
	for (const FAssetData& Bundle : Bundles)
	{
		AddBundle(Bundle);
	}

	AssetAddedHandle = AssetRegistry.OnAssetAdded().AddRaw(this, &FMediaFrameworkUtilitiesPlacement::AddBundle);
	AssetRemovedHandle = AssetRegistry.OnAssetRemoved().AddLambda([this](const FAssetData& InAssetData)
		{
			RemoveBundle(InAssetData.GetSoftObjectPath());
		});
	AssetRenamedHandle = AssetRegistry.OnAssetRenamed().AddRaw(this, &FMediaFrameworkUtilitiesPlacement::OnAssetRenamed);
}

FMediaFrameworkUtilitiesPlacement::~FMediaFrameworkUtilitiesPlacement()
{
	if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
	{
		AssetRegistry->OnAssetAdded().Remove(AssetAddedHandle);
		AssetRegistry->OnAssetRemoved().Remove(AssetRemovedHandle);
		AssetRegistry->OnAssetRenamed().Remove(AssetRenamedHandle);
	}

	// The category is shared with the Media Plate editor, so only the bundle items are removed.
	if (IPlacementModeModule::IsAvailable())
	{
		IPlacementModeModule& PlacementModeModule = IPlacementModeModule::Get();
		for (const TPair<FSoftObjectPath, FPlacementModeID>& BundleItem : BundleItems)
		{
			PlacementModeModule.UnregisterPlaceableItem(BundleItem.Value);
		}
	}
}

void FMediaFrameworkUtilitiesPlacement::AddBundle(const FAssetData& InAssetData)
{
	if (!InAssetData.IsInstanceOf<UMediaBundle>() || BundleItems.Contains(InAssetData.GetSoftObjectPath()))
	{
		return;
	}

	// No factory: entries ask their factory for a default actor, which would load every bundle. A drop finds the
	// Media Bundle factory from the asset instead.
	const TOptional<FPlacementModeID> ItemId = IPlacementModeModule::Get().RegisterPlaceableItem(
		UE::MediaFrameworkUtilities::Private::MediaPlacementCategory,
		MakeShared<FPlaceableItem>(static_cast<UActorFactory*>(nullptr), InAssetData));
	if (ItemId.IsSet())
	{
		BundleItems.Add(InAssetData.GetSoftObjectPath(), ItemId.GetValue());
	}
}

void FMediaFrameworkUtilitiesPlacement::RemoveBundle(const FSoftObjectPath& InObjectPath)
{
	if (const FPlacementModeID* ItemId = BundleItems.Find(InObjectPath))
	{
		IPlacementModeModule::Get().UnregisterPlaceableItem(*ItemId);
		BundleItems.Remove(InObjectPath);
	}
}

void FMediaFrameworkUtilitiesPlacement::OnAssetRenamed(const FAssetData& InAssetData, const FString& InOldObjectPath)
{
	RemoveBundle(FSoftObjectPath(InOldObjectPath));
	AddBundle(InAssetData);
}

#undef LOCTEXT_NAMESPACE
