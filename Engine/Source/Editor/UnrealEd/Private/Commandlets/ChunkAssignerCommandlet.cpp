// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	ChunkAssignerCommandlet.cpp: used to update cook output with chunk assignment.
	Updates asset registry
	Updates loc settings.
=============================================================================*/

#include "Commandlets/ChunkAssignerCommandlet.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryState.h"
#include "Async/ParallelFor.h"
#include "CookMetadata.h"
#include "HAL/FileManager.h"
#include "Interfaces/ITargetPlatform.h"
#include "Interfaces/ITargetPlatformManagerModule.h"
#include "Internationalization/Internationalization.h"
#include "IoStoreChunkAssignment.h"
#include "Misc/App.h"
#include "Misc/AssetRegistryInterface.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "LocalizationChunkDataGenerator.h"
#include "PipelineCacheUtilities.h"
#include "Serialization/ArrayWriter.h"
#include "Serialization/BufferArchive.h"
#include "Settings/ProjectPackagingSettings.h"


#include UE_INLINE_GENERATED_CPP_BY_NAME(ChunkAssignerCommandlet)

DEFINE_LOG_CATEGORY_STATIC(LogUnrealChunkAssigner, Log, All);

// Convert the structured FChunkAssignment (centralized oplog reader, see
// UE::IoStore::Private::FChunkAssignment::FromOplog) into the chunk-name -> package-names
// shape that the commandlet's downstream steps (AR rewrite, localization chunking)
// already consume.
static TMap<FString, TArray<FName>> ToChunkPackageMap(const UE::IoStore::Private::FChunkAssignment& Assignment)
{
	TMap<FString, TArray<FName>> Result;
	int32 UnresolvedFiles = 0;

	for (const UE::IoStore::Private::FContainerChunk& Container : Assignment.Containers)
	{
		FString ChunkName = Container.Name;
		if (ChunkName.IsEmpty())
		{
			if (Container.ContainerChunkId == MAX_uint32)
			{
				continue;
			}
			ChunkName = FString::Printf(TEXT("pakchunk%u"), Container.ContainerChunkId);
		}

		TArray<FName>& Packages = Result.FindOrAdd(ChunkName);
		for (const UE::IoStore::Private::FContainerChunkFile& File : Container.Files)
		{
			if (File.PackageName.IsEmpty())
			{
				++UnresolvedFiles;
				continue;
			}
			Packages.Add(FName(*File.PackageName));
		}
	}

	if (UnresolvedFiles > 0)
	{
		UE_LOGF(LogUnrealChunkAssigner, Warning,
			"ToChunkPackageMap: %d file entry(s) in 'ChunkAssignment' could not be resolved to a package",
			UnresolvedFiles);
	}

	return Result;
}

// Inverts ReadChunkAssignmentsFromManifestFiles output from chunk→packages into package→sorted ChunkIds.
static TMap<FName, TArray<int32>> BuildPackageToChunkMap(const TMap<FString, TArray<FName>>& ChunkPackages)
{
	TMap<FName, TArray<int32>> Result;
	for (const TPair<FString, TArray<FName>>& Entry : ChunkPackages)
	{
		const int32 ChunkId = FCString::Atoi(*Entry.Key.Mid(8)); // strip "pakchunk" prefix
		for (const FName& PackageName : Entry.Value)
		{
			Result.FindOrAdd(PackageName).AddUnique(ChunkId);
		}
	}
	for (TPair<FName, TArray<int32>>& Entry : Result)
	{
		Entry.Value.Sort();
	}
	return Result;
}

static int32 UpdateAllChunksInfoCsv(const FString& CsvPath, const TMap<FName, TArray<int32>>& PackageChunks)
{
	if (!FPaths::FileExists(CsvPath))
	{
		UE_LOGF(LogUnrealChunkAssigner, Display, "No AllChunksInfo.csv found at %ls; skipping", *CsvPath);
		return 0;
	}

	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *CsvPath))
	{
		UE_LOGF(LogUnrealChunkAssigner, Error, "Failed to read AllChunksInfo.csv: %ls", *CsvPath);
		return 1;
	}
	if (Lines.Num() <= 1)
	{
		return 0; // header only or empty
	}

	// A cooked object emits one row per chunk it belongs to, and those rows are contiguous in the
	// object-path-sorted CSV. Track, per object, how many of the package's new chunks we've placed
	// so multi-chunk packages map their rows to distinct chunk ids. Identity = package + class + size,
	// the columns that stay constant across an object's per-chunk rows.
	TMap<FString, int32> ObjectRowCursor;
	int32 RewrittenRows = 0;
	int32 SurplusRows = 0;

	// Line 0 is the header; leave it untouched.
	for (int32 LineIndex = 1; LineIndex < Lines.Num(); ++LineIndex)
	{
		FString& Line = Lines[LineIndex];
		if (Line.IsEmpty())
		{
			continue;
		}

		TArray<FString> Cols;
		Line.ParseIntoArray(Cols, TEXT(","), false);
		if (Cols.Num() < 6)
		{
			continue; // not a well-formed data row; leave untouched
		}

		const FName PackageName(*Cols[1]);
		const TArray<int32>* NewChunks = PackageChunks.Find(PackageName);
		if (!NewChunks || NewChunks->Num() == 0)
		{
			continue; // package not reassigned; leave row untouched
		}

		const FString ObjectKey = Cols[1] + TEXT("|") + Cols[2] + TEXT("|") + Cols[4];
		int32& Cursor = ObjectRowCursor.FindOrAdd(ObjectKey);
		if (Cursor >= NewChunks->Num())
		{
			// Package now occupies fewer chunks than it has rows here. In-place mode neither adds
			// nor removes rows, so this surplus row is left as-is.
			++SurplusRows;
			continue;
		}

		const int32 NewChunkId = (*NewChunks)[Cursor];

		FString OtherChunks;
		if (NewChunks->Num() == 1)
		{
			OtherChunks = TEXT("None");
		}
		else
		{
			for (int32 ChunkId : *NewChunks)
			{
				if (ChunkId != NewChunkId)
				{
					if (!OtherChunks.IsEmpty())
					{
						OtherChunks += TEXT(" ");
					}
					OtherChunks += FString::FromInt(ChunkId);
				}
			}
		}

		Line = FString::Printf(TEXT("%d,%s,%s,%s,%s,%s"),
			NewChunkId, *Cols[1], *Cols[2], *Cols[3], *Cols[4], *OtherChunks);

		++Cursor;
		++RewrittenRows;
	}

	// Rejoin with LF to match the original cook-time writer (which terminates every line with '\n').
	FString Output = FString::Join(Lines, TEXT("\n"));
	Output += TEXT("\n");
	if (!FFileHelper::SaveStringToFile(Output, *CsvPath))
	{
		UE_LOGF(LogUnrealChunkAssigner, Error, "Failed to write AllChunksInfo.csv: %ls", *CsvPath);
		return 1;
	}

	if (SurplusRows > 0)
	{
		UE_LOGF(LogUnrealChunkAssigner, Display,
			"Updated AllChunksInfo.csv: rewrote %d row(s); left %d surplus row(s) unchanged (package now in fewer chunks): %ls",
			RewrittenRows, SurplusRows, *CsvPath);
	}
	else
	{
		UE_LOGF(LogUnrealChunkAssigner, Display, "Updated AllChunksInfo.csv: rewrote %d row(s): %ls", RewrittenRows, *CsvPath);
	}
	return 0;
}

static int32 UpdateAssetRegistry(
	const FString& InputPath,
	const FString& OutputPath,
	const bool bIsDevelopmentAR,
	const FAssetRegistrySerializationOptions& SaveOptions,
	const TMap<FName, TArray<int32>>& PackageChunks)
{
	FAssetRegistryState State;
	FAssetRegistrySerializationOptions LoadSerializationOptions(bIsDevelopmentAR ? UE::AssetRegistry::ESerializationTarget::ForDevelopment : UE::AssetRegistry::ESerializationTarget::ForGame);
	const FAssetRegistryLoadOptions LoadOptions(LoadSerializationOptions);
	if (!FAssetRegistryState::LoadFromDisk(*InputPath, LoadOptions, State))
	{
		UE_LOGF(LogUnrealChunkAssigner, Error, "Failed to load asset registry: %ls", *InputPath);
		return 1;
	}

	// Collect updates before applying them to avoid modifying the state during enumeration.
	TArray<TPair<const FAssetData*, FAssetData>> PendingUpdates;
	State.EnumerateAllAssets([&](const FAssetData& AssetData)
		{
			if (const TArray<int32>* NewChunks = PackageChunks.Find(AssetData.PackageName))
			{
				FAssetData NewData = AssetData;
				NewData.SetChunkIDs(TConstArrayView<int32>(*NewChunks));
				PendingUpdates.Add({ &AssetData, MoveTemp(NewData) });
			}
		});
	for (TPair<const FAssetData*, FAssetData>& Updated : PendingUpdates)
	{
		State.UpdateAssetData(const_cast<FAssetData*>(Updated.Key), MoveTemp(Updated.Value));
	}

	bool bSuccessWrite = false;
	if (bIsDevelopmentAR)
	{
		FBufferArchive64 SerializedAssetRegistry;
		bSuccessWrite = State.Save(SerializedAssetRegistry, SaveOptions);
		UE::Tasks::TTask<uint64> HashTask = UE::Tasks::Launch(TEXT("HashDevelopmentAssetRegistry"),
			[&SerializedAssetRegistry]()
			{
				FMemoryView ToHash = MakeMemoryView(SerializedAssetRegistry);
				return UE::Cook::FCookMetadataState::ComputeHashOfDevelopmentAssetRegistry(ToHash);
			});
		bSuccessWrite &= FFileHelper::SaveArrayToFile(SerializedAssetRegistry, *OutputPath);
		uint64 DevArXxHash = HashTask.GetResult();

		// Update Cooked Metadata information.
		const FString CookedMetaPath = OutputPath.Replace(TEXT("DevelopmentAssetRegistry.bin"), TEXT("CookMetadata.ucookmeta"));
		if (FPaths::FileExists(CookedMetaPath))
		{
			UE::Cook::FCookMetadataState MetadataState;
			MetadataState.ReadFromFile(CookedMetaPath);
			MetadataState.SetAssociatedDevelopmentAssetRegistryHash(DevArXxHash);
			MetadataState.SaveToFile(CookedMetaPath);
		}
	}
	else
	{
		FArrayWriter SerializedAssetRegistry;
		SerializedAssetRegistry.SetFilterEditorOnly(true);
		bSuccessWrite = State.Save(SerializedAssetRegistry, SaveOptions);
		bSuccessWrite &= FFileHelper::SaveArrayToFile(SerializedAssetRegistry, *OutputPath);
	}
	if (!bSuccessWrite)
	{
		UE_LOGF(LogUnrealChunkAssigner, Error, "Failed to write asset registry: %ls", *OutputPath);
		return 1;
	}

	UE_LOGF(LogUnrealChunkAssigner, Display, "Updated asset registry: %ls", *OutputPath);
	return 0;
}

static int32 GenerateLocalizationByChunk(const FString& CookOutputDir, const ITargetPlatform* TargetPlatform, const TMap<FString, TArray<FName>>& ChunkPackages)
{
	GetMutableDefault<UProjectPackagingSettings>()->ReloadConfig();
	const UProjectPackagingSettings* const PackagingSettings = GetDefault<UProjectPackagingSettings>();
	const int32 CatchAllChunkId = PackagingSettings->LocalizationTargetCatchAllChunkId;

	// Build the list of localization targets to chunk, applying the same blocklist filtering as the cook
	TArray<FString> LocalizationTargetsToChunk = PackagingSettings->LocalizationTargetsToChunk;
	{
		TArray<FString> BlocklistLocalizationTargets;
		GConfig->GetArray(TEXT("Staging"), TEXT("DisallowedLocalizationTargets"), BlocklistLocalizationTargets, GGameIni);
		if (BlocklistLocalizationTargets.Num() > 0)
		{
			LocalizationTargetsToChunk.RemoveAll([&BlocklistLocalizationTargets](const FString& InLocalizationTarget)
			{
				return BlocklistLocalizationTargets.Contains(InLocalizationTarget);
			});
		}
	}
	if (LocalizationTargetsToChunk.IsEmpty())
	{
		UE_LOGF(LogUnrealChunkAssigner, Display, "No localization targets to chunk; skipping GenerateLocalizationByChunk");
		return 0;
	}

	// Discover which cultures to process. Allow explicit override via -COOKCULTURES=en+fr+de+...
	TArray<FString> CookCultures;
	FString CulturesOverride;
	if (FParse::Value(FCommandLine::Get(), TEXT("COOKCULTURES="), CulturesOverride))
	{
		CulturesOverride.ParseIntoArray(CookCultures, TEXT("+"), true);
	}
	else
	{
		CookCultures = PackagingSettings->CulturesToStage;
	}
	TArray<FString> AllCulturesToCook(CookCultures);
	for (const FString& CultureName : CookCultures)
	{
		const TArray<FString> PrioritizedCultureNames = FInternationalization::Get().GetPrioritizedCultureNames(CultureName);
		for (const FString& PrioritizedCultureName : PrioritizedCultureNames)
		{
			AllCulturesToCook.AddUnique(PrioritizedCultureName);
		}
	}
	AllCulturesToCook.Sort();
	if (AllCulturesToCook.IsEmpty())
	{
		UE_LOGF(LogUnrealChunkAssigner, Warning, "No cultures discovered for localization chunking; skipping");
		return 0;
	}

	const FString LocalizationContentRoot  = FPaths::Combine(CookOutputDir, FApp::GetProjectName(), TEXT("Content"),  TEXT("Localization"));
	const FString LocalizationMetadataRoot = FPaths::Combine(CookOutputDir, FApp::GetProjectName(), TEXT("Metadata"), TEXT("Localization"));

	FLocalizationChunkDataGenerator Generator(CatchAllChunkId, MoveTemp(LocalizationTargetsToChunk), MoveTemp(AllCulturesToCook));
	for (const TPair<FString, TArray<FName>>& Entry : ChunkPackages)
	{
		const int32 ChunkId = FCString::Atoi(*Entry.Key.Mid(8)); // strip "pakchunk"
		const TSet<FName> PackageSet(Entry.Value);
		TArray<FString> OutFiles;
		Generator.GenerateChunkDataFilesForPaths(ChunkId, PackageSet, TargetPlatform, LocalizationContentRoot, LocalizationMetadataRoot, OutFiles);
	}

	UE_LOGF(LogUnrealChunkAssigner, Display, "GenerateLocalizationByChunk complete: %d chunks processed", ChunkPackages.Num());
	return 0;
}

int32 UChunkAssignerCommandlet::Main(const FString& CmdLineParams)
{
	FString CookDir;
	if (!FParse::Value(FCommandLine::Get(), TEXT("CookDir="), CookDir))
	{
		UE_LOGF(LogUnrealChunkAssigner, Error, "-CookDir is required");
		return 1;
	}

	FString PlatformName;
	if (!FParse::Value(FCommandLine::Get(), TEXT("Platform="), PlatformName))
	{
		UE_LOGF(LogUnrealChunkAssigner, Error, "-Platform is required");
		return 1;
	}

	// Resolve ITargetPlatform
	ITargetPlatformManagerModule* TPM = GetTargetPlatformManager();
	if (!TPM)
	{
		UE_LOGF(LogUnrealChunkAssigner, Error, "ITargetPlatformManagerModule not available");
		return 1;
	}
	const ITargetPlatform* TargetPlatform = TPM->FindTargetPlatform(PlatformName);
	if (!TargetPlatform)
	{
		UE_LOGF(LogUnrealChunkAssigner, Error, "Unknown platform: %ls", *PlatformName);
		return 1;
	}

	// OplogChunkAssigner that produced the op supplies the
	// Zen project / oplog IDs on the command line.
	FString ProjectId;
	FString OplogId;
	if (!FParse::Value(FCommandLine::Get(), TEXT("ProjectId="), ProjectId) || ProjectId.IsEmpty())
	{
		UE_LOGF(LogUnrealChunkAssigner, Error, "-ProjectId is required (Zen project id for the cook platform)");
		return 1;
	}
	if (!FParse::Value(FCommandLine::Get(), TEXT("OplogId="), OplogId) || OplogId.IsEmpty())
	{
		UE_LOGF(LogUnrealChunkAssigner, Error, "-OplogId is required (Zen oplog id for the cook platform)");
		return 1;
	}

	TIoStatusOr<UE::IoStore::Private::FChunkAssignment> AssignmentStatus =
		UE::IoStore::Private::FChunkAssignment::FromOplog(ProjectId, OplogId);
	if (!AssignmentStatus.IsOk())
	{
		UE_LOGF(LogUnrealChunkAssigner, Error,
			"Failed to read chunk assignment from oplog %ls.%ls: %ls",
			*ProjectId, *OplogId, *AssignmentStatus.Status().ToString());
		return 1;
	}

	TMap<FString, TArray<FName>> ChunkPackages = ToChunkPackageMap(AssignmentStatus.ConsumeValueOrDie());
	if (ChunkPackages.IsEmpty())
	{
		UE_LOGF(LogUnrealChunkAssigner, Error,
			"No chunk assignments found in oplog %ls.%ls", *ProjectId, *OplogId);
		return 0;
	}

	const TMap<FName, TArray<int32>> PackageChunks = BuildPackageToChunkMap(ChunkPackages);

	FString AssetRegistryFile;
	if (FParse::Value(FCommandLine::Get(), TEXT("AssetRegistryFile="), AssetRegistryFile))
	{
		FString OutputFile = AssetRegistryFile;
		FParse::Value(FCommandLine::Get(), TEXT("AssetRegistryOutputFile="), OutputFile);

		IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
		FAssetRegistrySerializationOptions SaveOptions;
		AssetRegistry.InitializeSerializationOptions(SaveOptions, TargetPlatform, UE::AssetRegistry::ESerializationTarget::ForGame);
		SaveOptions.bSerializeAssetRegistry = true;

		if (int32 Ret = UpdateAssetRegistry(AssetRegistryFile, OutputFile, false, SaveOptions, PackageChunks))
		{
			return Ret;
		}
	}

	FString DevAssetRegistryFile;
	if (FParse::Value(FCommandLine::Get(), TEXT("DevelopmentAssetRegistryFile="), DevAssetRegistryFile))
	{
		FString OutputFile = DevAssetRegistryFile;
		FParse::Value(FCommandLine::Get(), TEXT("DevelopmentAssetRegistryOutputFile="), OutputFile);

		IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
		FAssetRegistrySerializationOptions DevSaveOptions;
		AssetRegistry.InitializeSerializationOptions(DevSaveOptions, TargetPlatform, UE::AssetRegistry::ESerializationTarget::ForDevelopment);
		DevSaveOptions.bKeepDevelopmentAssetRegistryTags = true;

		if (int32 Ret = UpdateAssetRegistry(DevAssetRegistryFile, OutputFile, true, DevSaveOptions, PackageChunks))
		{
			return Ret;
		}

		// Look for the AllChunkInfo and also update that if it exists.
		const FString AllChunksInfoFile = FPaths::Combine(FPaths::GetPath(DevAssetRegistryFile), TEXT("AllChunksInfo.csv"));
		if (int32 Ret = UpdateAllChunksInfoCsv(AllChunksInfoFile, PackageChunks))
		{
			return Ret;
		}
	}

	if (FParse::Param(FCommandLine::Get(), TEXT("GenerateLocalization")))
	{
		if (int32 Ret = GenerateLocalizationByChunk(CookDir, TargetPlatform, ChunkPackages))
		{
			return Ret;
		}
	}

	return 0;
}
