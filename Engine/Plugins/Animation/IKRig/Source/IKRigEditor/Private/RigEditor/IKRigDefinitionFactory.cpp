// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigEditor/IKRigDefinitionFactory.h"

#include "AssetToolsModule.h"
#include "Rig/IKRigDefinition.h"
#include "AssetTypeCategories.h"
#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"
#include "IKRigEditor.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/NamePermissionList.h"
#include "PackageTools.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(IKRigDefinitionFactory)

#define LOCTEXT_NAMESPACE "IKRigDefinitionFactory"


UIKRigDefinitionFactory::UIKRigDefinitionFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UIKRigDefinition::StaticClass();
}

UObject* UIKRigDefinitionFactory::FactoryCreateNew(
	UClass* Class,
	UObject* InParent,
	FName InName,
	EObjectFlags InFlags,
	UObject* Context, 
	FFeedbackContext* Warn)
{
	// create the IK Rig asset
	return NewObject<UIKRigDefinition>(InParent, InName, InFlags | RF_Transactional);
}

bool UIKRigDefinitionFactory::ShouldShowInNewMenu() const
{
	return true;
}

FText UIKRigDefinitionFactory::GetDisplayName() const
{
	return LOCTEXT("IKRigDefinition_DisplayName", "IK Rig");
}

uint32 UIKRigDefinitionFactory::GetMenuCategories() const
{
	return EAssetTypeCategories::Animation;
}

FText UIKRigDefinitionFactory::GetToolTip() const
{
	return LOCTEXT("IKRigDefinition_Tooltip", "Defines a set of IK Solvers and Effectors to pose a skeleton with Goals.");
}

FString UIKRigDefinitionFactory::GetDefaultNewAssetName() const
{
	return FString(TEXT("IK_NewIKRig"));
}

UIKRigDefinition* UIKRigDefinitionFactory::CreateNewIKRigAsset(const FString& InPackagePath, const FString& InAssetName)
{
	// add a trailing forward slash in case user forgot
	FString DesiredPackagePath = InPackagePath;
	if (!DesiredPackagePath.EndsWith(TEXT("/")))
	{
		DesiredPackagePath.Append(TEXT("/"));
	}
	DesiredPackagePath = DesiredPackagePath / InAssetName;
	const FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools");

	// a folder the project's writable folder permissions do not let anyone write to (which UEFN restricts) is refused before anything is
	// created, as the Content Browser does not offer it. Checked before CreateUniqueAssetName, which can load (and so create) a package
	// in the folder while the asset registry is still loading.
	// The folder is checked again after CreateUniqueAssetName, which sanitizes the path, so the check also covers the folder the asset is
	// really created in. A folder the project's folder permissions hide from everyone (which UEFN also restricts) is refused the same way, as
	// AssetScriptingUtils refuses a new asset there.
	auto RefuseIfFolderNotAllowed = [&AssetToolsModule](const FString& InFolder)
	{
		FString Reason;
		if (!AssetToolsModule.Get().AllPassWritableFolderFilter({ InFolder }))
		{
			Reason = FString::Printf(TEXT("Cannot create assets in %s: the folder is not writable."), *InFolder);
		}
		else if (!AssetToolsModule.Get().GetFolderPermissionList()->PassesStartsWithFilter(InFolder))
		{
			Reason = FString::Printf(TEXT("Cannot create assets in %s: the folder is not available."),
				*InFolder);
		}
		if (Reason.IsEmpty())
		{
			return false;
		}
		UE_LOGF(LogIKRigEditor, Warning, "CreateNewIKRigAsset: %ls", *Reason);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("CreateNewIKRigAsset: %s"), *Reason));
		return true;
	};
	// checked on the path as CreateUniqueAssetName sanitizes it, since it probes (and can load from) that path, and on the path as given
	if (RefuseIfFolderNotAllowed(FPaths::GetPath(DesiredPackagePath))
		|| RefuseIfFolderNotAllowed(FPaths::GetPath(UPackageTools::SanitizePackageName(DesiredPackagePath))))
	{
		return nullptr;
	}

	// create unique package and asset names
	FString UniqueAssetName = InAssetName;
	FString UniquePackageName;
	AssetToolsModule.Get().CreateUniqueAssetName(DesiredPackagePath, TEXT(""), UniquePackageName, UniqueAssetName);
	if (UniquePackageName.EndsWith(UniqueAssetName))
	{
		UniquePackageName = UniquePackageName.LeftChop(UniqueAssetName.Len() + 1);
	}
	if (RefuseIfFolderNotAllowed(UniquePackageName))
	{
		return nullptr;
	}

	// create the new IK Rig asset
	UIKRigDefinitionFactory* Factory = NewObject<UIKRigDefinitionFactory>();
	UObject* NewAsset = AssetToolsModule.Get().CreateAsset(*UniqueAssetName, *UniquePackageName, nullptr, Factory);
	UIKRigDefinition* IKRig = Cast<UIKRigDefinition>(NewAsset);
	return IKRig;
}

#undef LOCTEXT_NAMESPACE

