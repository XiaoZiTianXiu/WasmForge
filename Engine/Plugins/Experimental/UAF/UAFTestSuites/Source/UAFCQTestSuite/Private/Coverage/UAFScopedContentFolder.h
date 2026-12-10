// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/FileManager.h"
#include "ISourceControlModule.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "PackageTools.h"
#include "UObject/GarbageCollection.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"

namespace UE::UAF::Coverage
{
	// A /Game folder a coverage test may save packages into. However the test ends (including a failed assert part-way), leaving
	// scope unloads every package under the folder, deletes the folder and its files from disk, and drops it from the Asset
	// Registry so the editor does not recreate a placeholder for it. Source control is off while the folder is in use, so a save
	// cannot check a file out or add it to a changelist.
	class FScopedCoverageContentFolder
	{
	public:
		// InFolder is a long package path under the coverage scratch root, such as /Game/__CovTest/Compile. Cleanup deletes the
		// folder recursively, so any other path is refused (nothing is deleted) rather than risk removing content the test does not own.
		// The check is textual, so dot segments and backslashes are refused too: '/Game/__CovTest/../X' would otherwise resolve outside the root.
		explicit FScopedCoverageContentFolder(const FString& InFolder)
			: Folder(InFolder)
			, bOwnsFolder(ensureMsgf(IsScratchFolder(InFolder),
				TEXT("FScopedCoverageContentFolder only manages folders under %s (no '.' or '..' segments), got %s"), ScratchRoot, *InFolder))
		{
		}

		~FScopedCoverageContentFolder()
		{
			Cleanup();
		}

		UE_NONCOPYABLE(FScopedCoverageContentFolder);

		FString GetPackageName(const TCHAR* InAssetName) const
		{
			return Folder / InAssetName;
		}

		static FString GetFilename(const FString& InPackageName)
		{
			return FPackageName::LongPackageNameToFilename(InPackageName, FPackageName::GetAssetPackageExtension());
		}

	private:
		static bool IsScratchFolder(const FString& InFolder)
		{
			if (!InFolder.StartsWith(ScratchRoot) || InFolder.Len() <= FCString::Strlen(ScratchRoot) || InFolder.Contains(TEXT("\\")))
			{
				return false;
			}
			TArray<FString> Segments;
			InFolder.ParseIntoArray(Segments, TEXT("/"), /*InCullEmpty*/ false);
			// Leading '/' gives one empty segment; any other empty, '.' or '..' segment is refused
			for (int32 Index = 1; Index < Segments.Num(); ++Index)
			{
				if (Segments[Index].IsEmpty() || Segments[Index] == TEXT(".") || Segments[Index] == TEXT(".."))
				{
					return false;
				}
			}
			return true;
		}

		void Cleanup() const
		{
			if (!bOwnsFolder)
			{
				return;
			}
			const FString Prefix = Folder + TEXT("/");
			TArray<UPackage*> Packages;
			ForEachObjectOfClass(UPackage::StaticClass(), [&Packages, &Prefix](UObject* InObject)
			{
				if (InObject->GetName().StartsWith(Prefix))
				{
					Packages.Add(CastChecked<UPackage>(InObject));
				}
			});
			if (!Packages.IsEmpty())
			{
				FText Ignored;
				UPackageTools::UnloadPackages(Packages, Ignored, /*bUnloadDirtyPackages*/ true);
			}
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

			IFileManager::Get().DeleteDirectory(*FPackageName::LongPackageNameToFilename(Folder), /*RequireExists*/ false, /*Tree*/ true);
			IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
			AssetRegistry.RemovePath(Folder);

			// Take the shared parent too once nothing else is in it
			const FString Parent = FPackageName::GetLongPackagePath(Folder);
			const FString ParentDirectory = FPackageName::LongPackageNameToFilename(Parent);
			TArray<FString> Remaining;
			IFileManager::Get().FindFiles(Remaining, *(ParentDirectory / TEXT("*")), true, true);
			if (Remaining.IsEmpty() && Parent.StartsWith(TEXT("/Game/__")))
			{
				IFileManager::Get().DeleteDirectory(*ParentDirectory, false, true);
				AssetRegistry.RemovePath(Parent);
			}
		}

		static constexpr const TCHAR* ScratchRoot = TEXT("/Game/__CovTest/");

		FString Folder;
		bool bOwnsFolder = false;
		FScopedDisableSourceControl DisableSourceControl;
	};
}

#endif // WITH_EDITOR
