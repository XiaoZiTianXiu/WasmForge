// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AutoReimport/AssetSourceFilenameCache.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetDataTagMap.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Async/ParallelFor.h"
#include "CoreGlobals.h"
#include "EditorFramework/AssetImportData.h"
#include "HAL/Platform.h"
#include "HAL/PlatformCrt.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/NameTypes.h"
#include "UObject/Object.h"

FAssetSourceFilenameCache::FAssetSourceFilenameCache()
	: CachePipe(UE_SOURCE_LOCATION)
{
	if (IsEngineExitRequested())
	{
		// This can get created for the first time on shutdown, if so don't do anything
		return;
	}
	
	TRACE_CPUPROFILER_EVENT_SCOPE(FAssetSourceFilenameCache::FAssetSourceFilenameCache);

	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();

	AssetRegistry.OnAssetsAdded().AddRaw(this, &FAssetSourceFilenameCache::HandleOnAssetsAdded);
	AssetRegistry.OnAssetsRemoved().AddRaw(this, &FAssetSourceFilenameCache::HandleOnAssetsRemoved);
	AssetRegistry.OnAssetRenamed().AddRaw(this, &FAssetSourceFilenameCache::HandleOnAssetRenamed);

	UAssetImportData::OnImportDataChanged.AddRaw(this, &FAssetSourceFilenameCache::HandleOnAssetUpdated);

	// Do the memory only part sequentially since it is not thread-safe at the moment.
	TSet<FName> PackagesToSkip;
	AssetRegistry.EnumerateAllAssets(
		[this, &PackagesToSkip](const FAssetData& AssetData)
		{
			HandleOnAssetAddedInternal(AssetData);
			PackagesToSkip.Add(AssetData.PackageName);
			return true;
		},
		UE::AssetRegistry::EEnumerateAssetsFlags::OnlyInMemoryAssets
	);

	// Move the disk enumeration to the pipe since it is thread-safe and sequential with other operations via the pipe.
	CachePipe.Launch(UE_SOURCE_LOCATION, [this, PackagesToSkip = MoveTemp(PackagesToSkip)]() {
		TRACE_CPUPROFILER_EVENT_SCOPE(FAssetSourceFilenameCache::InitSourceFilenameCache);

		IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();

		AssetRegistry.EnumerateAllAssets(
			[this, &PackagesToSkip](const FAssetData& AssetData)
			{
				if (!PackagesToSkip.Contains(AssetData.PackageName))
				{
					HandleOnAssetAddedInternal(AssetData);
				}
				return true;
			},
			// Improves performance of the scan by using the NonReentrant flag. The contract is that we're not going to access the asset registry while we're in
			// our callback. Hence, HandleOnAssetAddedInternal should not recurse into the asset registry otherwise it could lead to a deadlock.
			UE::AssetRegistry::EEnumerateAssetsFlags::OnlyOnDiskAssets | UE::AssetRegistry::EEnumerateAssetsFlags::Parallel | UE::AssetRegistry::EEnumerateAssetsFlags::NonReentrant
		);

	}, LowLevelTasks::ETaskPriority::BackgroundNormal);
}

void FAssetSourceFilenameCache::HandleOnAssetAddedInternal(const FAssetData& AssetData)
{
	if (TOptional<FAssetImportInfo> ImportData = ExtractAssetImportInfo(AssetData))
	{
		for (const auto& SourceFile : ImportData->SourceFiles)
		{
			SourceFileToObjectPathCache.FindOrProduceAndApplyForWrite(
				FPaths::GetCleanFilename(SourceFile.RelativeFilename),
				[]()
				{
					return TSet<FSoftObjectPath>();
				},
				[&AssetData](TSet<FSoftObjectPath>& Value)
				{
					Value.Add(AssetData.GetSoftObjectPath());
				}
			);
		}
	}
}

FAssetSourceFilenameCache& FAssetSourceFilenameCache::Get()
{
	static FAssetSourceFilenameCache Cache;
	return Cache;
}

void FAssetSourceFilenameCache::Shutdown()
{
	FAssetRegistryModule* AssetRegistryModule = FModuleManager::GetModulePtr<FAssetRegistryModule>("AssetRegistry");
	if (AssetRegistryModule)
	{
		IAssetRegistry* AssetRegistry = AssetRegistryModule->TryGet();
		if (AssetRegistry)
		{
			AssetRegistry->OnAssetsAdded().RemoveAll(this);
			AssetRegistry->OnAssetsRemoved().RemoveAll(this);
			AssetRegistry->OnAssetRenamed().RemoveAll(this);
		}
	}
	
	AssetRenamedEvent.Clear();

	UAssetImportData::OnImportDataChanged.RemoveAll(this);
}

TOptional<FAssetImportInfo> FAssetSourceFilenameCache::ExtractAssetImportInfo(const FAssetData& AssetData)
{
	static const FName LegacySourceFilePathName("SourceFile");

	FAssetDataTagMapSharedView::FFindTagResult Result = AssetData.TagsAndValues.FindTag(UObject::SourceFileTagName());
	if (Result.IsSet())
	{
		return FAssetImportInfo::FromJson(Result.GetValue());
	}
	else
	{
		FAssetDataTagMapSharedView::FFindTagResult ResultLegacy = AssetData.TagsAndValues.FindTag(LegacySourceFilePathName);
		if (ResultLegacy.IsSet())
		{
			FAssetImportInfo Legacy;
			Legacy.Insert(ResultLegacy.GetValue());
			return Legacy;
		}
		else
		{
			return TOptional<FAssetImportInfo>();
		}
	}
}

void FAssetSourceFilenameCache::HandleOnAssetsAdded(TConstArrayView<FAssetData> Assets)
{
	CachePipe.Launch(UE_SOURCE_LOCATION, [this, Assets=TArray<FAssetData>(Assets)](){
		TRACE_CPUPROFILER_EVENT_SCOPE(FAssetSourceFilenameCache::HandleOnAssetsAdded);
		
		ParallelFor(Assets.Num(), [this, &Assets](int32 Index)
		{
			HandleOnAssetAddedInternal(Assets[Index]);
		});

	}, LowLevelTasks::ETaskPriority::BackgroundNormal);
}

void FAssetSourceFilenameCache::HandleOnAssetsRemoved(TConstArrayView<FAssetData> Assets)
{
	CachePipe.Launch(UE_SOURCE_LOCATION, [this, Assets=TArray<FAssetData>(Assets)](){
		TRACE_CPUPROFILER_EVENT_SCOPE(FAssetSourceFilenameCache::HandleOnAssetsRemoved);

		ParallelFor(Assets.Num(), [this, &Assets](int32 Index)
		{
			const FAssetData& AssetData = Assets[Index];
			if (TOptional<FAssetImportInfo> ImportData = ExtractAssetImportInfo(AssetData))
			{
				for (auto& SourceFile : ImportData->SourceFiles)
				{
					SourceFileToObjectPathCache.RemoveIf(
						FPaths::GetCleanFilename(SourceFile.RelativeFilename),
						[&AssetData](TSet<FSoftObjectPath>& Value)
						{
							Value.Remove(AssetData.GetSoftObjectPath());

							// Remove the mapping if the set is empty
							return Value.Num() == 0;
						}
					);
				}
			}
		});

	}, LowLevelTasks::ETaskPriority::BackgroundNormal);
}

void FAssetSourceFilenameCache::HandleOnAssetRenamed(const FAssetData& AssetData, const FString& OldPath)
{
	// Capture by ref as we wait inline
	CachePipe.Launch(UE_SOURCE_LOCATION, [this, &AssetData, &OldPath]() {
		TOptional<FAssetImportInfo> ImportData = ExtractAssetImportInfo(AssetData);
		if (ImportData.IsSet())
		{
			for (auto& SourceFile : ImportData->SourceFiles)
			{
				FString CleanFilename = FPaths::GetCleanFilename(SourceFile.RelativeFilename);

				SourceFileToObjectPathCache.RemoveIf(
					CleanFilename,
					[&OldPath](TSet<FSoftObjectPath>& Value)
					{
						Value.Remove(FSoftObjectPath(OldPath));

						// Remove the mapping if the set is empty
						return Value.Num() == 0;
					}
				);

				SourceFileToObjectPathCache.FindOrProduceAndApplyForWrite(
					CleanFilename,
					[]()
					{
						return TSet<FSoftObjectPath>();
					},
					[&AssetData](TSet<FSoftObjectPath>& Value)
					{
						Value.Add(AssetData.GetSoftObjectPath());
					}
				);
			}
		}
	}, LowLevelTasks::ETaskPriority::Normal, UE::Tasks::EExtendedTaskPriority::Inline).Wait();

	AssetRenamedEvent.Broadcast(AssetData, OldPath);
}

void FAssetSourceFilenameCache::HandleOnAssetUpdated(const FAssetImportInfo& OldData, const UAssetImportData* ImportData)
{
	// Run inline on pipe to safely use ImportData
	CachePipe.Launch(UE_SOURCE_LOCATION, [this, &OldData, ImportData]() {
		FSoftObjectPath ObjectPath = FSoftObjectPath(ImportData->GetOuter());

		for (const auto& SourceFile : OldData.SourceFiles)
		{
			FString CleanFilename = FPaths::GetCleanFilename(SourceFile.RelativeFilename);

			SourceFileToObjectPathCache.RemoveIf(
				CleanFilename,
				[&ObjectPath](TSet<FSoftObjectPath>& Value)
				{
					Value.Remove(ObjectPath);

					// Remove the mapping if the set is empty
					return Value.Num() == 0;
				}
			);
		}

		for (const auto& SourceFile : ImportData->SourceData.SourceFiles)
		{
			SourceFileToObjectPathCache.FindOrProduceAndApplyForWrite(
				FPaths::GetCleanFilename(SourceFile.RelativeFilename),
				[]()
				{
					return TSet<FSoftObjectPath>();
				},
				[&ObjectPath](TSet<FSoftObjectPath>& Value)
				{
					Value.Add(ObjectPath);
				}
			);
		}
	}, LowLevelTasks::ETaskPriority::Normal, UE::Tasks::EExtendedTaskPriority::Inline).Wait();
}

TArray<FAssetData> FAssetSourceFilenameCache::GetAssetsPertainingToFile(const IAssetRegistry& Registry, const FString& AbsoluteFilename) const
{
	return CachePipe.Launch(UE_SOURCE_LOCATION, [this, &Registry, &AbsoluteFilename]()
	{
		TSet<FSoftObjectPath> ObjectPaths;
		SourceFileToObjectPathCache.FindAndApply(FPaths::GetCleanFilename(AbsoluteFilename),
			[&ObjectPaths](const TSet<FSoftObjectPath>& Value)
			{
				ObjectPaths = Value;
			}
		);

		TArray<FAssetData> Assets;
		for (const FSoftObjectPath& Path : ObjectPaths)
		{
			FAssetData Asset = Registry.GetAssetByObjectPath(Path);
			TOptional<FAssetImportInfo> ImportInfo = ExtractAssetImportInfo(Asset);
			if (ImportInfo.IsSet())
			{
				auto AssetPackagePath = FPackageName::LongPackageNameToFilename(Asset.PackagePath.ToString() / TEXT(""));

				// Attempt to find the matching source filename in the list of imported sorce files (generally there are only one of these)
				const bool bWasImportedFromFile = ImportInfo->SourceFiles.ContainsByPredicate([&](const FAssetImportInfo::FSourceFile& File){

					if (AbsoluteFilename == FPaths::ConvertRelativePathToFull(AssetPackagePath / File.RelativeFilename) ||
						AbsoluteFilename == FPaths::ConvertRelativePathToFull(File.RelativeFilename))
					{
						return true;
					}

					return false;
				});

				if (bWasImportedFromFile)
				{
					Assets.Emplace();
					Swap(Asset, Assets[Assets.Num() - 1]);
				}
			}
		}

		return Assets;
	}, LowLevelTasks::ETaskPriority::Normal, UE::Tasks::EExtendedTaskPriority::Inline).GetResult();
}
