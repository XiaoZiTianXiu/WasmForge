// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetSystemContentBrowserInfoProvider.h"

#include "ActorFolder.h"
#include "ActorFolderDesc.h"
#include "Algo/Sort.h"
#include "AssetDefinition.h"
#include "AssetDefinitionAssetInfo.h"
#include "AssetDefinitionRegistry.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "AssetViewTypes.h"
#include "AutoReimport/AssetSourceFilenameCache.h"
#include "CollectionManagerModule.h"
#include "Containers/VersePath.h"
#include "ContentBrowserDataSource.h"
#include "ContentBrowserDataSubsystem.h"
#include "Experimental/ContentBrowserExtensionUtils.h"
#include "ContentBrowserUtils.h"
#include "IAssetTools.h"
#include "ICollectionContainer.h"
#include "ICollectionManager.h"
#include "IContentBrowserDataModule.h"
#include "Misc/EngineBuildSettings.h"

#define LOCTEXT_NAMESPACE "AssetSystemContentBrowserInfoProvider"

FAssetSystemContentBrowserInfoProvider::FAssetSystemContentBrowserInfoProvider(const TSharedPtr<FAssetViewItem>& InAssetItem)
	: AssetItem(InAssetItem)
{
	if (AssetItem.IsValid())
	{
		OnItemDataChangedCacheDisplayTagsDelegateHandle = AssetItem->OnItemDataChanged().AddRaw(this, &FAssetSystemContentBrowserInfoProvider::CacheDisplayTags);
		OnItemDataChangedCacheDirtyExternalPackageDelegateHandle = AssetItem->OnItemDataChanged().AddRaw(this, &FAssetSystemContentBrowserInfoProvider::CacheDirtyExternalPackageInfo);
	}
	FAssetData AssetData;
	AssetItem->GetItem().Legacy_TryGetAssetData(AssetData);
	if (AssetData.IsValid())
	{
		if (const UAssetDefinition* AssetDefinition = UAssetDefinitionRegistry::Get()->GetAssetDefinitionForAsset(AssetData))
		{
			bShouldSaveExternalPackages = AssetDefinition->ShouldSaveExternalPackages();
		}
	}
	CacheDisplayTags();
}

FAssetSystemContentBrowserInfoProvider::~FAssetSystemContentBrowserInfoProvider()
{
	if (AssetItem.IsValid())
	{
		AssetItem->OnItemDataChanged().Remove(OnItemDataChangedCacheDisplayTagsDelegateHandle);
		AssetItem->OnItemDataChanged().Remove(OnItemDataChangedCacheDirtyExternalPackageDelegateHandle);
		OnItemDataChangedCacheDisplayTagsDelegateHandle.Reset();
		OnItemDataChangedCacheDirtyExternalPackageDelegateHandle.Reset();
	}
}

void FAssetSystemContentBrowserInfoProvider::PopulateAssetInfo(TArray<FAssetDisplayInfo>& OutAssetDisplayInfo) const
{
	if (AssetItem->IsFile())
	{
		// The tooltip contains the name, class, path, asset registry tags and source control status
		FText PublicStateText;
		const FSlateBrush* PublicStateIcon = nullptr;

		// Create a box to hold every line of info in the body of the tooltip
		TSharedRef<SVerticalBox> InfoBox = SNew(SVerticalBox);

		FAssetData ItemAssetData;
		AssetItem->GetItem().Legacy_TryGetAssetData(ItemAssetData);

		// TODO: Always use the virtual path?
		FAssetDisplayInfo PathInfo = FAssetDisplayInfo();
		PathInfo.StatusTitle = LOCTEXT("TileViewTooltipPath", "Path");
		if (ItemAssetData.IsValid())
		{
			PathInfo.StatusDescription = FText::FromName(ItemAssetData.PackagePath);
		}
		else
		{
			PathInfo.StatusDescription = IContentBrowserDataModule::Get().GetSubsystem()->ConvertVirtualPathToDisplay(AssetItem->GetItem());
		}
		OutAssetDisplayInfo.Add(PathInfo);

		if (ItemAssetData.IsValid() && FAssetToolsModule::GetModule().Get().ShowingContentVersePath())
		{
			UE::Core::FVersePath VersePath = ItemAssetData.GetVersePath();
			if (VersePath.IsValid())
			{
				FAssetDisplayInfo& VersePathInfo = OutAssetDisplayInfo.AddDefaulted_GetRef();
				VersePathInfo.StatusTitle = LOCTEXT("TileViewTooltipVersePath", "Verse Path");
				VersePathInfo.StatusDescription = FText::FromString(VersePath.ToString());
			}
		}

		if (ItemAssetData.IsValid() && ItemAssetData.PackageName != NAME_None)
		{
			const FString PackagePathWithinRoot = ContentBrowserUtils::GetPackagePathWithinRoot(ItemAssetData.PackageName.ToString());
			int32 PackageNameLength = PackagePathWithinRoot.Len();

			int32 MaxAssetPathLen = ContentBrowserUtils::GetMaxAssetPathLen();

			// Asset Path Length Info
			FAssetDisplayInfo AssetPathLengthInfo = FAssetDisplayInfo();
			AssetPathLengthInfo.StatusTitle = LOCTEXT("TileViewTooltipAssetPathLengthKey", "Asset Filepath Length");
			AssetPathLengthInfo.StatusDescription = FText::Format(LOCTEXT("TileViewTooltipAssetPathLengthValue", "{0} / {1}"), FText::AsNumber(PackageNameLength), FText::AsNumber(MaxAssetPathLen));
			OutAssetDisplayInfo.Add(AssetPathLengthInfo);

			int32 PackageNameLengthForCooking = ContentBrowserUtils::GetPackageLengthForCooking(ItemAssetData.PackageName.ToString(), FEngineBuildSettings::IsInternalBuild());

			// Cook Path Length Info
			int32 MaxCookPathLen = ContentBrowserUtils::GetMaxCookPathLen();
			FAssetDisplayInfo CookPathLenInfo = FAssetDisplayInfo();
			CookPathLenInfo.StatusTitle = LOCTEXT("TileViewTooltipPathLengthForCookingKey", "Cooking Filepath Length");
			CookPathLenInfo.StatusDescription = FText::Format(LOCTEXT("TileViewTooltipPathLengthForCookingValue", "{0} / {1}"), FText::AsNumber(PackageNameLengthForCooking), FText::AsNumber(MaxCookPathLen));
			OutAssetDisplayInfo.Add(CookPathLenInfo);
			
			PublicStateText = AssetItem->GetItemAssetAccessSpecifierText();
			if (!PublicStateText.IsEmpty())
			{
				// An icon is required for the PublicStateText to display. So, set one if there's a value to show.
				PublicStateIcon = FAppStyle::GetBrush(AssetItem->GetItemAssetAccessSpecifierIconStyleName(TEXT(".Small")));
			}
		}

		if (!AssetItem->GetItem().CanEdit())
		{
			if(AssetItem->GetItem().CanView())
			{
				PublicStateText = LOCTEXT("ViewReadOnlyAssetState", "View / Read Only");
				PublicStateIcon = FAppStyle::GetBrush("AssetEditor.ReadOnlyOpenable");

			}
			else
			{
				PublicStateText = LOCTEXT("ReadOnlyAssetState", "Read Only");
				PublicStateIcon = FAppStyle::GetBrush("Icons.Lock");
			}
		}

		if(!AssetItem->GetItem().IsSupported())
		{
			PublicStateText = LOCTEXT("UnsupportedAssetState", "Unsupported");
		}

		// Add tags
		for (const FTagContentBrowserDisplayItem& DisplayTagItem : CachedDisplayTags)
		{
			FAssetDisplayInfo DisplayTagInfo = FAssetDisplayInfo();
			DisplayTagInfo.StatusTitle = DisplayTagItem.DisplayKey;
			DisplayTagInfo.StatusDescription = DisplayTagItem.DisplayValue;
			OutAssetDisplayInfo.Add(DisplayTagInfo);
		}

		// Add asset source files
		if (ItemAssetData.IsValid())
		{
			TOptional<FAssetImportInfo> ImportInfo = FAssetSourceFilenameCache::ExtractAssetImportInfo(ItemAssetData);
			if (ImportInfo.IsSet())
			{
				for (const FAssetImportInfo::FSourceFile& File : ImportInfo->SourceFiles)
				{
					FText SourceLabel = LOCTEXT("TileViewTooltipSourceFile", "Source File");
					if (File.DisplayLabelName.Len() > 0)
					{
						SourceLabel = FText::FromString(FText(LOCTEXT("TileViewTooltipSourceFile", "Source File")).ToString() + TEXT(" (") + File.DisplayLabelName + TEXT(")"));
					}
					FAssetDisplayInfo SourceFileInfo = FAssetDisplayInfo();
					SourceFileInfo.StatusTitle = SourceLabel;
					SourceFileInfo.StatusDescription = FText::FromString(File.RelativeFilename);
					OutAssetDisplayInfo.Add(SourceFileInfo);
				}
			}
		}

		static const IConsoleVariable* EnablePublicAssetFeatureCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("AssetTools.EnablePublicAssetFeature"));
		const bool bIsPublicAssetUIEnabled = EnablePublicAssetFeatureCVar && EnablePublicAssetFeatureCVar->GetBool();

		// Restriction Info
		FAssetDisplayInfo RestrictionInfo = FAssetDisplayInfo();
		RestrictionInfo.IsVisible = bIsPublicAssetUIEnabled && !PublicStateText.IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed;
		RestrictionInfo.StatusIcon = PublicStateIcon;
		RestrictionInfo.StatusTitle = LOCTEXT("Restriction", "Restriction");
		RestrictionInfo.StatusDescription = PublicStateText;
		OutAssetDisplayInfo.Add(RestrictionInfo);

		// Unsupported Info
		FAssetDisplayInfo UnsupportedInfo = FAssetDisplayInfo();
		UnsupportedInfo.IsVisible = AssetItem->GetItem().IsSupported() ? EVisibility::Collapsed : EVisibility::Visible;;
		UnsupportedInfo.StatusTitle = LOCTEXT("UnsupportedAssetTitleText", "Item is not supported");
		UnsupportedInfo.StatusDescription = LOCTEXT("UnsupportedAssetDescriptionText", "This type of asset is not allowed in this project. Delete unsupported assets to avoid errors.");
		OutAssetDisplayInfo.Add(UnsupportedInfo);

		// External Package Info
		FAssetDisplayInfo ExternalPackageInfo = FAssetDisplayInfo();
		ExternalPackageInfo.IsVisible = bShouldSaveExternalPackages && !GetExternalPackagesText().IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed;;
		ExternalPackageInfo.StatusTitle = LOCTEXT("DirtyExternalPackages", "Modified external packages");
		ExternalPackageInfo.StatusDescription = GetExternalPackagesText();
		OutAssetDisplayInfo.Add(ExternalPackageInfo);

		// User Description
		FAssetDisplayInfo UserDescriptionInfo = FAssetDisplayInfo();
		UserDescriptionInfo.IsVisible = GetAssetUserDescription().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;;
		UserDescriptionInfo.StatusTitle = LOCTEXT("UserDescriptionTitle", "User Description");
		UserDescriptionInfo.StatusDescription = GetAssetUserDescription();
		OutAssetDisplayInfo.Add(UserDescriptionInfo);

		// Collection Pips
		if (ItemAssetData.IsValid())
		{
			ICollectionManager& CollectionManager = FCollectionManagerModule::GetModule().Get();

			TArray<TSharedPtr<ICollectionContainer>> CollectionContainers;
			CollectionManager.GetVisibleCollectionContainers(CollectionContainers);

			TArray<FCollectionNameType> CollectionsContainingObject;
			for (const TSharedPtr<ICollectionContainer>& CollectionContainer : CollectionContainers)
			{
				CollectionsContainingObject.Reset();
				CollectionContainer->GetCollectionsContainingObject(ItemAssetData.ToSoftObjectPath(), CollectionsContainingObject);

				Algo::Sort(CollectionsContainingObject, [](const FCollectionNameType& A, const FCollectionNameType& B)
					{
						int32 result = A.Name.Compare(B.Name);
						return result < 0 || (result == 0 && A.Type < B.Type);
					});

				bool bAddedCollectionHeader = false;
				for (const FCollectionNameType& CollectionContainingObject : CollectionsContainingObject)
				{
					FCollectionStatusInfo CollectionStatusInfo;
					if (CollectionContainer->GetCollectionStatusInfo(CollectionContainingObject.Name, CollectionContainingObject.Type, CollectionStatusInfo))
					{
						if (!bAddedCollectionHeader)
						{
							// StatusTitle currently used to add a separator for status, need to be changed in future version to allow more configurability
							bAddedCollectionHeader = true;
							FAssetDisplayInfo CollectionHeader = FAssetDisplayInfo();
							CollectionHeader.StatusTitle = LOCTEXT("CollectionHeaderTitle", "Collection(s)");
							CollectionHeader.StatusDescription = FText::GetEmpty();
							OutAssetDisplayInfo.Add(CollectionHeader);
						}

						FAssetDisplayInfo CollectionInfo = FAssetDisplayInfo();
						CollectionInfo.StatusTitle = FText::FromName(CollectionContainingObject.Name);
						CollectionInfo.StatusDescription = FText::AsNumber(CollectionStatusInfo.NumObjects);
						OutAssetDisplayInfo.Add(CollectionInfo);
					}
				}
			}
		}
	}
}

void FAssetSystemContentBrowserInfoProvider::CacheDisplayTags()
{
	CachedDisplayTags.Reset();

	const FContentBrowserItemDataAttributeValues AssetItemAttributes = AssetItem->GetItem().GetItemAttributes(/*bIncludeMetaData*/true);
	
	FAssetData ItemAssetData;
	AssetItem->GetItem().Legacy_TryGetAssetData(ItemAssetData);

	// Add all visible attributes
	for (const auto& AssetItemAttributePair : AssetItemAttributes)
	{
		const FName AttributeName = AssetItemAttributePair.Key;
		const FContentBrowserItemDataAttributeValue& AttributeValue = AssetItemAttributePair.Value;
		const FContentBrowserItemDataAttributeMetaData& AttributeMetaData = AttributeValue.GetMetaData();

		if (AttributeMetaData.AttributeType == UObject::FAssetRegistryTag::TT_Hidden)
		{
			continue;
		}
	
		// Build the display value for this attribute
		FText DisplayValue;
		if (AttributeValue.GetValueType() == EContentBrowserItemDataAttributeValueType::Text)
		{
			DisplayValue = AttributeValue.GetValueText();
		}
		else
		{
			const FString AttributeValueStr = AttributeValue.GetValue<FString>();

			DisplayValue = UE::Editor::ContentBrowser::ExtensionUtils::FormatAssetTagValueForDisplay(
				AttributeMetaData.AttributeType,
				AttributeMetaData.DisplayFlags,
				AttributeValueStr,
				ItemAssetData,
				AttributeName);

			// Add suffix to the value, if one is defined for this tag
			if (!AttributeMetaData.Suffix.IsEmpty())
			{
				DisplayValue = FText::Format(LOCTEXT("DisplayTagSuffixFmt", "{0} {1}"), DisplayValue, AttributeMetaData.Suffix);
			}
		}
	
		if (!DisplayValue.IsEmpty())
		{
			CachedDisplayTags.Add(FTagContentBrowserDisplayItem(AttributeName, AttributeMetaData.DisplayName, DisplayValue, AttributeMetaData.bIsImportant));
		}
	}
}

void FAssetSystemContentBrowserInfoProvider::CacheDirtyExternalPackageInfo()
{
	if (bShouldSaveExternalPackages)
	{
		CachedDirtyExternalPackagesList.Empty();
		
		FAssetData AssetData;		
		AssetItem->GetItem().Legacy_TryGetAssetData(AssetData);
		if (AssetData.IsAssetLoaded())
		{
			if(const UObject* Asset = AssetData.GetAsset())
			{
				if (const UPackage* Package = Asset->GetPackage())
				{
					TArray<UPackage*> ExternalPackages = Package->GetExternalPackages();
					IAssetRegistry& AssetRegistry = FModuleManager::GetModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();

					// Mirrored/copied from SSourceControlCommon.cpp
					auto RetrieveAssetName = [](const FAssetData& InAssetData) -> FString
					{
						static const FName NAME_ActorLabel(TEXT("ActorLabel"));
						if (InAssetData.FindTag(NAME_ActorLabel))
						{
							FString ResultAssetName;
							InAssetData.GetTagValue(NAME_ActorLabel, ResultAssetName);
							return ResultAssetName;
						}

						if (InAssetData.FindTag(FPrimaryAssetId::PrimaryAssetDisplayNameTag))
						{
							FString ResultAssetName;
							InAssetData.GetTagValue(FPrimaryAssetId::PrimaryAssetDisplayNameTag, ResultAssetName);
							return ResultAssetName;
						}

						if (InAssetData.AssetClassPath == UActorFolder::StaticClass()->GetClassPathName())
						{
							FString ActorFolderPath = UActorFolder::GetAssetRegistryInfoFromPackage(InAssetData.PackageName).GetDisplayName();
							if (!ActorFolderPath.IsEmpty())
							{
								return ActorFolderPath;
							}
						}

						return InAssetData.AssetName.ToString();
					};
					
					for (const UPackage* ExternalPackage : ExternalPackages)
					{
						if (ExternalPackage->IsDirty())
						{
							TArray<FAssetData> DirtyAssetDataEntries;
							AssetRegistry.GetAssetsByPackageName(*ExternalPackage->GetName(), DirtyAssetDataEntries);

							if (CachedDirtyExternalPackagesList.Len())
							{								
								CachedDirtyExternalPackagesList.Append("\n");
							}
							
							CachedDirtyExternalPackagesList.Append(ExternalPackage->GetPathName());
							
							for (const FAssetData& DirtyAssetData : DirtyAssetDataEntries)
							{
								const FString AssetName = RetrieveAssetName(DirtyAssetData);
								const FString AssetClass = DirtyAssetData.AssetClassPath.GetAssetName().ToString();
						
								CachedDirtyExternalPackagesList.Append("\n\t");
								CachedDirtyExternalPackagesList.Append(FString::Printf(TEXT("%s (%s)"), *AssetName, *AssetClass)); 
							}
						}
					}
				}
			}
		}
	}
}

FText FAssetSystemContentBrowserInfoProvider::GetExternalPackagesText() const
{
	if (CachedDirtyExternalPackagesList.Len())
	{
		return FText::FromString(CachedDirtyExternalPackagesList);
	}

	return FText::GetEmpty();
}

FText FAssetSystemContentBrowserInfoProvider::GetAssetUserDescription() const
{
	if (AssetItem && AssetItem->IsFile())
	{
		FContentBrowserItemDataAttributeValue DescriptionAttributeValue = AssetItem->GetItem().GetItemAttribute(ContentBrowserItemAttributes::ItemDescription);
		if (DescriptionAttributeValue.IsValid())
		{
			return DescriptionAttributeValue.GetValue<FText>();
		}
	}

	return FText::GetEmpty();
}

#undef LOCTEXT_NAMESPACE
