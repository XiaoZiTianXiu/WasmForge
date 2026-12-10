// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantPendingFile.h"

#include "ActorFolder.h"
#include "ActorFolderDesc.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Containers/Array.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/NameTypes.h"
#include "UObject/PrimaryAssetId.h"

namespace UE::AIAssistant
{
	namespace PendingFile
	{
		// Engine scratch space rather than project content, and so must never
		// reach the user's pending file list. A tool call that touches an object
		// living here records its package like any other, so without this filter
		// the transient package surfaces as "Transient.uasset" alongside the
		// assets the user actually changed.
		//
		// Matched case-insensitively against the whole long package name, so an
		// asset a user legitimately named "Transient" is unaffected.
		static constexpr const TCHAR* NeverReportedPackageName =
			TEXT("/Engine/Transient");

		// Registry tag carrying an actor's user-visible label. The only readable
		// name a One-File-Per-Actor package has: the package itself is named for a
		// hash of the actor GUID.
		static const FName ActorLabelTagName(TEXT("ActorLabel"));

		// Whether a package the agent touched belongs in the user's pending file list.
		static bool IsReportablePackage(const FString& LongPackageName)
		{
			if (LongPackageName.IsEmpty())
			{
				return false;
			}
			if (LongPackageName.Equals(NeverReportedPackageName, ESearchCase::IgnoreCase))
			{
				return false;
			}
			// Code packages have no file behind them to accept or revert.
			if (FPackageName::IsScriptPackage(LongPackageName))
			{
				return false;
			}
			return true;
		}

		// User-facing name for a whole package, resolved against the live registry.
		static FString GetPackageDisplayNameFromRegistry(const FString& LongPackageName)
		{
			TArray<FAssetData> Assets;
			if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
			{
				// Unfiltered: the asset registry's own filter hides classes the
				// content browser does not show, and an external actor can be
				// among them - but it is exactly the asset we need to name.
				AssetRegistry->GetAssetsByPackageName(
					FName(*LongPackageName), Assets,
					/*bIncludeOnlyOnDiskAssets=*/false, /*bSkipARFilteredAssets=*/false);
			}
			return GetPackageDisplayName(LongPackageName, Assets);
		}
	} // namespace PendingFile

	FString GetAssetDisplayName(const FAssetData& AssetData)
	{
		FString DisplayName;
		if (AssetData.GetTagValue(PendingFile::ActorLabelTagName, DisplayName)
			&& !DisplayName.IsEmpty())
		{
			return DisplayName;
		}
		if (AssetData.GetTagValue(FPrimaryAssetId::PrimaryAssetDisplayNameTag, DisplayName)
			&& !DisplayName.IsEmpty())
		{
			return DisplayName;
		}
		if (AssetData.AssetClassPath == UActorFolder::StaticClass()->GetClassPathName())
		{
			const FString ActorFolderPath =
				UActorFolder::GetAssetRegistryInfoFromPackage(AssetData.PackageName).GetDisplayName();
			if (!ActorFolderPath.IsEmpty())
			{
				return ActorFolderPath;
			}
		}
		return AssetData.AssetName.ToString();
	}

	FString GetPackageDisplayName(
		const FString& LongPackageName, TConstArrayView<FAssetData> Assets)
	{
		const FAssetData* NamingAsset = nullptr;
		for (const FAssetData& Asset : Assets)
		{
			// A redirector is an implementation detail of a rename, never the
			// asset the user thinks they changed.
			if (Asset.IsRedirector())
			{
				continue;
			}
			// The main asset settles it outright; anything else is only a
			// candidate, kept in case the package turns out not to have one.
			if (Asset.IsUAsset())
			{
				NamingAsset = &Asset;
				break;
			}
			if (!NamingAsset)
			{
				NamingAsset = &Asset;
			}
		}
		return NamingAsset
			? GetAssetDisplayName(*NamingAsset)
			: FPackageName::GetShortName(LongPackageName);
	}

	TOptional<FPendingFileMetadata> MakePendingFileForPackage(
		const FString& LongPackageName, TOptional<EPendingFileStatus> KnownStatus)
	{
		if (!PendingFile::IsReportablePackage(LongPackageName))
		{
			return {};
		}

		FPendingFileMetadata File;
		FString Filename;
		const bool bExistsOnDisk = FPackageName::DoesPackageExist(LongPackageName, &Filename);
		if (!bExistsOnDisk
			&& !FPackageName::TryConvertLongPackageNameToFilename(
				LongPackageName, Filename, FPackageName::GetAssetPackageExtension()))
		{
			Filename = LongPackageName;
		}
		// On-disk existence is only a fallback: a package the agent created has
		// already been saved by the time this runs, so it looks identical to one
		// the agent edited. It still catches a package created but never saved.
		File.Status = KnownStatus.Get(
			bExistsOnDisk ? EPendingFileStatus::Modified : EPendingFileStatus::Added);
		File.FullPath = FPaths::ConvertRelativePathToFull(Filename);
		File.DisplayName = PendingFile::GetPackageDisplayNameFromRegistry(LongPackageName);
		return File;
	}

	TOptional<FPendingFileMetadata> MakePendingFileForFile(
		const FString& FullPath, EPendingFileStatus Status)
	{
		FPendingFileMetadata File;
		File.Status = Status;
		File.FullPath = FullPath;

		FString LongPackageName;
		if (FPackageName::TryConvertFilenameToLongPackageName(FullPath, LongPackageName))
		{
			if (!PendingFile::IsReportablePackage(LongPackageName))
			{
				return {};
			}
			File.DisplayName = PendingFile::GetPackageDisplayNameFromRegistry(LongPackageName);
		}
		else
		{
			// Not a content package (a config file, a Verse source file, ...):
			// the filename is the only name it has.
			File.DisplayName = FPaths::GetCleanFilename(FullPath);
		}
		return File;
	}

} // namespace UE::AIAssistant
