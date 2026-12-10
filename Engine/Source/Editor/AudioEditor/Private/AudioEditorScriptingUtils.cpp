// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioEditorScriptingUtils.h"

#include "AssetRegistry/AssetData.h"
#include "AssetToolsModule.h"
#include "ContentBrowserDataSubsystem.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/PlatformFileManager.h"
#include "IContentBrowserDataModule.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "SSettingsEditorCheckoutNotice.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"

namespace UE::Audio::EditorScripting
{
	namespace Private
	{
		UContentBrowserDataSubsystem* GetContentBrowserData()
		{
			const IContentBrowserDataModule* ContentBrowserDataModule = IContentBrowserDataModule::GetPtr();
			return ContentBrowserDataModule ? ContentBrowserDataModule->GetSubsystem() : nullptr;
		}

		bool IsTransient(const UObject* Object)
		{
			return !Object || Object->GetOutermost() == GetTransientPackage() || Object->HasAnyFlags(RF_Transient);
		}

		IAssetTools& GetAssetTools()
		{
			return FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		}

		const UObject* GetAssetForPermissions(const UObject* Object)
		{
			const UObject* Asset = Object;
			while (Asset && !Asset->IsAsset() && Asset->GetOuter() && !Asset->GetOuter()->IsA<UPackage>())
			{
				Asset = Asset->GetOuter();
			}
			return Asset;
		}
	}

	void RaiseError(const TCHAR* FunctionName, const FString& Reason)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: %s"), FunctionName, *Reason));
	}

	FString ToDisplayPath(const FString& Path)
	{
		if (UContentBrowserDataSubsystem* ContentBrowserData = Private::GetContentBrowserData())
		{
			TStringBuilder<256> VirtualPath;
			ContentBrowserData->ConvertInternalPathToVirtual(Path, VirtualPath);
			if (VirtualPath.Len() > 0)
			{
				return FString(VirtualPath.ToView());
			}
		}
		return Path;
	}

	FString ToDisplayPath(const UObject* Object)
	{
		return Object ? ToDisplayPath(Object->GetPathName()) : FString(TEXT("None"));
	}

	FString ToInternalPath(const FString& Path)
	{
		if (UContentBrowserDataSubsystem* ContentBrowserData = Private::GetContentBrowserData())
		{
			FString InternalPath;
			if (ContentBrowserData->TryConvertVirtualPath(Path, InternalPath) == EContentBrowserPathType::Internal)
			{
				return InternalPath;
			}
		}
		return Path;
	}

	bool CanReadAsset(const UObject* Asset)
	{
		const UObject* PermissionAsset = Private::GetAssetForPermissions(Asset);
		return Private::IsTransient(PermissionAsset) || Private::GetAssetTools().IsAssetVisible(FAssetData(PermissionAsset));
	}

	bool CheckCanReadAsset(const TCHAR* FunctionName, const UObject* Asset)
	{
		if (CanReadAsset(Asset))
		{
			return true;
		}

		RaiseError(FunctionName, FString::Printf(TEXT("'%s' is not accessible"), *ToDisplayPath(Private::GetAssetForPermissions(Asset))));
		return false;
	}

	bool CheckCanWriteAsset(const TCHAR* FunctionName, const UObject* Asset)
	{
		const UObject* PermissionAsset = Private::GetAssetForPermissions(Asset);
		if (Private::IsTransient(PermissionAsset))
		{
			return true;
		}

		if (!CheckCanReadAsset(FunctionName, PermissionAsset))
		{
			return false;
		}

		if (Private::GetAssetTools().IsAssetReadOnly(FAssetData(PermissionAsset)))
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' is read-only"), *ToDisplayPath(PermissionAsset)));
			return false;
		}
		return true;
	}

	bool CheckCanWriteFolder(const TCHAR* FunctionName, const FString& PackagePath)
	{
		if (Private::GetAssetTools().AllPassWritableFolderFilter({ PackagePath }))
		{
			return true;
		}

		RaiseError(FunctionName, FString::Printf(TEXT("cannot create assets in '%s'"), *ToDisplayPath(PackagePath)));
		return false;
	}

	bool CheckCanCreateAsset(const TCHAR* FunctionName, const FString& PackagePath, const FString& AssetName, FString& OutInternalPackagePath)
	{
		if (AssetName.IsEmpty())
		{
			RaiseError(FunctionName, TEXT("AssetName must not be empty"));
			return false;
		}

		// FName asserts on anything this long, so reject it before building one.
		if (AssetName.Len() >= NAME_SIZE)
		{
			RaiseError(FunctionName, FString::Printf(TEXT("AssetName is %d characters; the limit is %d"), AssetName.Len(), NAME_SIZE - 1));
			return false;
		}

		OutInternalPackagePath = ToInternalPath(PackagePath);
		const FString PackageName = OutInternalPackagePath / AssetName;
		FText Reason;
		if (!FPackageName::IsValidLongPackageName(PackageName, false, &Reason))
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' is not a valid asset path: %s"), *(PackagePath / AssetName), *Reason.ToString()));
			return false;
		}

		// Stricter than the package check; AssetTools opens a modal dialog if this fails.
		if (!FName(*AssetName).IsValidObjectName(Reason))
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' is not a valid asset name: %s"), *AssetName, *Reason.ToString()));
			return false;
		}

		if (!CheckCanWriteFolder(FunctionName, OutInternalPackagePath))
		{
			return false;
		}

		// A failed import leaves an empty package in memory, which shouldn't block a retry under the same name.
		const UPackage* LoadedPackage = FindPackage(nullptr, *PackageName);
		if (FPackageName::DoesPackageExist(PackageName) || (LoadedPackage && LoadedPackage->FindAssetInPackage()))
		{
			RaiseError(FunctionName, FString::Printf(TEXT("an asset already exists at '%s'"), *ToDisplayPath(PackageName)));
			return false;
		}
		return true;
	}

	bool CheckCanCreateAssetClass(const TCHAR* FunctionName, const UClass* AssetClass)
	{
		if (!AssetClass)
		{
			RaiseError(FunctionName, TEXT("asset class must not be null"));
			return false;
		}

		const TSharedRef<FPathPermissionList>& CreatePermissions = Private::GetAssetTools().GetAssetClassPathPermissionList(EAssetClassAction::CreateAsset);
		if (CreatePermissions->HasFiltering() && !CreatePermissions->PassesFilter(AssetClass->GetClassPathName().ToString()))
		{
			RaiseError(FunctionName, FString::Printf(TEXT("this project does not allow creating %s assets"), *AssetClass->GetName()));
			return false;
		}
		return true;
	}

	bool SaveDefaultConfig(const TCHAR* FunctionName, UObject& Settings, const FString& ConfigFile)
	{
		// Saving is something the Project Settings tab does, so a script can't save where that tab is hidden (UEFN).
		if (!FGlobalTabmanager::Get()->GetTabPermissionList()->PassesFilter(FName(TEXT("ProjectSettings"))))
		{
			RaiseError(FunctionName, TEXT("Project Settings aren't available in this editor"));
			return false;
		}

		const FString FullPath = FPaths::ConvertRelativePathToFull(ConfigFile);
		const bool bIsNewFile = !FPlatformFileManager::Get().GetPlatformFile().FileExists(*FullPath);

		FText Error;
		if (!SettingsHelpers::CheckOutOrAddFile(FullPath, false /* bForceSourceControlUpdate */, false /* ShowErrorInNotification */)
			&& !SettingsHelpers::MakeWritable(FullPath, false /* ShowErrorInNotification */, &Error))
		{
			RaiseError(FunctionName, Error.ToString());
			return false;
		}

		if (!Settings.TryUpdateDefaultConfigFile(FullPath, false /* bWarnIfFail */))
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' is read-only"), *FullPath));
			return false;
		}

		// Only a file that exists can be marked for add.
		if (bIsNewFile)
		{
			SettingsHelpers::CheckOutOrAddFile(FullPath, false /* bForceSourceControlUpdate */, false /* ShowErrorInNotification */);
		}
		return true;
	}
}
