// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterLightCardEditorSubsystem.h"

#include "DisplayClusterLightCardActor.h"
#include "DisplayClusterScriptErrors.h"
#include "LightCardTemplates/DisplayClusterLightCardTemplate.h"
#include "LightCardTemplates/DisplayClusterLightCardTemplateHelpers.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "Misc/FileHelper.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"

namespace UE::DisplayClusterLightCardEditor::Script::Private
{
	/** Whether an asset exists (in memory, in the asset registry, or on disk) in the package PackageName. */
	bool DoesAssetExist(const FString& PackageName, const FString& AssetName)
	{
		const FString ObjectPath = PackageName + TEXT(".") + AssetName;
		if (IsValid(FindObject<UObject>(nullptr, *ObjectPath)))
		{
			return true;
		}

		const IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(AssetRegistryConstants::ModuleName).Get();
		TArray<FAssetData> ExistingAssets;
		AssetRegistry.GetAssetsByPackageName(FName(*PackageName), ExistingAssets);
		if (ExistingAssets.Num() > 0)
		{
			return true;
		}

		return FPackageName::DoesPackageExist(PackageName);
	}
}

UDisplayClusterLightCardTemplate* UDisplayClusterLightCardEditorSubsystem::CreateLightCardTemplate(ADisplayClusterLightCardActor* LightCard, const FString& AssetPath)
{
	using namespace UE::DisplayCluster::Script;

	if (LightCard == nullptr)
	{
		RaiseError(TEXT("CreateLightCardTemplate: LightCard is null"));
		return nullptr;
	}

	// Accept "/Game/Path/Name" and "/Game/Path/Name.Name"
	const FString PackageName = FPackageName::ObjectPathToPackageName(AssetPath);
	FText Reason;
	if (PackageName.IsEmpty() || !FPackageName::IsValidLongPackageName(PackageName, false, &Reason))
	{
		RaiseError(FString::Printf(TEXT("CreateLightCardTemplate: '%s' is not a valid asset path (%s)"), *AssetPath, *Reason.ToString()));
		return nullptr;
	}

	if (!FFileHelper::IsFilenameValidForSaving(PackageName, Reason))
	{
		RaiseError(FString::Printf(TEXT("CreateLightCardTemplate: '%s' is not a valid asset path (%s)"), *AssetPath, *Reason.ToString()));
		return nullptr;
	}

	const FString AssetName = FPackageName::GetLongPackageAssetName(PackageName);
	if (AssetPath.Contains(TEXT(".")) && FPackageName::ObjectPathToObjectName(AssetPath) != AssetName)
	{
		RaiseError(FString::Printf(TEXT("CreateLightCardTemplate: the object name in '%s' must match the package name"), *AssetPath));
		return nullptr;
	}

	const FString FolderPath = FPackageName::GetLongPackagePath(PackageName);
	IAssetTools& AssetTools = FAssetToolsModule::GetModule().Get();
	if (!AssetTools.GetWritableFolderPermissionList()->PassesStartsWithFilter(FStringView(FolderPath)))
	{
		RaiseError(FString::Printf(TEXT("CreateLightCardTemplate: the folder '%s' is not writable"), *FolderPath));
		return nullptr;
	}

	if (UE::DisplayClusterLightCardEditor::Script::Private::DoesAssetExist(PackageName, AssetName))
	{
		RaiseError(FString::Printf(TEXT("CreateLightCardTemplate: an asset already exists at '%s'"), *PackageName));
		return nullptr;
	}

	// Same sequence as FDisplayClusterLightCardEditor::CreateLightCardTemplate, without the dialogs
	UPackage* AssetPackage = CreatePackage(*PackageName);
	if (AssetPackage == nullptr)
	{
		RaiseError(FString::Printf(TEXT("CreateLightCardTemplate: couldn't create the package '%s'"), *PackageName));
		return nullptr;
	}

	UDisplayClusterLightCardTemplate* Template = NewObject<UDisplayClusterLightCardTemplate>(AssetPackage, FName(*AssetName), RF_Public | RF_Standalone);
	if (Template == nullptr)
	{
		RaiseError(FString::Printf(TEXT("CreateLightCardTemplate: couldn't create the template '%s'"), *PackageName));
		return nullptr;
	}

	Template->LightCardActor = Cast<ADisplayClusterLightCardActor>(StaticDuplicateObject(LightCard, Template));
	if (Template->LightCardActor == nullptr)
	{
		RaiseError(FString::Printf(TEXT("CreateLightCardTemplate: couldn't copy '%s' into the template"), *LightCard->GetActorLabel()));
		Template->ClearFlags(RF_Public | RF_Standalone);
		Template->MarkAsGarbage();
		return nullptr;
	}

	FAssetRegistryModule::AssetCreated(Template);
	AssetPackage->MarkPackageDirty();

	return Template;
}

TArray<UDisplayClusterLightCardTemplate*> UDisplayClusterLightCardEditorSubsystem::GetLightCardTemplates(bool bFavoritesOnly)
{
	return UE::DisplayClusterLightCardTemplateHelpers::GetLightCardTemplates(bFavoritesOnly);
}

bool UDisplayClusterLightCardEditorSubsystem::IsLightCardTemplateFavorite(UDisplayClusterLightCardTemplate* Template)
{
	if (Template == nullptr)
	{
		UE::DisplayCluster::Script::RaiseError(TEXT("IsLightCardTemplateFavorite: Template is null"));
		return false;
	}

	return Template->bIsFavorite;
}

void UDisplayClusterLightCardEditorSubsystem::SetLightCardTemplateFavorite(UDisplayClusterLightCardTemplate* Template, bool bFavorite)
{
	if (Template == nullptr)
	{
		UE::DisplayCluster::Script::RaiseError(TEXT("SetLightCardTemplateFavorite: Template is null"));
		return;
	}

	// As the template list's star does (SDisplayClusterLightCardTemplateList): a per-user config value, not transacted
	Template->bIsFavorite = bFavorite;
	Template->PostEditChange();
	Template->SaveConfig();
}
