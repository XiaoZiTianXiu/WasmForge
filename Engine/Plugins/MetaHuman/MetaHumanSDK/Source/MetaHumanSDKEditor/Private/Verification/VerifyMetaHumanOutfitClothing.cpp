// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Verification/VerifyMetaHumanOutfitClothing.h"

#include "MetaHumanAssetReport.h"
#include "Verification/MetaHumanCharacterVerification.h"
#include "Verification/VerifyMetaHumanSkeletalClothing.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Misc/Paths.h"
#include "Misc/RuntimeErrors.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(VerifyMetaHumanOutfitClothing)

#define LOCTEXT_NAMESPACE "VerifyMetaHumanOutfitClothing"

namespace UE::MetaHuman::Private
{
void VerifyWardrobeItem(const UObject* OutfitAsset, UMetaHumanAssetReport* Report)
{
	FString RootFolder = FPaths::GetPath(OutfitAsset->GetPathName());

	TArray<FAssetData> TopLevelItems;
	IAssetRegistry::GetChecked().GetAssetsByPath(FName(RootFolder), TopLevelItems);

	bool bWardrobeItemFound = false;
	const bool bMetaHumanCharacterEditorLoaded = FModuleManager::Get().IsModuleLoaded(TEXT("MetaHumanCharacterEditor"));

	for (const FAssetData& Item : TopLevelItems)
	{
		if (FPaths::GetBaseFilename(Item.PackageName.ToString()).StartsWith(TEXT("WI_")))
		{
			bWardrobeItemFound = true;
			if (bMetaHumanCharacterEditorLoaded)
			{
				FMetaHumanCharacterVerification::Get().VerifyOutfitWardrobeItem(Item.GetAsset(), OutfitAsset, Report);
			}
		}
	}

	if (bWardrobeItemFound && !bMetaHumanCharacterEditorLoaded)
	{
		Report->AddError({LOCTEXT("WardrobeItemPluginsNotLoaded", "Wardrobe Items can not be verified without the MetaHuman Creator plugin enabled. Open the Plugin Editor and enable the \"MetaHuman Creator\" plugin to allow verification of this asset.")});
	}

	// 2008 Check for MetaHuman Wardrobe Item per asset
	if (!bWardrobeItemFound)
	{
		Report->AddWarning({LOCTEXT("MissingWardrobeItem", "The package does not contain a Wardrobe Item. Certain features will not work or will be at default values")});
	}
}
}

void UVerifyMetaHumanOutfitClothing::Verify_Implementation(const UObject* ToVerify, UMetaHumanAssetReport* Report, const FMetaHumanVerificationOptions& Options) const
{
	using namespace UE::MetaHuman::Private;
	if (!ensureAsRuntimeWarning(ToVerify) || !ensureAsRuntimeWarning(Report))
	{
		return;
	}

	// Verify the structure of the OutfitAsset itself (need to defer implementation to another module due to dependencies)
	UE::MetaHuman::FMetaHumanCharacterVerification::Get().VerifyOutfitAsset(ToVerify, Report);

	if (Options.bVerifyPackagingRules)
	{
		// Check any wardrobe items that are present
		VerifyWardrobeItem(ToVerify, Report);

		// Verify that all clothing assets in the package are compatible
		UVerifyMetaHumanSkeletalClothing::VerifyClothingCompatibleAssets(ToVerify, Report);
	}
}

#undef LOCTEXT_NAMESPACE
