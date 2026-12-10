// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IoStoreLoader.h"
#include "IoStoreDependencyViewer.h"
#include "IoStoreReaderAdapter.h"
#include "IoStoreReaderZenBuild.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/PlatformFileManager.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/LargeMemoryReader.h"
#include "IO/IoStore.h"
#include "IO/IoDispatcher.h"
#include "Async/ParallelFor.h"
#include "IO/IoContainerMeta.h"
#include "IO/Serialization/OnDemandContainerToc.h"
#include "Tasks/Task.h"
#include "Containers/Queue.h"

FIoStoreLoader::FIoStoreLoader() = default;

FIoStoreLoader::~FIoStoreLoader()
{
	WaitForBackgroundTask();
}

// ============================================================================
// FLoadingProgressCallbacks::CreateConsoleCallbacks
// ============================================================================

FLoadingProgressCallbacks FLoadingProgressCallbacks::CreateConsoleCallbacks()
{
	FLoadingProgressCallbacks Callbacks;
	Callbacks.OnProgressText = [](const FString& Text) {
		UE_LOGF(LogIoStoreDependencyViewer, Display, "[Progress] %ls", *Text);
	};
	Callbacks.OnError = [](const FString& Container, const FString& Msg) {
		UE_LOGF(LogIoStoreDependencyViewer, Error, "[%ls] %ls", *Container, *Msg);
	};
	Callbacks.OnWarning = [](const FString& Container, const FString& Msg) {
		UE_LOGF(LogIoStoreDependencyViewer, Warning, "[%ls] %ls", *Container, *Msg);
	};
	Callbacks.OnStatusMessage = [](const FString& Msg) {
		UE_LOGF(LogIoStoreDependencyViewer, Display, "[Status] %ls", *Msg);
	};
	Callbacks.OnTick = []() {
		FPlatformProcess::Sleep(0.016f);
	};
	Callbacks.OnLoadComplete = nullptr;  // No wait in headless mode
	return Callbacks;
}

// ============================================================================
// Data access
// ============================================================================

TSharedPtr<FIoStoreAssetInfo> FIoStoreLoader::FindAssetByPackageId(const FPackageId& PackageId)
{
	FScopeLock Lock(&SharedDataLock);
	TSharedPtr<FIoStoreAssetInfo>* Found = PackageIdToAsset.Find(PackageId);
	return Found ? *Found : nullptr;
}

TSharedPtr<FIoStoreAssetInfo> FIoStoreLoader::FindAssetByChunkId(const FIoChunkId& ChunkId)
{
	FScopeLock Lock(&SharedDataLock);
	TSharedPtr<FIoStoreAssetInfo>* Found = ChunkIdToAsset.Find(ChunkId);
	return Found ? *Found : nullptr;
}

// ============================================================================
// ClearData / WaitForBackgroundTask
// ============================================================================

void FIoStoreLoader::ClearData()
{
	// Wait for any in-flight operation before clearing
	WaitForBackgroundTask();

	FScopeLock Lock(&SharedDataLock);

	AllAssets.Empty();
	ChunkIdToAsset.Empty();
	PackageIdToAsset.Empty();
	PackageIdToReferencers.Empty();

	// Close all file handles to release locks
	IoStoreAdapters.Empty();
	MetaReader.Reset();

	// Clean up PartCache directory before resetting parameters
	// Zen really struggles with processing stale PartCache files, so delete them on clear
	if (!BaseDownloadDirectory.IsEmpty())
	{
		IoStoreConfig::CleanupPartCache(BaseDownloadDirectory);
	}

	// Reset cloud/partial download parameters to prevent stale state
	bUsePartialDownloads = false;
	ZenExePath.Empty();
	OidcExePath.Empty();
	CloudNamespace.Empty();
	CloudBucket.Empty();
	CloudBuildId.Empty();
	CloudProxyUrl.Empty();
	BaseDownloadDirectory.Empty();
	LoadedBuildSource.Empty();
}

void FIoStoreLoader::WaitForBackgroundTask()
{
	if (ActiveBackgroundTask.IsValid() && !ActiveBackgroundTask.IsCompleted())
	{
		UE_LOGF(LogIoStoreDependencyViewer, Display, "Waiting for background task to complete...");
		ActiveBackgroundTask.Wait();
	}
	ActiveBackgroundTask = UE::Tasks::FTask();
	ActiveProgress.Reset();
	State = ELoaderState::Idle;
}

void FIoStoreLoader::RequestCancel()
{
	if (ActiveProgress.IsValid())
	{
		ActiveProgress->bCancelled.store(true);
	}
}

// ============================================================================
// Progress polling
// ============================================================================

FIoStoreLoader::FProgressSnapshot FIoStoreLoader::PollProgress()
{
	FProgressSnapshot Snapshot;
	Snapshot.State = State;

	if (!ActiveProgress.IsValid())
	{
		Snapshot.bComplete = true;
		return Snapshot;
	}

	// Drain progress updates
	{
		FScopeLock Lock(&ActiveProgress->Lock);
		Snapshot.ProgressText = ActiveProgress->ProgressText;
		Snapshot.NewErrors = MoveTemp(ActiveProgress->Errors);
		Snapshot.NewWarnings = MoveTemp(ActiveProgress->Warnings);
		Snapshot.NewStatusMessages = MoveTemp(ActiveProgress->StatusMessages);
	}

	Snapshot.bComplete = ActiveProgress->bComplete.load();
	Snapshot.bSuccess = ActiveProgress->bSuccess.load();

	// If complete, transition to Idle but keep ActiveProgress/Task valid for final Wait
	if (Snapshot.bComplete)
	{
		if (ActiveBackgroundTask.IsValid())
		{
			ActiveBackgroundTask.Wait();
		}
		ActiveBackgroundTask = UE::Tasks::FTask();
		ActiveProgress.Reset();
		State = ELoaderState::Idle;
	}

	return Snapshot;
}

// ============================================================================
// Private helpers
// ============================================================================

FLoadingProgressCallbacks FIoStoreLoader::MakeAsyncProgressCallbacks()
{
	TSharedPtr<FAsyncOperationProgress> Progress = ActiveProgress;

	FLoadingProgressCallbacks Callbacks;
	Callbacks.OnProgressText = [Progress](const FString& Text)
	{
		if (!Progress.IsValid()) return;
		FScopeLock Lock(&Progress->Lock);
		Progress->ProgressText = Text;
	};
	Callbacks.OnError = [Progress](const FString& Container, const FString& Msg)
	{
		if (!Progress.IsValid()) return;
		FScopeLock Lock(&Progress->Lock);
		Progress->Errors.Add(TPair<FString, FString>(Container, Msg));
	};
	Callbacks.OnWarning = [Progress](const FString& Container, const FString& Msg)
	{
		if (!Progress.IsValid()) return;
		FScopeLock Lock(&Progress->Lock);
		Progress->Warnings.Add(TPair<FString, FString>(Container, Msg));
	};
	Callbacks.OnStatusMessage = [Progress](const FString& Msg)
	{
		if (!Progress.IsValid()) return;
		FScopeLock Lock(&Progress->Lock);
		Progress->StatusMessages.Add(Msg);
	};
	Callbacks.OnTick = [Progress]()
	{
		// NO Slate pumping from background thread - main loop handles that
		if (Progress.IsValid() && Progress->bCancelled.load()) return;
		FPlatformProcess::Sleep(0.016f);
	};
	Callbacks.OnLoadComplete = nullptr;  // Main thread handles finalization via PollProgress

	return Callbacks;
}

FString FIoStoreLoader::FindDirectoryWithTocFiles(const FString& RootDirectory)
{
	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();

	// First check if the root directory itself contains .utoc files
	TArray<FString> TocFiles;
	PlatformFile.FindFilesRecursively(TocFiles, *RootDirectory, TEXT(".utoc"));

	if (TocFiles.Num() > 0)
	{
		return FPaths::GetPath(TocFiles[0]);
	}

	// If no .utoc files found, check for .uondemandtoc files
	TArray<FString> OnDemandTocFiles;
	PlatformFile.FindFilesRecursively(OnDemandTocFiles, *RootDirectory, TEXT(".uondemandtoc"));

	if (OnDemandTocFiles.Num() > 0)
	{
		return FPaths::GetPath(OnDemandTocFiles[0]);
	}

	return FString();
}

// ============================================================================
// Metadata loading
// ============================================================================

bool FIoStoreLoader::LoadMetaData(const FString& DirectoryPath)
{
	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();

	TArray<FString> MetaFiles;
	PlatformFile.FindFilesRecursively(MetaFiles, *DirectoryPath, TEXT(".umeta"));

	if (MetaFiles.Num() == 0)
	{
		UE_LOGF(LogIoStoreDependencyViewer, Warning, "No .umeta files found in %ls", *DirectoryPath);
		return false;
	}

	for (const FString& MetaFile : MetaFiles)
	{
		UE_LOGF(LogIoStoreDependencyViewer, Display, "Loading metadata from: %ls", *MetaFile);

		TIoStatusOr<FIoContainerMetaReader> MetaResult = FIoContainerMetaReader::Load(MetaFile);
		if (MetaResult.IsOk())
		{
			MetaReader = MakeShared<FIoContainerMetaReader>(MetaResult.ConsumeValueOrDie());
			UE_LOGF(LogIoStoreDependencyViewer, Display, "Successfully loaded metadata");
			return true;
		}
		else
		{
			UE_LOGF(LogIoStoreDependencyViewer, Warning, "Failed to load metadata from %ls: %ls",
				*MetaFile, *MetaResult.Status().ToString());
		}
	}

	return false;
}

// ============================================================================
// Container header processing
// ============================================================================

void FIoStoreLoader::ProcessContainerHeader(const FIoContainerHeader& Header, const FString& ContainerName)
{
	int32 MatchedCount = 0;
	int32 MissedCount = 0;

	// Build package ID to chunk ID mapping
	for (int32 PackageIndex = 0; PackageIndex < Header.PackageIds.Num(); ++PackageIndex)
	{
		FPackageId PackageId = Header.PackageIds[PackageIndex];

		FIoChunkId PackageChunkId = CreatePackageDataChunkId(PackageId);

		TSharedPtr<FIoStoreAssetInfo>* AssetPtr = ChunkIdToAsset.Find(PackageChunkId);
		if (AssetPtr && AssetPtr->IsValid())
		{
			(*AssetPtr)->PackageId = PackageId;

			if (MetaReader.IsValid())
			{
				TUtf8StringBuilder<256> FilenameBuilder;
				FUtf8StringView ResolvedContainerName;
				FUtf8StringView Filename = MetaReader->GetFilename(PackageChunkId, FilenameBuilder, ResolvedContainerName);
				if (!Filename.IsEmpty())
				{
					(*AssetPtr)->FileName = FString(Filename);
					(*AssetPtr)->PackageName = FString(Filename);
				}
				else
				{
					FString PackageIdString = LexToString(PackageId);
					(*AssetPtr)->FileName = PackageIdString;
					(*AssetPtr)->PackageName = PackageIdString;
				}
			}
			else
			{
				FString PackageIdString = LexToString(PackageId);
				(*AssetPtr)->FileName = PackageIdString;
				(*AssetPtr)->PackageName = PackageIdString;
			}

			PackageIdToAsset.Add(PackageId, *AssetPtr);
			MatchedCount++;

			// Extract hard dependencies (imported packages) from store entries
			const int32 EntrySize = sizeof(FFilePackageStoreEntry);
			if (PackageIndex < INT32_MAX / EntrySize &&
				Header.StoreEntries.Num() >= (PackageIndex + 1) * EntrySize)
			{
				const uint8* EntryPtr = Header.StoreEntries.GetData() + PackageIndex * EntrySize;

				if (!IsAligned(EntryPtr, alignof(FFilePackageStoreEntry)))
				{
					UE_LOGF(LogIoStoreDependencyViewer, Warning,
						"Skipping misaligned FFilePackageStoreEntry at %p (expected %d-byte alignment) for package %ls",
						EntryPtr, (int32)alignof(FFilePackageStoreEntry), *(*AssetPtr)->PackageName);
					continue;
				}

				const FFilePackageStoreEntry* StoreEntry = reinterpret_cast<const FFilePackageStoreEntry*>(EntryPtr);

				for (const FPackageId& ImportedPackage : StoreEntry->ImportedPackages)
				{
					FAssetDependency HardDep(ImportedPackage, false);
					(*AssetPtr)->HardDependencies.Add(HardDep);

					FAssetDependency ReverseHardDep(PackageId, false);
					PackageIdToReferencers.FindOrAdd(ImportedPackage).Add(ReverseHardDep);
				}
			}
		}
		else
		{
			MissedCount++;
		}
	}

	// Extract soft dependencies from soft package references
	if (Header.SoftPackageReferences.bContainsSoftPackageReferences && Header.SoftPackageReferences.PackageIds.Num() > 0)
	{
		const uint8* IndicesData = Header.SoftPackageReferences.PackageIndices.GetData();
		int32 CurrentOffset = 0;

		for (int32 PackageIndex = 0; PackageIndex < Header.PackageIds.Num() && CurrentOffset < Header.SoftPackageReferences.PackageIndices.Num(); ++PackageIndex)
		{
			FPackageId PackageId = Header.PackageIds[PackageIndex];
			FIoChunkId PackageChunkId = CreatePackageDataChunkId(PackageId);

			const int32 HeaderSize = sizeof(uint32) * 2;
			if (CurrentOffset <= Header.SoftPackageReferences.PackageIndices.Num() - HeaderSize)
			{
				uint32 ArrayHeader[2];
				FMemory::Memcpy(ArrayHeader, IndicesData + CurrentOffset, sizeof(uint32) * 2);
				uint32 NumSoftRefs = ArrayHeader[0];
				uint32 OffsetToData = ArrayHeader[1];

				TSharedPtr<FIoStoreAssetInfo>* AssetPtr = ChunkIdToAsset.Find(PackageChunkId);
				if (AssetPtr && AssetPtr->IsValid())
				{
					const int64 RequiredSize = (int64)OffsetToData + (int64)NumSoftRefs * sizeof(uint32);
					if (NumSoftRefs > 0 && RequiredSize >= 0 && CurrentOffset <= Header.SoftPackageReferences.PackageIndices.Num() - RequiredSize)
					{
						for (uint32 i = 0; i < NumSoftRefs; ++i)
						{
							uint32 RefIndex;
							FMemory::Memcpy(&RefIndex, IndicesData + CurrentOffset + OffsetToData + i * sizeof(uint32), sizeof(uint32));

							if (RefIndex < (uint32)Header.SoftPackageReferences.PackageIds.Num())
							{
								FPackageId SoftRefPackageId = Header.SoftPackageReferences.PackageIds[RefIndex];
								FAssetDependency SoftDep(SoftRefPackageId, true);
								(*AssetPtr)->SoftDependencies.Add(SoftDep);

								FAssetDependency ReverseSoftDep(PackageId, true);
								PackageIdToReferencers.FindOrAdd(SoftRefPackageId).Add(ReverseSoftDep);
							}
						}
					}
				}

				CurrentOffset += sizeof(uint32) * 2;
			}
		}
	}
}


// ============================================================================
// ComputeInclusiveSizes
// ============================================================================
//
// For each asset, walk the hard-dep graph and sum (Size, CompressedSize) of
// every unique reachable asset, including the asset itself. Visited set guards
// against cycles and shared deps so each contributor is counted exactly once.
//
// Implementation notes:
//   - Iterative stack-based DFS (recursive DFS blows the stack on real game
//     graphs — chains 1000+ deep are common).
//   - Visited set is local per source asset, so two assets that share a subtree
//     each see the full subtree weight (this is intentional — inclusive size
//     is a per-asset rollup, not a partition).
//   - The trivial memo "cache the result and return on revisit" doesn't work
//     when the graph has cycles, so we don't try to share work across roots.
//   - Parallel: each asset's rollup is independent — it only writes to its own
//     two fields and only reads from PackageIdToAsset, which is immutable
//     post-load (this method runs after all loading tasks have joined). So we
//     fan out over AllAssets with ParallelFor and let each worker keep its own
//     scratch Visited/Stack. On a 16-core box this drops Fortnite's 2.6M-asset
//     pass from ~100s to a few seconds.
void FIoStoreLoader::ComputeInclusiveSizes()
{
	const int32 NumAssets = AllAssets.Num();

	ParallelFor(NumAssets, [this](int32 AssetIdx)
	{
		const TSharedPtr<FIoStoreAssetInfo>& Root = AllAssets[AssetIdx];
		if (!Root.IsValid())
		{
			return;
		}

		// Default to exclusive size — covers chunks with no package metadata
		// (no PackageId so they can't appear in PackageIdToAsset) and assets
		// with no hard deps.
		uint64 InclusiveSize = Root->Size;
		uint64 InclusiveCompressed = Root->CompressedSize;

		if (Root->PackageId.IsValid() && Root->HardDependencies.Num() > 0)
		{
			// Per-iteration scratch — ParallelFor invokes the body on worker
			// threads, so each call gets its own stack frame and these never
			// race. Cheaper than thread-local storage and matches the prior
			// per-source semantics exactly.
			TSet<FPackageId> Visited;
			TArray<TSharedPtr<FIoStoreAssetInfo>> Stack;

			Visited.Add(Root->PackageId);
			Stack.Add(Root);

			while (Stack.Num() > 0)
			{
				const TSharedPtr<FIoStoreAssetInfo> Current = Stack.Pop(EAllowShrinking::No);
				for (const FAssetDependency& Dep : Current->HardDependencies)
				{
					if (!Dep.PackageId.IsValid())
					{
						continue;
					}
					bool bAlready = false;
					Visited.Add(Dep.PackageId, &bAlready);
					if (bAlready)
					{
						continue;
					}

					const TSharedPtr<FIoStoreAssetInfo>* DepAsset = PackageIdToAsset.Find(Dep.PackageId);
					if (DepAsset && DepAsset->IsValid())
					{
						InclusiveSize += (*DepAsset)->Size;
						InclusiveCompressed += (*DepAsset)->CompressedSize;
						Stack.Add(*DepAsset);
					}
				}
			}
		}

		Root->InclusiveSize = InclusiveSize;
		Root->InclusiveCompressedSize = InclusiveCompressed;
	});
}


// ============================================================================
// LoadAllContainersWithProgress (the main container load orchestrator)
// ============================================================================

bool FIoStoreLoader::LoadAllContainersWithProgress(const FString& DirectoryPath, const FLoadingProgressCallbacks& Callbacks)
{
	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();

	// Find all .utoc files
	TArray<FString> TocFiles;
	PlatformFile.FindFilesRecursively(TocFiles, *DirectoryPath, TEXT(".utoc"));

	if (TocFiles.Num() == 0)
	{
		UE_LOGF(LogIoStoreDependencyViewer, Display, "No .utoc files found in %ls, will try .uondemandtoc files", *DirectoryPath);
	}
	else
	{
		UE_LOGF(LogIoStoreDependencyViewer, Display, "Found %d .utoc files", TocFiles.Num());
	}

	// Only perform .utoc validation if we found .utoc files
	if (TocFiles.Num() > 0)
	{
		// Detect if this is a partial download directory (has .utoc but no .ucas files)
		if (!bUsePartialDownloads || ZenExePath.IsEmpty())
		{
			TArray<FString> UcasFiles;
			PlatformFile.FindFilesRecursively(UcasFiles, *DirectoryPath, TEXT(".ucas"));

			int32 RealUcasFiles = 0;
			for (const FString& UcasFile : UcasFiles)
			{
				if (!UcasFile.Contains(TEXT("PartCache")))
				{
					RealUcasFiles++;
				}
			}

			if (RealUcasFiles == 0)
			{
				UE_LOGF(LogIoStoreDependencyViewer, Error, "This directory appears to contain a partial cloud download (no .ucas files found).");
				UE_LOGF(LogIoStoreDependencyViewer, Error, "Partial downloads cannot be loaded via 'Load Directory'.");
				UE_LOGF(LogIoStoreDependencyViewer, Error, "Please use 'Cloud Download' to reload this build, or download the full build (uncheck 'Use partial downloads').");

				if (Callbacks.OnError)
				{
					Callbacks.OnError(TEXT("Load"), TEXT("Cannot load partial download via Load Directory. Use Cloud Download instead."));
				}

				return false;
			}
		}
	}

	// Read MaxConcurrentContainerLoads from config (default 20)
	int32 MaxConcurrentContainerLoads = 20;
	if (GConfig)
	{
		GConfig->GetInt(TEXT("IoStoreDependencyViewer"), TEXT("MaxConcurrentContainerLoads"), MaxConcurrentContainerLoads, GEngineIni);
		MaxConcurrentContainerLoads = FMath::Clamp(MaxConcurrentContainerLoads, 1, 100);
	}

	UE_LOGF(LogIoStoreDependencyViewer, Display, "Using MaxConcurrentContainerLoads = %d", MaxConcurrentContainerLoads);

	// Filter TOC files - skip ones with corresponding .uondemandtoc (game client behavior)
	TArray<FString> FilteredTocFiles;
	if (TocFiles.Num() > 0)
	{
		for (const FString& TocFile : TocFiles)
		{
			FString OnDemandTocPath = FPaths::ChangeExtension(TocFile, TEXT(".uondemandtoc"));
			if (PlatformFile.FileExists(*OnDemandTocPath))
			{
				UE_LOGF(LogIoStoreDependencyViewer, Display, "Skipping %ls (on-demand TOC exists: %ls)",
					*FPaths::GetCleanFilename(TocFile), *FPaths::GetCleanFilename(OnDemandTocPath));
				continue;
			}
			FilteredTocFiles.Add(TocFile);
		}
	}

	const int32 TotalTocs = FilteredTocFiles.Num();
	if (TotalTocs == 0)
	{
		UE_LOGF(LogIoStoreDependencyViewer, Display, "No standard containers to load after filtering");
	}

	// Load encryption keys from crypto.json files (if present)
	TMap<FGuid, FAES::FAESKey> EncryptionKeys;
	UE_LOGF(LogIoStoreDependencyViewer, Display, "Searching for crypto.json files in: %ls", *DirectoryPath);
	bool bKeysLoaded = IoStoreConfig::LoadEncryptionKeysFromDirectory(DirectoryPath, EncryptionKeys);
	UE_LOGF(LogIoStoreDependencyViewer, Display, "Loaded %d encryption key(s) from crypto.json", EncryptionKeys.Num());

	int32 ErrorCount = 0;
	int32 WarningCount = 0;
	FCriticalSection ErrorCountLock;

	if (TotalTocs > 0)
	{
		TArray<UE::Tasks::FTask> AllContainerTasks;
		TArray<UE::Tasks::FTask> ActiveTasks;
		FCriticalSection AdaptersLock;
		int32 NextTocIndex = 0;

		auto CreateLoadTask = [this, &DirectoryPath, &AdaptersLock, &Callbacks, &EncryptionKeys, &ErrorCount, &WarningCount, &ErrorCountLock](const FString& TocFile) -> UE::Tasks::FTask
		{
			return UE::Tasks::Launch(TEXT("LoadContainer"), [this, TocFile, DirectoryPath, &AdaptersLock, &Callbacks, EncryptionKeys, &ErrorCount, &WarningCount, &ErrorCountLock]()
			{
				IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
				// ContainerName stays bare for PartCache directory names and log lines.
				// DisplayContainerName carries the source extension so the GUI / JSON /
				// clipboard can distinguish ".utoc" vs ".uondemandtoc" containers.
				FString ContainerName = FPaths::GetBaseFilename(TocFile);
				FString DisplayContainerName = ContainerName + TEXT(".utoc");

				auto ReportError = [&Callbacks, &ContainerName, &ErrorCount, &ErrorCountLock](const FString& ErrorMsg)
				{
					{
						FScopeLock Lock(&ErrorCountLock);
						ErrorCount++;
					}
					if (Callbacks.OnError)
					{
						Callbacks.OnError(ContainerName, ErrorMsg);
					}
				};

				auto ReportWarning = [&Callbacks, &ContainerName, &WarningCount, &ErrorCountLock](const FString& WarningMsg)
				{
					{
						FScopeLock Lock(&ErrorCountLock);
						WarningCount++;
					}
					if (Callbacks.OnWarning)
					{
						Callbacks.OnWarning(ContainerName, WarningMsg);
					}
				};

				UE_LOGF(LogIoStoreDependencyViewer, Display, "Loading container: %ls", *TocFile);

				FIoStoreTocResource TocResource;
				FIoStatus TocStatus = FIoStoreTocResource::Read(*TocFile, EIoStoreTocReadOptions::Default, TocResource);

				if (!TocStatus.IsOk())
				{
					FString ErrorMsg = FString::Printf(TEXT("Failed to read TOC header: %s"), *TocStatus.ToString());
					UE_LOGF(LogIoStoreDependencyViewer, Error, "%ls - %ls", *ContainerName, *ErrorMsg);
					ReportError(ErrorMsg);
					return;
				}

				const uint8 TocVersion = TocResource.Header.Version;
				const uint8 LatestVersion = static_cast<uint8>(EIoStoreTocVersion::Latest);

				if (TocVersion > LatestVersion)
				{
					FString ErrorMsg = FString::Printf(
						TEXT("Incompatible IoStore version: Container version %d, Latest supported %d. ")
						TEXT("This file was created with a newer version of the engine."),
						TocVersion, LatestVersion);
					UE_LOGF(LogIoStoreDependencyViewer, Error, "%ls - %ls", *ContainerName, *ErrorMsg);
					ReportError(ErrorMsg);
					return;
				}
				else if (TocVersion < static_cast<uint8>(EIoStoreTocVersion::Initial))
				{
					FString ErrorMsg = FString::Printf(TEXT("Invalid IoStore version: %d"), TocVersion);
					UE_LOGF(LogIoStoreDependencyViewer, Error, "%ls - %ls", *ContainerName, *ErrorMsg);
					ReportError(ErrorMsg);
					return;
				}

				UE_LOGF(LogIoStoreDependencyViewer, Display, "  TOC Version: %d (Latest: %d)", TocVersion, LatestVersion);

				FString ContainerPath = FPaths::ChangeExtension(TocFile, TEXT(""));

				TSharedPtr<FIoStoreReaderAdapter> Adapter;

				if (bUsePartialDownloads && !ZenExePath.IsEmpty())
				{
					FString PartCacheDir = FPaths::Combine(DirectoryPath, TEXT("PartCache"), ContainerName);

					UE_LOGF(LogIoStoreDependencyViewer, Display, "  Using partial downloads (zen build reader)");
					UE_LOGF(LogIoStoreDependencyViewer, Display, "  PartCache: %ls", *PartCacheDir);

					TUniquePtr<FIoStoreReaderZenBuild> ZenReader = MakeUnique<FIoStoreReaderZenBuild>();
					FIoStatus Status = ZenReader->Initialize(
						ContainerPath,
						EncryptionKeys,
						ZenExePath,
						OidcExePath,
						CloudNamespace,
						CloudBucket,
						CloudBuildId,
						CloudProxyUrl,
						BaseDownloadDirectory,
						PartCacheDir
					);

					if (!Status.IsOk())
					{
						if (Status.ToString().Contains(TEXT("Missing decryption key")))
						{
							FString WarningMsg = TEXT("Container is encrypted but no decryption key is available.\n")
								TEXT("If this is a cloud build, ensure crypto.json search paths are configured in Engine.ini:\n")
								TEXT("[IoStoreDependencyViewer]\n")
								TEXT("+CryptoJsonSearchPath=<path_template>\n")
								TEXT("See IoStoreDependencyViewer.ini.example for configuration details.");
							UE_LOGF(LogIoStoreDependencyViewer, Warning, "%ls - %ls", *ContainerName, *WarningMsg);
							ReportWarning(WarningMsg);
						}
						else
						{
							FString ErrorMsg = FString::Printf(TEXT("Failed to initialize zen build reader: %s"), *Status.ToString());
							UE_LOGF(LogIoStoreDependencyViewer, Warning, "%ls - %ls", *ContainerName, *ErrorMsg);
							ReportError(ErrorMsg);
						}
						return;
					}

					Adapter = MakeShared<FIoStoreReaderAdapter>(MoveTemp(ZenReader));
				}
				else
				{
					TUniquePtr<FIoStoreReader> StandardReader = MakeUnique<FIoStoreReader>();
					FIoStatus Status = StandardReader->Initialize(*ContainerPath, EncryptionKeys);

					if (!Status.IsOk())
					{
						if (Status.ToString().Contains(TEXT("Missing decryption key")))
						{
							FString WarningMsg = TEXT("Container is encrypted but no decryption key is available.\n")
								TEXT("If this is a cloud build, ensure crypto.json search paths are configured in Engine.ini:\n")
								TEXT("[IoStoreDependencyViewer]\n")
								TEXT("+CryptoJsonSearchPath=<path_template>\n")
								TEXT("See IoStoreDependencyViewer.ini.example for configuration details.");
							UE_LOGF(LogIoStoreDependencyViewer, Warning, "%ls - %ls", *ContainerName, *WarningMsg);
							ReportWarning(WarningMsg);
						}
						else
						{
							FString ErrorMsg = FString::Printf(TEXT("Failed to load container: %s"), *Status.ToString());
							UE_LOGF(LogIoStoreDependencyViewer, Warning, "%ls - %ls", *ContainerName, *ErrorMsg);
							ReportError(ErrorMsg);
						}
						return;
					}

					Adapter = MakeShared<FIoStoreReaderAdapter>(MoveTemp(StandardReader));
				}

				const int32 ChunkCount = Adapter->GetChunkCount();
				UE_LOGF(LogIoStoreDependencyViewer, Display, "Container: %ls, Chunks: %d",
					*ContainerName, ChunkCount);

				// Build the per-container asset list off-lock, then publish in one batch.
				// Avoids ~ChunkCount global-lock round trips per container (a major cause
				// of long-tail stalls when a single huge container's enumerate is the
				// only remaining work — e.g. pakchunk11 / pakchunk30 with 300K+ chunks).
				TArray<TSharedPtr<FIoStoreAssetInfo>> LocalAssets;
				LocalAssets.Reserve(ChunkCount);

				Adapter->EnumerateChunks([&LocalAssets, &DisplayContainerName](FIoStoreTocChunkInfo&& ChunkInfo)
				{
					TSharedPtr<FIoStoreAssetInfo> Asset = MakeShared<FIoStoreAssetInfo>();
					Asset->ChunkId = ChunkInfo.Id;
					Asset->ContainerName = DisplayContainerName;
					Asset->Size = ChunkInfo.Size;
					Asset->CompressedSize = ChunkInfo.CompressedSize;
					Asset->bIsCompressed = ChunkInfo.bIsCompressed;
					Asset->PartitionIndex = ChunkInfo.PartitionIndex;

					Asset->FileName = ChunkInfo.FileName;
					if (Asset->FileName.IsEmpty())
					{
						Asset->FileName = FString::Printf(TEXT("Chunk_%s"), *LexToString(ChunkInfo.Id));
					}

					LocalAssets.Add(MoveTemp(Asset));
					return true;
				});

				{
					FScopeLock Lock(&SharedDataLock);
					AllAssets.Reserve(AllAssets.Num() + LocalAssets.Num());
					ChunkIdToAsset.Reserve(ChunkIdToAsset.Num() + LocalAssets.Num());
					for (TSharedPtr<FIoStoreAssetInfo>& Asset : LocalAssets)
					{
						ChunkIdToAsset.Add(Asset->ChunkId, Asset);
						AllAssets.Add(MoveTemp(Asset));
					}
				}

				FIoChunkId ContainerHeaderChunkId = CreateIoChunkId(Adapter->GetContainerId().Value(), 0, EIoChunkType::ContainerHeader);
				constexpr int32 MaxHeaderRetries = 3;
				bool bHeaderLoaded = false;

				for (int32 Retry = 0; Retry < MaxHeaderRetries && !bHeaderLoaded; ++Retry)
				{
					if (Retry > 0)
					{
						UE_LOGF(LogIoStoreDependencyViewer, Warning, "    Retrying container header read for %ls (attempt %d/%d)",
							*ContainerName, Retry + 1, MaxHeaderRetries);
						FPlatformProcess::Sleep(1.0f);
					}

					TIoStatusOr<FIoBuffer> HeaderBuffer = Adapter->Read(ContainerHeaderChunkId, FIoReadOptions());
					if (HeaderBuffer.IsOk())
					{
						FIoContainerHeader Header;
						FMemoryReaderView HeaderReader(HeaderBuffer.ValueOrDie().GetView());
						HeaderReader << Header;

						if (!HeaderReader.IsError() && !HeaderReader.IsCriticalError() && Header.SoftPackageReferencesSerialInfo.Size > 0)
						{
							const int64 Offset64 = Header.SoftPackageReferencesSerialInfo.Offset;
							const int64 Size64 = Header.SoftPackageReferencesSerialInfo.Size;
							const int64 EndOffset = Offset64 + Size64;
							if (Offset64 >= 0 && Size64 > 0 && EndOffset >= Offset64 && EndOffset <= HeaderReader.TotalSize())
							{
								HeaderReader.Seek(Header.SoftPackageReferencesSerialInfo.Offset);
								HeaderReader << Header.SoftPackageReferences;

								if (!HeaderReader.IsError() && !HeaderReader.IsCriticalError())
								{
									UE_LOGF(LogIoStoreDependencyViewer, Display, "  Loaded soft package references: %d packages",
										Header.SoftPackageReferences.PackageIds.Num());
								}
							}
						}

						if (!HeaderReader.IsError() && !HeaderReader.IsCriticalError())
						{
							FScopeLock Lock(&SharedDataLock);
							ProcessContainerHeader(Header, ContainerName);
							UE_LOGF(LogIoStoreDependencyViewer, Display, "    Container header loaded: %d packages", Header.PackageIds.Num());
							bHeaderLoaded = true;
						}
						else
						{
							UE_LOGF(LogIoStoreDependencyViewer, Error, "    Failed to deserialize container header for %ls", *ContainerName);
						}
					}
					else
					{
						UE_LOGF(LogIoStoreDependencyViewer, Warning, "    Failed to read container header for %ls (attempt %d/%d): %ls",
							*ContainerName, Retry + 1, MaxHeaderRetries, *HeaderBuffer.Status().ToString());
					}
				}

				// Adapter must be added to IoStoreAdapters before we track a failed header load
				// (the final retry pass reuses the same Adapter). Keep a shared copy for that.
				TSharedPtr<FIoStoreReaderAdapter> AdapterForRetry = Adapter;
				{
					FScopeLock Lock(&AdaptersLock);
					IoStoreAdapters.Add(MoveTemp(Adapter));
				}

				if (!bHeaderLoaded)
				{
					// Defer error reporting: queue this container for a final sequential retry.
					// That pass runs after all parallel loads complete, avoiding zen.exe contention.
					UE_LOGF(LogIoStoreDependencyViewer, Warning,
						"    Header load exhausted %d in-task attempts for %ls — queued for final sequential retry",
						MaxHeaderRetries, *ContainerName);

					FScopeLock Lock(&FailedHeaderLoadsLock);
					FailedHeaderLoads.Add({ContainerName, AdapterForRetry, ContainerHeaderChunkId});
				}
			});
		};

		UE_LOGF(LogIoStoreDependencyViewer, Display, "Loading %d containers with max %d concurrent loads...",
			TotalTocs, MaxConcurrentContainerLoads);

		while (NextTocIndex < TotalTocs || ActiveTasks.Num() > 0)
		{
			while (NextTocIndex < TotalTocs && ActiveTasks.Num() < MaxConcurrentContainerLoads)
			{
				const FString& TocFile = FilteredTocFiles[NextTocIndex++];
				UE::Tasks::FTask Task = CreateLoadTask(TocFile);
				AllContainerTasks.Add(Task);
				ActiveTasks.Add(Task);
			}

			for (int32 i = ActiveTasks.Num() - 1; i >= 0; --i)
			{
				if (ActiveTasks[i].IsCompleted())
				{
					ActiveTasks.RemoveAtSwap(i);
				}
			}

			int32 CompletedCount = AllContainerTasks.Num() - ActiveTasks.Num();
			{
				FString StatusSuffix;
				{
					FScopeLock Lock(&ErrorCountLock);
					if (ErrorCount > 0 && WarningCount > 0)
					{
						StatusSuffix = FString::Printf(TEXT(", %d errors, %d warnings"), ErrorCount, WarningCount);
					}
					else if (ErrorCount > 0)
					{
						StatusSuffix = FString::Printf(TEXT(", %d errors"), ErrorCount);
					}
					else if (WarningCount > 0)
					{
						StatusSuffix = FString::Printf(TEXT(", %d warnings"), WarningCount);
					}
				}
				if (Callbacks.OnProgressText)
				{
					Callbacks.OnProgressText(FString::Printf(
						TEXT("Loading %d/%d containers (%d active%s)..."),
						CompletedCount, TotalTocs, ActiveTasks.Num(), *StatusSuffix));
				}
			}
			if (Callbacks.OnTick) { Callbacks.OnTick(); }

			FPlatformProcess::Sleep(0.016f);
		}

		UE_LOGF(LogIoStoreDependencyViewer, Display, "Waiting for all %d container tasks to complete...", AllContainerTasks.Num());

		if (Callbacks.OnProgressText)
		{
			Callbacks.OnProgressText(FString::Printf(TEXT("Finalizing %d containers..."), TotalTocs));
		}
		if (Callbacks.OnTick) { Callbacks.OnTick(); }

		auto AreAllTasksComplete = [](const TArray<UE::Tasks::FTask>& Tasks) -> bool
		{
			for (const UE::Tasks::FTask& Task : Tasks)
			{
				if (!Task.IsCompleted())
				{
					return false;
				}
			}
			return true;
		};

		while (!AreAllTasksComplete(AllContainerTasks))
		{
			if (Callbacks.OnTick) { Callbacks.OnTick(); }
			FPlatformProcess::Sleep(0.016f);
		}

		UE_LOGF(LogIoStoreDependencyViewer, Display, "All container tasks completed. Total assets loaded: %d", AllAssets.Num());

		// Final sequential retry pass for containers that failed header load during parallel phase.
		// Runs one-at-a-time (no concurrent zen.exe contention) with exponential backoff to let
		// transient failures (auth refresh, network hiccups) resolve.
		if (FailedHeaderLoads.Num() > 0)
		{
			const int32 FailedCount = FailedHeaderLoads.Num();
			UE_LOGF(LogIoStoreDependencyViewer, Display,
				"Retrying %d failed containers sequentially...", FailedCount);
			if (Callbacks.OnProgressText)
			{
				Callbacks.OnProgressText(FString::Printf(
					TEXT("Retrying %d failed containers sequentially..."), FailedCount));
			}
			if (Callbacks.OnTick) { Callbacks.OnTick(); }

			// Helper: report a container-scoped error in the outer scope
			auto ReportRetryError = [&Callbacks, &ErrorCount, &ErrorCountLock]
				(const FString& ContainerName, const FString& ErrorMsg)
			{
				{
					FScopeLock Lock(&ErrorCountLock);
					ErrorCount++;
				}
				if (Callbacks.OnError)
				{
					Callbacks.OnError(ContainerName, ErrorMsg);
				}
			};

			constexpr int32 MaxFinalRetries = 5;
			int32 RecoveredCount = 0;

			for (int32 FailedIdx = 0; FailedIdx < FailedHeaderLoads.Num(); ++FailedIdx)
			{
				FFailedHeaderLoad& Failed = FailedHeaderLoads[FailedIdx];

				if (!Failed.Adapter.IsValid())
				{
					ReportRetryError(Failed.ContainerName, TEXT("Adapter missing; cannot retry"));
					continue;
				}

				if (Callbacks.OnProgressText)
				{
					Callbacks.OnProgressText(FString::Printf(
						TEXT("Final retry %d/%d: %s"),
						FailedIdx + 1, FailedCount, *Failed.ContainerName));
				}
				if (Callbacks.OnTick) { Callbacks.OnTick(); }

				bool bSuccess = false;
				for (int32 Retry = 0; Retry < MaxFinalRetries && !bSuccess; ++Retry)
				{
					// Exponential backoff: 2s, 4s, 8s, 16s (skip on first attempt)
					if (Retry > 0)
					{
						const float SleepSeconds = 2.0f * static_cast<float>(1 << (Retry - 1));
						UE_LOGF(LogIoStoreDependencyViewer, Display,
							"  Final retry for %ls (attempt %d/%d) after %.1fs sleep",
							*Failed.ContainerName, Retry + 1, MaxFinalRetries, SleepSeconds);
						FPlatformProcess::Sleep(SleepSeconds);
					}
					else
					{
						UE_LOGF(LogIoStoreDependencyViewer, Display,
							"  Final sequential retry for %ls (attempt %d/%d)",
							*Failed.ContainerName, Retry + 1, MaxFinalRetries);
					}

					TIoStatusOr<FIoBuffer> HeaderBuffer = Failed.Adapter->Read(
						Failed.ContainerHeaderChunkId, FIoReadOptions());

					if (HeaderBuffer.IsOk())
					{
						FIoContainerHeader Header;
						FMemoryReaderView HeaderReader(HeaderBuffer.ValueOrDie().GetView());
						HeaderReader << Header;

						// Load soft package references if present
						if (!HeaderReader.IsError() && !HeaderReader.IsCriticalError()
							&& Header.SoftPackageReferencesSerialInfo.Size > 0)
						{
							const int64 Offset64 = Header.SoftPackageReferencesSerialInfo.Offset;
							const int64 Size64 = Header.SoftPackageReferencesSerialInfo.Size;
							const int64 EndOffset = Offset64 + Size64;
							if (Offset64 >= 0 && Size64 > 0 && EndOffset >= Offset64
								&& EndOffset <= HeaderReader.TotalSize())
							{
								HeaderReader.Seek(Offset64);
								HeaderReader << Header.SoftPackageReferences;
							}
						}

						if (!HeaderReader.IsError() && !HeaderReader.IsCriticalError())
						{
							FScopeLock Lock(&SharedDataLock);
							ProcessContainerHeader(Header, Failed.ContainerName);
							UE_LOGF(LogIoStoreDependencyViewer, Display,
								"  Final retry succeeded for %ls: %d packages",
								*Failed.ContainerName, Header.PackageIds.Num());
							bSuccess = true;
							++RecoveredCount;
						}
						else
						{
							UE_LOGF(LogIoStoreDependencyViewer, Warning,
								"  Final retry %d/%d: failed to deserialize header for %ls",
								Retry + 1, MaxFinalRetries, *Failed.ContainerName);
						}
					}
					else
					{
						UE_LOGF(LogIoStoreDependencyViewer, Warning,
							"  Final retry %d/%d failed for %ls: %ls",
							Retry + 1, MaxFinalRetries, *Failed.ContainerName,
							*HeaderBuffer.Status().ToString());
					}
				}

				if (!bSuccess)
				{
					FString ErrorMsg = FString::Printf(
						TEXT("Failed to load container header for %s after all retries. Dependency data will be missing for this container."),
						*Failed.ContainerName);
					UE_LOGF(LogIoStoreDependencyViewer, Error, "%ls", *ErrorMsg);
					ReportRetryError(Failed.ContainerName, ErrorMsg);
				}
			}

			UE_LOGF(LogIoStoreDependencyViewer, Display,
				"Final retry pass complete: recovered %d/%d containers",
				RecoveredCount, FailedCount);
			if (Callbacks.OnStatusMessage)
			{
				Callbacks.OnStatusMessage(FString::Printf(
					TEXT("Final retry pass: recovered %d/%d failed containers"),
					RecoveredCount, FailedCount));
			}
			FailedHeaderLoads.Empty();
		}

		if (ErrorCount == 0)
		{
			if (Callbacks.OnStatusMessage)
			{
				Callbacks.OnStatusMessage(TEXT("All containers loaded successfully!"));
			}
		}
		else
		{
			if (Callbacks.OnStatusMessage)
			{
				Callbacks.OnStatusMessage(FString::Printf(TEXT("Loaded %d containers with %d errors."),
					TotalTocs, ErrorCount));
			}
		}

		if (Callbacks.OnProgressText)
		{
			Callbacks.OnProgressText(FString::Printf(
				TEXT("Loaded %d containers (%d errors). Resolving dependency names..."),
				TotalTocs, ErrorCount));
		}
		if (Callbacks.OnTick) { Callbacks.OnTick(); }

		UE_LOGF(LogIoStoreDependencyViewer, Display, "All containers loaded, resolving dependency names...");

		int32 TotalDeps = 0;
		int32 ResolvedCount = 0;

		for (const TSharedPtr<FIoStoreAssetInfo>& Asset : AllAssets)
		{
			TotalDeps += Asset->HardDependencies.Num() + Asset->SoftDependencies.Num();
		}

		// Resolves Dep.PackageName from PackageIdToAsset, falling back to MetaReader,
		// then to a hex string of the PackageId. Returns true if a real name was found.
		auto ResolveDepName = [this](FAssetDependency& Dep) -> bool
		{
			if (TSharedPtr<FIoStoreAssetInfo>* AssetPtr = PackageIdToAsset.Find(Dep.PackageId))
			{
				if (AssetPtr->IsValid())
				{
					Dep.PackageName = (*AssetPtr)->FileName;
					return true;
				}
			}
			if (MetaReader.IsValid())
			{
				TUtf8StringBuilder<256> FilenameBuilder;
				FUtf8StringView ResolvedContainerName;
				const FIoChunkId PackageChunkId = CreatePackageDataChunkId(Dep.PackageId);
				FUtf8StringView Filename = MetaReader->GetFilename(PackageChunkId, FilenameBuilder, ResolvedContainerName);
				if (!Filename.IsEmpty())
				{
					Dep.PackageName = FString(Filename);
					return true;
				}
			}
			Dep.PackageName = LexToString(Dep.PackageId);
			return false;
		};

		// Resolution is a CPU-bound loop with no I/O. Don't call OnTick here — that callback
		// sleeps 16ms in async mode (or pumps Slate in GUI sync mode); calling it every 100
		// assets adds ~6 minutes of wasted sleep across 2M+ assets. The main thread is already
		// pumping Slate independently via the active timer, so progress text updates suffice.
		// Throttle progress reporting to once per ~25k assets — UI doesn't need 100 updates/sec.
		constexpr int32 ProgressReportInterval = 25000;
		int32 ProcessedAssets = 0;
		for (const TSharedPtr<FIoStoreAssetInfo>& Asset : AllAssets)
		{
			ProcessedAssets++;

			if (ProcessedAssets % ProgressReportInterval == 0)
			{
				float ProgressPercent = TotalDeps > 0 ? (100.0f * ResolvedCount / TotalDeps) : 0.0f;
				if (Callbacks.OnProgressText)
				{
					Callbacks.OnProgressText(FString::Printf(
						TEXT("Loaded %d containers (%d errors)\nResolving names: %d/%d assets (%.1f%% resolved)"),
						TotalTocs, ErrorCount, ProcessedAssets, AllAssets.Num(), ProgressPercent));
				}
			}

			for (FAssetDependency& HardDep : Asset->HardDependencies)
			{
				if (ResolveDepName(HardDep)) { ResolvedCount++; }
			}
			for (FAssetDependency& SoftDep : Asset->SoftDependencies)
			{
				if (ResolveDepName(SoftDep)) { ResolvedCount++; }
			}
		}

		// Reverse-dependency map. Successful resolution count isn't tracked here — these
		// reference the same packages already counted above.
		for (auto& Pair : PackageIdToReferencers)
		{
			for (FAssetDependency& Referencer : Pair.Value)
			{
				ResolveDepName(Referencer);
			}
		}

		float ResolvePercent = TotalDeps > 0 ? (100.0f * ResolvedCount / TotalDeps) : 0.0f;
		UE_LOGF(LogIoStoreDependencyViewer, Display, "Resolved %d out of %d dependency names (%.1f%%)",
			ResolvedCount, TotalDeps, ResolvePercent);

		if (Callbacks.OnStatusMessage)
		{
			Callbacks.OnStatusMessage(FString::Printf(TEXT("Resolved %d out of %d dependency names (%.1f%%)"),
				ResolvedCount, TotalDeps, ResolvePercent));
		}
	}

	// Load on-demand containers
	if (Callbacks.OnProgressText)
	{
		Callbacks.OnProgressText(TEXT("Loading on-demand containers..."));
	}
	if (Callbacks.OnTick) { Callbacks.OnTick(); }

	UE_LOGF(LogIoStoreDependencyViewer, Display, "Loading on-demand containers...");
	LoadOnDemandContainers(DirectoryPath, EncryptionKeys);

	// Roll up transitive (inclusive) dep sizes once, after all assets and their
	// hard-dep links are populated. Cheaper here than recomputing every time
	// the panel/tree/JSON export reads InclusiveSize.
	if (Callbacks.OnProgressText)
	{
		Callbacks.OnProgressText(TEXT("Computing dependency sizes..."));
	}
	if (Callbacks.OnTick) { Callbacks.OnTick(); }
	UE_LOGF(LogIoStoreDependencyViewer, Display, "Computing inclusive dep sizes...");
	ComputeInclusiveSizes();

	if (Callbacks.OnProgressText)
	{
		Callbacks.OnProgressText(FString::Printf(
			TEXT("Complete! Loaded %d total assets."), AllAssets.Num()));
	}
	if (Callbacks.OnTick) { Callbacks.OnTick(); }

	UE_LOGF(LogIoStoreDependencyViewer, Display, "All loading complete");
	if (Callbacks.OnLoadComplete)
	{
		Callbacks.OnLoadComplete();
	}
	UE_LOGF(LogIoStoreDependencyViewer, Display, "Container loading complete");

	// Clear download caches now that loading is complete to free memory
	for (const TSharedPtr<FIoStoreReaderAdapter>& Adapter : IoStoreAdapters)
	{
		if (Adapter.IsValid() && Adapter->GetZenReader())
		{
			Adapter->GetZenReader()->ClearCache();
		}
	}

	return true;
}

// ============================================================================
// LoadOnDemandContainers
// ============================================================================

FIoStoreLoader::EOnDemandTocFormat FIoStoreLoader::DetectOnDemandTocFormat(const FString& TocFilename)
{
	using namespace UE::IoStore::Serialization;

	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	TUniquePtr<IFileHandle> FileHandle(PlatformFile.OpenRead(*TocFilename));
	if (!FileHandle.IsValid())
	{
		return EOnDemandTocFormat::Unknown;
	}

	// FOnDemandTocHeader is shared between V1 and V2 namespaces (V2 uses `using` alias),
	// so reading via the V1 type is safe regardless of which version the file is.
	V1::FOnDemandTocHeader Header;
	if (!FileHandle->Read(reinterpret_cast<uint8*>(&Header), sizeof(Header)))
	{
		return EOnDemandTocFormat::Unknown;
	}

	if (!Header.Signature.IsValid() || !Header.Version.IsValid())
	{
		return EOnDemandTocFormat::Unknown;
	}

	if (Header.Version.Minor == uint16(EOnDemandTocMinorVersion::MemoryMapped))
	{
		return EOnDemandTocFormat::V1_MemoryMapped;
	}
	if (Header.Version.Minor == uint16(EOnDemandTocMinorVersion::Partitions))
	{
		return EOnDemandTocFormat::V2_Partitions;
	}
	return EOnDemandTocFormat::Unknown;
}

template<typename ContainerViewT>
void FIoStoreLoader::ProcessOnDemandContainerView(const ContainerViewT& ContainerView, const FString& DirectoryPath)
{
	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();

	FString ContainerName = FString(ContainerView.Header.ContainerName());
	// Display name carries the source extension so the GUI / JSON / clipboard can
	// tell .uondemandtoc containers apart from .utoc ones with the same base name.
	const FString DisplayContainerName = ContainerName + TEXT(".uondemandtoc");

	if (ContainerView.ChunkIds.Num() != ContainerView.ChunkEntries.Num())
	{
		UE_LOGF(LogIoStoreDependencyViewer, Error, "  Container %ls has mismatched ChunkIds (%d) and ChunkEntries (%d) counts",
			*ContainerName, ContainerView.ChunkIds.Num(), ContainerView.ChunkEntries.Num());
		return;
	}

	// Build the per-container asset list off-lock, then publish in one batch
	// (same rationale as the .utoc path: avoids ChunkCount global-lock round
	// trips per container). MetaReader lookups are read-only on a TSharedPtr
	// that's stable post-load, so safe to call without the lock held.
	const int32 NumChunks = ContainerView.ChunkIds.Num();
	TArray<TSharedPtr<FIoStoreAssetInfo>> LocalAssets;
	LocalAssets.Reserve(NumChunks);

	for (int32 Idx = 0; Idx < NumChunks; ++Idx)
	{
		const FIoChunkId& ChunkId = ContainerView.ChunkIds[Idx];
		const auto& ChunkEntry = ContainerView.ChunkEntries[Idx];

		TSharedPtr<FIoStoreAssetInfo> Asset = MakeShared<FIoStoreAssetInfo>();
		Asset->ChunkId = ChunkId;
		Asset->ContainerName = DisplayContainerName;
		Asset->Size = ChunkEntry.RawSize;
		Asset->CompressedSize = ChunkEntry.EncodedSize;
		Asset->bIsCompressed = (ChunkEntry.RawSize != ChunkEntry.EncodedSize);

		if (MetaReader.IsValid())
		{
			TUtf8StringBuilder<256> FilenameBuilder;
			FUtf8StringView ResolvedContainerName;
			FUtf8StringView Filename = MetaReader->GetFilename(ChunkId, FilenameBuilder, ResolvedContainerName);
			if (!Filename.IsEmpty())
			{
				Asset->FileName = FString(Filename);
			}
		}

		if (Asset->FileName.IsEmpty())
		{
			Asset->FileName = FString::Printf(TEXT("Chunk_%s"), *LexToString(ChunkId));
		}

		LocalAssets.Add(MoveTemp(Asset));
	}

	// TagSets carry container-local tags (e.g. "BR_CORE", "STW") whose Offset/Count
	// slice into TagSetIndices, where each value is a package index into LocalAssets.
	// Resolve once here while we still hold the per-container view; the Tags field
	// flows out through the existing JSON export and search.
	const uint32 NumTagSetIndices = (uint32)ContainerView.TagSetIndices.Num();
	for (const auto& TagSet : ContainerView.TagSets)
	{
		FUtf8StringView TagView = ContainerView.Header.GetString(TagSet.Tag);
		if (TagView.IsEmpty())
		{
			continue;
		}
		// Bounds check before any uint32 add to avoid an Offset+Count wrap producing a
		// false-pass EndIdx <= Num. Data is engine-generated and effectively trusted,
		// but cheap defense against future malformed TOCs.
		if (TagSet.Offset > NumTagSetIndices || TagSet.Count > NumTagSetIndices - TagSet.Offset)
		{
			continue;
		}
		FString TagString(TagView);
		const uint32 EndIdx = TagSet.Offset + TagSet.Count;
		for (uint32 i = TagSet.Offset; i < EndIdx; ++i)
		{
			const uint32 PkgIdx = ContainerView.TagSetIndices[i];
			if (PkgIdx < (uint32)LocalAssets.Num())
			{
				LocalAssets[PkgIdx]->Tags.Add(TagString);
			}
		}
	}

	{
		FScopeLock Lock(&SharedDataLock);
		AllAssets.Reserve(AllAssets.Num() + LocalAssets.Num());
		ChunkIdToAsset.Reserve(ChunkIdToAsset.Num() + LocalAssets.Num());
		for (TSharedPtr<FIoStoreAssetInfo>& Asset : LocalAssets)
		{
			ChunkIdToAsset.Add(Asset->ChunkId, Asset);
			AllAssets.Add(MoveTemp(Asset));
		}
	}

	FIoBuffer ContainerHeaderData;

	if (ContainerView.ContainerHeaderChunk.GetSize() > 0)
	{
		ContainerHeaderData = ContainerView.ContainerHeaderChunk;
	}
	else if (bUsePartialDownloads && !ZenExePath.IsEmpty())
	{
		FString ContainerTocPath = FPaths::Combine(DirectoryPath, ContainerName + TEXT(".utoc"));
		if (PlatformFile.FileExists(*ContainerTocPath))
		{
			UE_LOGF(LogIoStoreDependencyViewer, Display, "    Fetching container header chunk from zen for %ls", *ContainerName);

			FString ContainerPath = FPaths::ChangeExtension(ContainerTocPath, TEXT(""));
			FString TempPartCacheDir = FPaths::Combine(DirectoryPath, TEXT("PartCache"), ContainerName);

			TUniquePtr<FIoStoreReaderZenBuild> TempZenReader = MakeUnique<FIoStoreReaderZenBuild>();
			FIoStatus TempStatus = TempZenReader->Initialize(
				ContainerPath,
				TMap<FGuid, FAES::FAESKey>(),
				ZenExePath,
				OidcExePath,
				CloudNamespace,
				CloudBucket,
				CloudBuildId,
				CloudProxyUrl,
				BaseDownloadDirectory,
				TempPartCacheDir
			);

			if (TempStatus.IsOk())
			{
				FIoChunkId ContainerHeaderChunkId = CreateIoChunkId(ContainerView.Header.ContainerId().Value(), 0, EIoChunkType::ContainerHeader);

				constexpr int32 MaxZenRetries = 3;
				for (int32 Retry = 0; Retry < MaxZenRetries; ++Retry)
				{
					if (Retry > 0)
					{
						UE_LOGF(LogIoStoreDependencyViewer, Warning, "    %ls: Retrying zen container header fetch (attempt %d/%d)",
							*ContainerName, Retry + 1, MaxZenRetries);
						FPlatformProcess::Sleep(1.0f);
					}

					TIoStatusOr<FIoBuffer> HeaderBuffer = TempZenReader->Read(ContainerHeaderChunkId, FIoReadOptions());
					if (HeaderBuffer.IsOk())
					{
						ContainerHeaderData = HeaderBuffer.ConsumeValueOrDie();
						UE_LOGF(LogIoStoreDependencyViewer, Display, "    %ls: Successfully fetched container header via zen (%llu bytes)",
							*ContainerName, ContainerHeaderData.GetSize());
						break;
					}
					else if (Retry == MaxZenRetries - 1)
					{
						UE_LOGF(LogIoStoreDependencyViewer, Error, "    %ls: FAILED to fetch container header via zen after %d attempts: %ls",
							*ContainerName, MaxZenRetries, *HeaderBuffer.Status().ToString());
					}
					else
					{
						UE_LOGF(LogIoStoreDependencyViewer, Warning, "    %ls: Zen fetch attempt %d failed: %ls",
							*ContainerName, Retry + 1, *HeaderBuffer.Status().ToString());
					}
				}
			}
			else
			{
				UE_LOGF(LogIoStoreDependencyViewer, Error, "    %ls: Zen reader initialization FAILED: %ls", *ContainerName, *TempStatus.ToString());
			}
		}
		else
		{
			UE_LOGF(LogIoStoreDependencyViewer, Warning, "    %ls: No .utoc file found at '%ls'. Cannot fetch container header via zen.",
				*ContainerName, *ContainerTocPath);
		}
	}
	else
	{
		UE_LOGF(LogIoStoreDependencyViewer, Warning, "    %ls: No embedded header and partial downloads not configured (bUsePartialDownloads=%d, ZenExePath='%ls'). Container header SKIPPED.",
			*ContainerName, (int32)bUsePartialDownloads, *ZenExePath);
	}

	if (ContainerHeaderData.GetSize() > 0)
	{
		FLargeMemoryReader Ar(
			ContainerHeaderData.GetData(),
			ContainerHeaderData.GetSize());

		FIoContainerHeader ContainerHeader;
		Ar << ContainerHeader;

		if (!Ar.IsError() && !Ar.IsCriticalError() && ContainerHeader.SoftPackageReferencesSerialInfo.Size > 0)
		{
			const int64 Offset64 = ContainerHeader.SoftPackageReferencesSerialInfo.Offset;
			const int64 Size64 = ContainerHeader.SoftPackageReferencesSerialInfo.Size;
			const int64 EndOffset = Offset64 + Size64;
			if (Offset64 >= 0 && Size64 > 0 && EndOffset >= Offset64 && EndOffset <= Ar.TotalSize())
			{
				Ar.Seek(ContainerHeader.SoftPackageReferencesSerialInfo.Offset);
				Ar << ContainerHeader.SoftPackageReferences;

				if (!Ar.IsError() && !Ar.IsCriticalError())
				{
					UE_LOGF(LogIoStoreDependencyViewer, Display, "    Loaded soft package references: %d packages",
						ContainerHeader.SoftPackageReferences.PackageIds.Num());
				}
			}
			else
			{
				UE_LOGF(LogIoStoreDependencyViewer, Warning, "    Invalid soft package reference offset or size");
			}
		}

		if (!Ar.IsError() && !Ar.IsCriticalError())
		{
			UE_LOGF(LogIoStoreDependencyViewer, Display, "    Container header loaded: %d packages",
				ContainerHeader.PackageIds.Num());

			{
				FScopeLock Lock(&SharedDataLock);
				ProcessContainerHeader(ContainerHeader, ContainerName);
			}
		}
		else
		{
			UE_LOGF(LogIoStoreDependencyViewer, Error, "    Failed to deserialize container header for %ls", *ContainerName);
		}
	}
	else
	{
		UE_LOGF(LogIoStoreDependencyViewer, Warning, "    %ls: No container header data available. Dependency data will be missing.", *ContainerName);
	}
}

void FIoStoreLoader::LoadOnDemandTocV1(const FString& TocFile, const FString& DirectoryPath)
{
	using namespace UE::IoStore::Serialization;
	using namespace UE::IoStore::Serialization::V1;

	UE_LOGF(LogIoStoreDependencyViewer, Display, "Loading on-demand TOC (V1/MemoryMapped): %ls", *TocFile);

	TIoStatusOr<FOnDemandTocReader> MaybeReader = FOnDemandTocReader::Read(TocFile);
	if (!MaybeReader.IsOk())
	{
		UE_LOGF(LogIoStoreDependencyViewer, Warning, "Failed to load V1 on-demand TOC %ls: %ls",
			*TocFile, *MaybeReader.Status().ToString());
		return;
	}

	FOnDemandTocReader Reader = MaybeReader.ConsumeValueOrDie();
	UE_LOGF(LogIoStoreDependencyViewer, Display, "V1 on-demand TOC loaded: %d containers", Reader.Containers().Num());

	for (const FOnDemandContainerEntry& ContainerEntry : Reader.Containers())
	{
		FOnDemandTocStorage Storage;
		TIoStatusOr<FOnDemandContainerTocView> MaybeContainerView =
			Reader.ReadContainer(ContainerEntry, Storage, EOnDemandTocReaderOptions::None);

		if (!MaybeContainerView.IsOk())
		{
			UE_LOGF(LogIoStoreDependencyViewer, Warning, "Failed to read V1 container: %ls",
				*MaybeContainerView.Status().ToString());
			continue;
		}

		ProcessOnDemandContainerView(MaybeContainerView.ConsumeValueOrDie(), DirectoryPath);
	}
}

void FIoStoreLoader::LoadOnDemandTocV2(const FString& TocFile, const FString& DirectoryPath)
{
	using namespace UE::IoStore::Serialization;
	using namespace UE::IoStore::Serialization::V2;

	UE_LOGF(LogIoStoreDependencyViewer, Display, "Loading on-demand TOC (V2/Partitions): %ls", *TocFile);

	TIoStatusOr<FOnDemandTocReader> MaybeReader = FOnDemandTocReader::Read(TocFile);
	if (!MaybeReader.IsOk())
	{
		UE_LOGF(LogIoStoreDependencyViewer, Warning, "Failed to load V2 on-demand TOC %ls: %ls",
			*TocFile, *MaybeReader.Status().ToString());
		return;
	}

	FOnDemandTocReader Reader = MaybeReader.ConsumeValueOrDie();
	UE_LOGF(LogIoStoreDependencyViewer, Display, "V2 on-demand TOC loaded: %d containers", Reader.Containers().Num());

	for (const FOnDemandContainerEntry& ContainerEntry : Reader.Containers())
	{
		FOnDemandTocStorage Storage;
		TIoStatusOr<FOnDemandContainerTocView> MaybeContainerView =
			Reader.ReadContainer(ContainerEntry, Storage, EOnDemandTocReaderOptions::None);

		if (!MaybeContainerView.IsOk())
		{
			UE_LOGF(LogIoStoreDependencyViewer, Warning, "Failed to read V2 container: %ls",
				*MaybeContainerView.Status().ToString());
			continue;
		}

		ProcessOnDemandContainerView(MaybeContainerView.ConsumeValueOrDie(), DirectoryPath);
	}
}

bool FIoStoreLoader::LoadOnDemandContainers(const FString& DirectoryPath, const TMap<FGuid, FAES::FAESKey>& EncryptionKeys)
{
	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();

	TArray<FString> OnDemandTocFiles;
	PlatformFile.FindFilesRecursively(OnDemandTocFiles, *DirectoryPath, TEXT(".uondemandtoc"));

	if (OnDemandTocFiles.Num() == 0)
	{
		UE_LOGF(LogIoStoreDependencyViewer, Display, "No .uondemandtoc files found");
		return false;
	}

	UE_LOGF(LogIoStoreDependencyViewer, Display, "Found %d .uondemandtoc files", OnDemandTocFiles.Num());

	TArray<UE::Tasks::FTask> OnDemandTasks;

	for (const FString& TocFile : OnDemandTocFiles)
	{
		UE::Tasks::FTask Task = UE::Tasks::Launch(TEXT("LoadOnDemandTOC"), [this, TocFile, DirectoryPath]()
		{
			const EOnDemandTocFormat Format = DetectOnDemandTocFormat(TocFile);
			switch (Format)
			{
			case EOnDemandTocFormat::V1_MemoryMapped:
				LoadOnDemandTocV1(TocFile, DirectoryPath);
				break;
			case EOnDemandTocFormat::V2_Partitions:
				LoadOnDemandTocV2(TocFile, DirectoryPath);
				break;
			default:
				UE_LOGF(LogIoStoreDependencyViewer, Warning,
					"Skipping on-demand TOC %ls: unsupported or unrecognized format (header signature/version invalid).",
					*TocFile);
				break;
			}
		});

		OnDemandTasks.Add(Task);
	}

	if (OnDemandTasks.Num() > 0)
	{
		UE_LOGF(LogIoStoreDependencyViewer, Display, "Waiting for %d on-demand TOCs to load in parallel...", OnDemandTasks.Num());
		UE::Tasks::Wait(OnDemandTasks);
		UE_LOGF(LogIoStoreDependencyViewer, Display, "All on-demand TOCs loaded");
	}

	return true;
}

// ============================================================================
// Synchronous API
// ============================================================================

bool FIoStoreLoader::LoadFromDirectorySync(const FString& DirectoryPath, const FLoadingProgressCallbacks& Callbacks)
{
	if (!FPaths::DirectoryExists(DirectoryPath))
	{
		UE_LOGF(LogIoStoreDependencyViewer, Error, "Directory does not exist: %ls", *DirectoryPath);
		return false;
	}

	UE_LOGF(LogIoStoreDependencyViewer, Display, "Loading IoStore containers from: %ls", *DirectoryPath);

	// Load .umeta files first for filename resolution
	LoadMetaData(DirectoryPath);

	LoadAllContainersWithProgress(DirectoryPath, Callbacks);

	UE_LOGF(LogIoStoreDependencyViewer, Display, "Loaded %d total assets/chunks", AllAssets.Num());

	LoadedBuildSource = FString::Printf(TEXT("Local: %s"), *DirectoryPath);

	return AllAssets.Num() > 0;
}

bool FIoStoreLoader::LoadCloudBuildSync(const IoStoreConfig::FCloudBuildConfig& Config, const FLoadingProgressCallbacks& Callbacks)
{
	UE_LOGF(LogIoStoreDependencyViewer, Display, "Loading cloud build: %ls/%ls/%ls from %ls",
		*Config.Namespace, *Config.BucketId, *Config.BuildId, *Config.DownloadDirectory);

	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	TArray<FString> UtocFiles;
	PlatformFile.FindFilesRecursively(UtocFiles, *Config.DownloadDirectory, TEXT(".utoc"));

	if (UtocFiles.Num() == 0)
	{
		UE_LOGF(LogIoStoreDependencyViewer, Error, "No .utoc files found in directory: %ls", *Config.DownloadDirectory);
		if (Callbacks.OnError)
		{
			Callbacks.OnError(TEXT("Load"), TEXT("No .utoc files found in cloud build directory"));
		}
		return false;
	}

	// Load encryption keys for encrypted builds
	IoStoreConfig::LoadCryptoKeysForBuild(Config);

	if (Config.bPartialDownload)
	{
		UE_LOGF(LogIoStoreDependencyViewer, Display, "Loading partial download: %ls/%ls/%ls",
			*Config.Namespace, *Config.BucketId, *Config.BuildId);

		IoStoreConfig::CleanupPartCache(Config.DownloadDirectory);

		FString LocalZenExePath;
		FString LocalOidcExePath;
		IoStoreConfig::FindZenExePath(LocalZenExePath);
		if (!IoStoreConfig::ValidateZenExe(LocalZenExePath, true))
		{
			return false;
		}
		IoStoreConfig::FindOidcTokenExePath(LocalOidcExePath, LocalZenExePath);
		IoStoreConfig::ValidateOidcTokenExe(LocalOidcExePath, true);

		ZenExePath = LocalZenExePath;
		OidcExePath = LocalOidcExePath;
		CloudNamespace = Config.Namespace;
		CloudBucket = Config.BucketId;
		CloudBuildId = Config.BuildId;
		CloudProxyUrl = Config.Host;
		BaseDownloadDirectory = Config.DownloadDirectory;
		bUsePartialDownloads = true;
	}
	else
	{
		UE_LOGF(LogIoStoreDependencyViewer, Display, "Loading full download: %ls/%ls/%ls",
			*Config.Namespace, *Config.BucketId, *Config.BuildId);
	}

	if (LoadFromDirectorySync(Config.DownloadDirectory, Callbacks))
	{
		LoadedBuildSource = FString::Printf(TEXT("Cloud: %s/%s/%s"), *Config.Namespace, *Config.BucketId, *Config.BuildId);
		return true;
	}

	LoadedBuildSource.Empty();
	return false;
}

// ============================================================================
// JSON export helpers (file-scope statics)
// ============================================================================

static TSharedPtr<FJsonObject> BuildAssetJsonObject(const FIoStoreAssetInfo& Asset)
{
	TSharedPtr<FJsonObject> AssetObj = MakeShared<FJsonObject>();
	AssetObj->SetStringField(TEXT("chunkId"), LexToString(Asset.ChunkId));
	AssetObj->SetStringField(TEXT("packageId"), LexToString(Asset.PackageId));
	AssetObj->SetStringField(TEXT("fileName"), Asset.FileName);
	AssetObj->SetStringField(TEXT("packageName"), Asset.PackageName);
	AssetObj->SetStringField(TEXT("containerName"), Asset.ContainerName);
	AssetObj->SetNumberField(TEXT("size"), static_cast<double>(Asset.Size));
	AssetObj->SetNumberField(TEXT("compressedSize"), static_cast<double>(Asset.CompressedSize));
	// Inclusive = this asset + every asset reachable via hard deps (unique).
	// Exclusive size is the existing "size"/"compressedSize" fields above.
	AssetObj->SetNumberField(TEXT("inclusiveSize"), static_cast<double>(Asset.InclusiveSize));
	AssetObj->SetNumberField(TEXT("inclusiveCompressedSize"), static_cast<double>(Asset.InclusiveCompressedSize));
	AssetObj->SetBoolField(TEXT("isCompressed"), Asset.bIsCompressed);
	AssetObj->SetNumberField(TEXT("hardDepCount"), Asset.HardDependencies.Num());
	AssetObj->SetNumberField(TEXT("softDepCount"), Asset.SoftDependencies.Num());

	TArray<TSharedPtr<FJsonValue>> TagArray;
	for (const FString& AssetTag : Asset.Tags)
	{
		TagArray.Add(MakeShared<FJsonValueString>(AssetTag));
	}
	AssetObj->SetArrayField(TEXT("tags"), TagArray);

	return AssetObj;
}

static TSharedPtr<FJsonObject> BuildDependencyJsonObject(
	const FIoStoreAssetInfo& Asset,
	const TMap<FPackageId, TSharedPtr<FIoStoreAssetInfo>>& PackageIdToAsset)
{
	TSharedPtr<FJsonObject> DepObj = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> HardDeps;
	TArray<TSharedPtr<FJsonValue>> SoftDeps;

	for (const FAssetDependency& Dep : Asset.HardDependencies)
	{
		const TSharedPtr<FIoStoreAssetInfo>* DepAsset = PackageIdToAsset.Find(Dep.PackageId);
		if (DepAsset && DepAsset->IsValid())
		{
			HardDeps.Add(MakeShared<FJsonValueString>(LexToString((*DepAsset)->ChunkId)));
		}
	}

	for (const FAssetDependency& Dep : Asset.SoftDependencies)
	{
		const TSharedPtr<FIoStoreAssetInfo>* DepAsset = PackageIdToAsset.Find(Dep.PackageId);
		if (DepAsset && DepAsset->IsValid())
		{
			SoftDeps.Add(MakeShared<FJsonValueString>(LexToString((*DepAsset)->ChunkId)));
		}
	}

	DepObj->SetArrayField(TEXT("hard"), HardDeps);
	DepObj->SetArrayField(TEXT("soft"), SoftDeps);
	return DepObj;
}

// ============================================================================
// ExportAssetsToJsonSync
// ============================================================================

bool FIoStoreLoader::ExportAssetsToJsonSync(const FString& OutputPath)
{
	FScopeLock Lock(&SharedDataLock);

	if (AllAssets.Num() == 0)
	{
		UE_LOGF(LogIoStoreDependencyViewer, Warning, "No assets loaded for export");
		return false;
	}

	TArray<TSharedPtr<FJsonValue>> AssetArray;
	for (const TSharedPtr<FIoStoreAssetInfo>& Asset : AllAssets)
	{
		if (!Asset.IsValid())
			continue;

		AssetArray.Add(MakeShared<FJsonValueObject>(BuildAssetJsonObject(*Asset)));
	}

	TSharedPtr<FJsonObject> RootObj = MakeShared<FJsonObject>();
	RootObj->SetArrayField(TEXT("assets"), AssetArray);

	TUniquePtr<FArchive> FileArchive(IFileManager::Get().CreateFileWriter(*OutputPath));
	if (!FileArchive)
	{
		UE_LOGF(LogIoStoreDependencyViewer, Error, "Failed to create file for writing: %ls", *OutputPath);
		return false;
	}

	TSharedRef<TJsonWriter<UTF8CHAR>> Writer = TJsonWriterFactory<UTF8CHAR>::Create(FileArchive.Get());
	FJsonSerializer::Serialize(RootObj.ToSharedRef(), Writer);
	Writer->Close();
	FileArchive->Close();

	if (FileArchive->IsError())
	{
		UE_LOGF(LogIoStoreDependencyViewer, Error, "Failed to write assets JSON (I/O error): %ls", *OutputPath);
		return false;
	}

	UE_LOGF(LogIoStoreDependencyViewer, Display, "Exported %d assets to: %ls", AllAssets.Num(), *OutputPath);
	return true;
}

// ============================================================================
// ExportDepsToJsonSync
// ============================================================================

bool FIoStoreLoader::ExportDepsToJsonSync(const FString& OutputPath, const FString& RootPackage, int32 Depth)
{
	FScopeLock Lock(&SharedDataLock);

	if (AllAssets.Num() == 0)
	{
		UE_LOGF(LogIoStoreDependencyViewer, Warning, "No assets loaded for export");
		return false;
	}

	TSharedPtr<FJsonObject> RootObj = MakeShared<FJsonObject>();
	TSharedPtr<FJsonObject> AssetsMap = MakeShared<FJsonObject>();
	TSharedPtr<FJsonObject> DepsMap = MakeShared<FJsonObject>();

	if (RootPackage.IsEmpty())
	{
		// Iterate AllAssets so deps.json mirrors assets.json coverage. Chunks without
		// package data (failed/empty container header) get empty hard/soft dep arrays.
		for (const TSharedPtr<FIoStoreAssetInfo>& Asset : AllAssets)
		{
			if (!Asset.IsValid())
				continue;

			AssetsMap->SetObjectField(LexToString(Asset->ChunkId), BuildAssetJsonObject(*Asset));
			DepsMap->SetObjectField(LexToString(Asset->ChunkId), BuildDependencyJsonObject(*Asset, PackageIdToAsset));
		}

		RootObj->SetObjectField(TEXT("assets"), AssetsMap);
		RootObj->SetObjectField(TEXT("dependencies"), DepsMap);
	}
	else
	{
		TSharedPtr<FIoStoreAssetInfo> RootAsset = nullptr;

		for (const TSharedPtr<FIoStoreAssetInfo>& Asset : AllAssets)
		{
			if (Asset.IsValid() && Asset->PackageName == RootPackage)
			{
				RootAsset = Asset;
				break;
			}
		}

		if (!RootAsset.IsValid())
		{
			UE_LOGF(LogIoStoreDependencyViewer, Warning, "Root asset not found: %ls", *RootPackage);
			return false;
		}

		TSet<FIoChunkId> VisitedChunks;
		TMap<FIoChunkId, int32> ChunkDepths;
		TQueue<FIoChunkId> Queue;

		Queue.Enqueue(RootAsset->ChunkId);
		ChunkDepths.Add(RootAsset->ChunkId, 0);

		while (!Queue.IsEmpty())
		{
			FIoChunkId CurrentChunkId;
			Queue.Dequeue(CurrentChunkId);

			if (VisitedChunks.Contains(CurrentChunkId))
				continue;

			VisitedChunks.Add(CurrentChunkId);

			const TSharedPtr<FIoStoreAssetInfo>* AssetPtr = ChunkIdToAsset.Find(CurrentChunkId);
			if (!AssetPtr || !AssetPtr->IsValid())
				continue;

			const TSharedPtr<FIoStoreAssetInfo>& Asset = *AssetPtr;
			int32 CurrentDepth = ChunkDepths[CurrentChunkId];

			AssetsMap->SetObjectField(LexToString(CurrentChunkId), BuildAssetJsonObject(*Asset));

			if (Depth == -1 || CurrentDepth < Depth)
			{
				for (const FAssetDependency& Dep : Asset->HardDependencies)
				{
					const TSharedPtr<FIoStoreAssetInfo>* DepAssetPtr = PackageIdToAsset.Find(Dep.PackageId);
					if (DepAssetPtr && DepAssetPtr->IsValid())
					{
						FIoChunkId DepChunkId = (*DepAssetPtr)->ChunkId;
						if (!VisitedChunks.Contains(DepChunkId) && !ChunkDepths.Contains(DepChunkId))
						{
							Queue.Enqueue(DepChunkId);
							ChunkDepths.Add(DepChunkId, CurrentDepth + 1);
						}
					}
				}

				for (const FAssetDependency& Dep : Asset->SoftDependencies)
				{
					const TSharedPtr<FIoStoreAssetInfo>* DepAssetPtr = PackageIdToAsset.Find(Dep.PackageId);
					if (DepAssetPtr && DepAssetPtr->IsValid())
					{
						FIoChunkId DepChunkId = (*DepAssetPtr)->ChunkId;
						if (!VisitedChunks.Contains(DepChunkId) && !ChunkDepths.Contains(DepChunkId))
						{
							Queue.Enqueue(DepChunkId);
							ChunkDepths.Add(DepChunkId, CurrentDepth + 1);
						}
					}
				}
			}
		}

		TSet<FIoChunkId> TreeVisited;
		TFunction<TSharedPtr<FJsonObject>(FIoChunkId, int32)> BuildTree = [&](FIoChunkId ChunkId, int32 CurrentDepth) -> TSharedPtr<FJsonObject>
		{
			TSharedPtr<FJsonObject> TreeNode = MakeShared<FJsonObject>();
			TreeNode->SetStringField(TEXT("chunkId"), LexToString(ChunkId));

			if (TreeVisited.Contains(ChunkId))
			{
				TreeNode->SetArrayField(TEXT("hardDeps"), TArray<TSharedPtr<FJsonValue>>());
				TreeNode->SetArrayField(TEXT("softDeps"), TArray<TSharedPtr<FJsonValue>>());
				return TreeNode;
			}
			TreeVisited.Add(ChunkId);

			TArray<TSharedPtr<FJsonValue>> HardDepsArray;
			TArray<TSharedPtr<FJsonValue>> SoftDepsArray;

			const TSharedPtr<FIoStoreAssetInfo>* AssetPtr = ChunkIdToAsset.Find(ChunkId);
			if (AssetPtr && AssetPtr->IsValid())
			{
				const TSharedPtr<FIoStoreAssetInfo>& Asset = *AssetPtr;

				if (Depth == -1 || CurrentDepth < Depth)
				{
					for (const FAssetDependency& Dep : Asset->HardDependencies)
					{
						const TSharedPtr<FIoStoreAssetInfo>* DepAssetPtr = PackageIdToAsset.Find(Dep.PackageId);
						if (DepAssetPtr && DepAssetPtr->IsValid() && VisitedChunks.Contains((*DepAssetPtr)->ChunkId))
						{
							HardDepsArray.Add(MakeShared<FJsonValueObject>(BuildTree((*DepAssetPtr)->ChunkId, CurrentDepth + 1)));
						}
					}

					for (const FAssetDependency& Dep : Asset->SoftDependencies)
					{
						const TSharedPtr<FIoStoreAssetInfo>* DepAssetPtr = PackageIdToAsset.Find(Dep.PackageId);
						if (DepAssetPtr && DepAssetPtr->IsValid() && VisitedChunks.Contains((*DepAssetPtr)->ChunkId))
						{
							SoftDepsArray.Add(MakeShared<FJsonValueObject>(BuildTree((*DepAssetPtr)->ChunkId, CurrentDepth + 1)));
						}
					}
				}
			}

			TreeNode->SetArrayField(TEXT("hardDeps"), HardDepsArray);
			TreeNode->SetArrayField(TEXT("softDeps"), SoftDepsArray);
			return TreeNode;
		};

		RootObj->SetStringField(TEXT("root"), LexToString(RootAsset->ChunkId));
		RootObj->SetObjectField(TEXT("dependencyTree"), BuildTree(RootAsset->ChunkId, 0));
		RootObj->SetObjectField(TEXT("assets"), AssetsMap);
	}

	TUniquePtr<FArchive> FileArchive(IFileManager::Get().CreateFileWriter(*OutputPath));
	if (!FileArchive)
	{
		UE_LOGF(LogIoStoreDependencyViewer, Error, "Failed to create file for writing: %ls", *OutputPath);
		return false;
	}

	TSharedRef<TJsonWriter<UTF8CHAR>> Writer = TJsonWriterFactory<UTF8CHAR>::Create(FileArchive.Get());
	FJsonSerializer::Serialize(RootObj.ToSharedRef(), Writer);
	Writer->Close();
	FileArchive->Close();

	if (FileArchive->IsError())
	{
		UE_LOGF(LogIoStoreDependencyViewer, Error, "Failed to write dependencies JSON (I/O error): %ls", *OutputPath);
		return false;
	}

	UE_LOGF(LogIoStoreDependencyViewer, Display, "Exported dependencies to: %ls", *OutputPath);
	return true;
}

// ============================================================================
// Asynchronous API
// ============================================================================

bool FIoStoreLoader::BeginLoadFromDirectory(const FString& DirectoryPath)
{
	if (IsOperationInProgress())
	{
		UE_LOGF(LogIoStoreDependencyViewer, Warning, "Cannot start new load while another operation is in progress");
		return false;
	}

	if (!FPaths::DirectoryExists(DirectoryPath))
	{
		UE_LOGF(LogIoStoreDependencyViewer, Error, "Directory does not exist: %ls", *DirectoryPath);
		return false;
	}

	State = ELoaderState::Loading;
	ActiveProgress = MakeShared<FAsyncOperationProgress>();

	FLoadingProgressCallbacks Callbacks = MakeAsyncProgressCallbacks();

	// Load .umeta on main thread before kicking off background work, so metadata is ready
	LoadMetaData(DirectoryPath);

	TSharedPtr<FAsyncOperationProgress> Progress = ActiveProgress;
	TSharedRef<FIoStoreLoader> Self = AsShared();
	FString DirPath = DirectoryPath;

	ActiveBackgroundTask = UE::Tasks::Launch(TEXT("AsyncContainerLoad"), [Self, DirPath, Progress, Callbacks]()
	{
		Self->LoadAllContainersWithProgress(DirPath, Callbacks);
		int32 AssetCount = 0;
		{
			FScopeLock Lock(&Self->SharedDataLock);
			Self->LoadedBuildSource = FString::Printf(TEXT("Local: %s"), *DirPath);
			AssetCount = Self->AllAssets.Num();
		}
		Progress->bSuccess.store(AssetCount > 0);
		Progress->bComplete.store(true);
	});

	return true;
}

bool FIoStoreLoader::BeginLoadCloudBuild(const IoStoreConfig::FCloudBuildConfig& Config)
{
	if (IsOperationInProgress())
	{
		UE_LOGF(LogIoStoreDependencyViewer, Warning, "Cannot start new load while another operation is in progress");
		return false;
	}

	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	TArray<FString> UtocFiles;
	PlatformFile.FindFilesRecursively(UtocFiles, *Config.DownloadDirectory, TEXT(".utoc"));

	if (UtocFiles.Num() == 0)
	{
		UE_LOGF(LogIoStoreDependencyViewer, Error, "No .utoc files found in directory: %ls", *Config.DownloadDirectory);
		return false;
	}

	// Load encryption keys for encrypted builds
	IoStoreConfig::LoadCryptoKeysForBuild(Config);

	if (Config.bPartialDownload)
	{
		UE_LOGF(LogIoStoreDependencyViewer, Display, "Loading partial download: %ls/%ls/%ls",
			*Config.Namespace, *Config.BucketId, *Config.BuildId);

		IoStoreConfig::CleanupPartCache(Config.DownloadDirectory);

		FString LocalZenExePath;
		FString LocalOidcExePath;
		IoStoreConfig::FindZenExePath(LocalZenExePath);
		if (!IoStoreConfig::ValidateZenExe(LocalZenExePath, true))
		{
			return false;
		}
		IoStoreConfig::FindOidcTokenExePath(LocalOidcExePath, LocalZenExePath);
		IoStoreConfig::ValidateOidcTokenExe(LocalOidcExePath, true);

		ZenExePath = LocalZenExePath;
		OidcExePath = LocalOidcExePath;
		CloudNamespace = Config.Namespace;
		CloudBucket = Config.BucketId;
		CloudBuildId = Config.BuildId;
		CloudProxyUrl = Config.Host;
		BaseDownloadDirectory = Config.DownloadDirectory;
		bUsePartialDownloads = true;
	}
	else
	{
		UE_LOGF(LogIoStoreDependencyViewer, Display, "Loading full download: %ls/%ls/%ls",
			*Config.Namespace, *Config.BucketId, *Config.BuildId);
	}

	State = ELoaderState::Loading;
	ActiveProgress = MakeShared<FAsyncOperationProgress>();

	FLoadingProgressCallbacks Callbacks = MakeAsyncProgressCallbacks();

	// Load .umeta on main thread before kicking off background work
	LoadMetaData(Config.DownloadDirectory);

	TSharedPtr<FAsyncOperationProgress> Progress = ActiveProgress;
	TSharedRef<FIoStoreLoader> Self = AsShared();
	FString DirPath = Config.DownloadDirectory;
	FString BuildSrc = FString::Printf(TEXT("Cloud: %s/%s/%s"), *Config.Namespace, *Config.BucketId, *Config.BuildId);

	ActiveBackgroundTask = UE::Tasks::Launch(TEXT("AsyncCloudLoad"), [Self, DirPath, Progress, Callbacks, BuildSrc]()
	{
		Self->LoadAllContainersWithProgress(DirPath, Callbacks);
		int32 AssetCount = 0;
		{
			FScopeLock Lock(&Self->SharedDataLock);
			Self->LoadedBuildSource = BuildSrc;
			AssetCount = Self->AllAssets.Num();
		}
		Progress->bSuccess.store(AssetCount > 0);
		Progress->bComplete.store(true);
	});

	return true;
}

bool FIoStoreLoader::BeginExportAssetsToJson(const FString& OutputPath)
{
	if (IsOperationInProgress())
	{
		UE_LOGF(LogIoStoreDependencyViewer, Warning, "Cannot export while another operation is in progress");
		return false;
	}

	// Snapshot assets under lock
	TArray<TSharedPtr<FJsonValue>> AssetArray;
	int32 AssetCount = 0;
	{
		FScopeLock Lock(&SharedDataLock);
		if (AllAssets.Num() == 0)
		{
			UE_LOGF(LogIoStoreDependencyViewer, Warning, "No assets loaded for export");
			return false;
		}
		AssetArray.Reserve(AllAssets.Num());
		for (const TSharedPtr<FIoStoreAssetInfo>& Asset : AllAssets)
		{
			if (Asset.IsValid())
			{
				AssetArray.Add(MakeShared<FJsonValueObject>(BuildAssetJsonObject(*Asset)));
			}
		}
		AssetCount = AssetArray.Num();
	}

	State = ELoaderState::Exporting;
	ActiveProgress = MakeShared<FAsyncOperationProgress>();

	TSharedPtr<FAsyncOperationProgress> Progress = ActiveProgress;
	TSharedRef<FIoStoreLoader> Self = AsShared();

	ActiveBackgroundTask = UE::Tasks::Launch(TEXT("AsyncExportAssets"),
		[Self, AssetArray = MoveTemp(AssetArray), OutputPath, Progress, AssetCount]()
	{
		TSharedPtr<FJsonObject> RootObj = MakeShared<FJsonObject>();
		RootObj->SetArrayField(TEXT("assets"), AssetArray);

		TUniquePtr<FArchive> FileArchive(IFileManager::Get().CreateFileWriter(*OutputPath));
		if (FileArchive)
		{
			TSharedRef<TJsonWriter<UTF8CHAR>> Writer = TJsonWriterFactory<UTF8CHAR>::Create(FileArchive.Get());
			FJsonSerializer::Serialize(RootObj.ToSharedRef(), Writer);
			Writer->Close();
			FileArchive->Close();
			Progress->bSuccess.store(!FileArchive->IsError());
		}
		else
		{
			Progress->bSuccess.store(false);
		}

		UE_LOGF(LogIoStoreDependencyViewer, Display, "Async export complete: %d assets to %ls", AssetCount, *OutputPath);
		Progress->bComplete.store(true);
	});

	return true;
}

bool FIoStoreLoader::BeginExportDepsToJson(const FString& OutputPath, const FString& RootPackage, int32 Depth)
{
	if (IsOperationInProgress())
	{
		UE_LOGF(LogIoStoreDependencyViewer, Warning, "Cannot export while another operation is in progress");
		return false;
	}

	// Build the full JSON tree under lock (the CPU-intensive part), then release and do file I/O on background thread.
	TSharedPtr<FJsonObject> RootObj = MakeShared<FJsonObject>();
	{
		FScopeLock Lock(&SharedDataLock);

		if (AllAssets.Num() == 0)
		{
			UE_LOGF(LogIoStoreDependencyViewer, Warning, "No assets loaded for export (async deps): AllAssets=0, State=%d",
				(int)State);
			return false;
		}

		TSharedPtr<FJsonObject> AssetsMap = MakeShared<FJsonObject>();
		TSharedPtr<FJsonObject> DepsMap = MakeShared<FJsonObject>();

		if (RootPackage.IsEmpty())
		{
			// Iterate AllAssets so deps.json mirrors assets.json coverage. Chunks without
			// package data (failed/empty container header) get empty hard/soft dep arrays.
			for (const TSharedPtr<FIoStoreAssetInfo>& Asset : AllAssets)
			{
				if (!Asset.IsValid()) continue;
				AssetsMap->SetObjectField(LexToString(Asset->ChunkId), BuildAssetJsonObject(*Asset));
				DepsMap->SetObjectField(LexToString(Asset->ChunkId), BuildDependencyJsonObject(*Asset, PackageIdToAsset));
			}
			RootObj->SetObjectField(TEXT("assets"), AssetsMap);
			RootObj->SetObjectField(TEXT("dependencies"), DepsMap);
		}
		else
		{
			TSharedPtr<FIoStoreAssetInfo> RootAsset = nullptr;
			for (const TSharedPtr<FIoStoreAssetInfo>& Asset : AllAssets)
			{
				if (Asset.IsValid() && Asset->PackageName == RootPackage)
				{
					RootAsset = Asset;
					break;
				}
			}

			if (!RootAsset.IsValid())
			{
				UE_LOGF(LogIoStoreDependencyViewer, Warning, "Root asset not found: %ls", *RootPackage);
				return false;
			}

			TSet<FIoChunkId> VisitedChunks;
			TMap<FIoChunkId, int32> ChunkDepths;
			TQueue<FIoChunkId> Queue;
			Queue.Enqueue(RootAsset->ChunkId);
			ChunkDepths.Add(RootAsset->ChunkId, 0);

			while (!Queue.IsEmpty())
			{
				FIoChunkId CurrentChunkId;
				Queue.Dequeue(CurrentChunkId);
				if (VisitedChunks.Contains(CurrentChunkId)) continue;
				VisitedChunks.Add(CurrentChunkId);

				const TSharedPtr<FIoStoreAssetInfo>* AssetPtr = ChunkIdToAsset.Find(CurrentChunkId);
				if (!AssetPtr || !AssetPtr->IsValid()) continue;
				const TSharedPtr<FIoStoreAssetInfo>& Asset = *AssetPtr;
				int32 CurrentDepth = ChunkDepths[CurrentChunkId];

				AssetsMap->SetObjectField(LexToString(CurrentChunkId), BuildAssetJsonObject(*Asset));

				if (Depth == -1 || CurrentDepth < Depth)
				{
					for (const FAssetDependency& Dep : Asset->HardDependencies)
					{
						const TSharedPtr<FIoStoreAssetInfo>* DepAssetPtr = PackageIdToAsset.Find(Dep.PackageId);
						if (DepAssetPtr && DepAssetPtr->IsValid())
						{
							FIoChunkId DepChunkId = (*DepAssetPtr)->ChunkId;
							if (!VisitedChunks.Contains(DepChunkId) && !ChunkDepths.Contains(DepChunkId))
							{
								Queue.Enqueue(DepChunkId);
								ChunkDepths.Add(DepChunkId, CurrentDepth + 1);
							}
						}
					}
					for (const FAssetDependency& Dep : Asset->SoftDependencies)
					{
						const TSharedPtr<FIoStoreAssetInfo>* DepAssetPtr = PackageIdToAsset.Find(Dep.PackageId);
						if (DepAssetPtr && DepAssetPtr->IsValid())
						{
							FIoChunkId DepChunkId = (*DepAssetPtr)->ChunkId;
							if (!VisitedChunks.Contains(DepChunkId) && !ChunkDepths.Contains(DepChunkId))
							{
								Queue.Enqueue(DepChunkId);
								ChunkDepths.Add(DepChunkId, CurrentDepth + 1);
							}
						}
					}
				}
			}

			TSet<FIoChunkId> TreeVisited;
			TFunction<TSharedPtr<FJsonObject>(FIoChunkId, int32)> BuildTree = [&](FIoChunkId ChunkId, int32 CurrentDepth) -> TSharedPtr<FJsonObject>
			{
				TSharedPtr<FJsonObject> TreeNode = MakeShared<FJsonObject>();
				TreeNode->SetStringField(TEXT("chunkId"), LexToString(ChunkId));
				if (TreeVisited.Contains(ChunkId))
				{
					TreeNode->SetArrayField(TEXT("hardDeps"), TArray<TSharedPtr<FJsonValue>>());
					TreeNode->SetArrayField(TEXT("softDeps"), TArray<TSharedPtr<FJsonValue>>());
					return TreeNode;
				}
				TreeVisited.Add(ChunkId);

				TArray<TSharedPtr<FJsonValue>> HardDepsArray, SoftDepsArray;
				const TSharedPtr<FIoStoreAssetInfo>* AssetPtr = ChunkIdToAsset.Find(ChunkId);
				if (AssetPtr && AssetPtr->IsValid())
				{
					const TSharedPtr<FIoStoreAssetInfo>& Asset = *AssetPtr;
					if (Depth == -1 || CurrentDepth < Depth)
					{
						for (const FAssetDependency& Dep : Asset->HardDependencies)
						{
							const TSharedPtr<FIoStoreAssetInfo>* DepAssetPtr = PackageIdToAsset.Find(Dep.PackageId);
							if (DepAssetPtr && DepAssetPtr->IsValid() && VisitedChunks.Contains((*DepAssetPtr)->ChunkId))
								HardDepsArray.Add(MakeShared<FJsonValueObject>(BuildTree((*DepAssetPtr)->ChunkId, CurrentDepth + 1)));
						}
						for (const FAssetDependency& Dep : Asset->SoftDependencies)
						{
							const TSharedPtr<FIoStoreAssetInfo>* DepAssetPtr = PackageIdToAsset.Find(Dep.PackageId);
							if (DepAssetPtr && DepAssetPtr->IsValid() && VisitedChunks.Contains((*DepAssetPtr)->ChunkId))
								SoftDepsArray.Add(MakeShared<FJsonValueObject>(BuildTree((*DepAssetPtr)->ChunkId, CurrentDepth + 1)));
						}
					}
				}
				TreeNode->SetArrayField(TEXT("hardDeps"), HardDepsArray);
				TreeNode->SetArrayField(TEXT("softDeps"), SoftDepsArray);
				return TreeNode;
			};

			RootObj->SetStringField(TEXT("root"), LexToString(RootAsset->ChunkId));
			RootObj->SetObjectField(TEXT("dependencyTree"), BuildTree(RootAsset->ChunkId, 0));
			RootObj->SetObjectField(TEXT("assets"), AssetsMap);
		}
	}
	// Lock released — file I/O happens on background thread

	State = ELoaderState::Exporting;
	ActiveProgress = MakeShared<FAsyncOperationProgress>();

	TSharedPtr<FAsyncOperationProgress> Progress = ActiveProgress;
	TSharedRef<FIoStoreLoader> Self = AsShared();

	ActiveBackgroundTask = UE::Tasks::Launch(TEXT("AsyncExportDeps"),
		[Self, RootObj, OutputPath, Progress]()
	{
		TUniquePtr<FArchive> FileArchive(IFileManager::Get().CreateFileWriter(*OutputPath));
		if (FileArchive)
		{
			TSharedRef<TJsonWriter<UTF8CHAR>> Writer = TJsonWriterFactory<UTF8CHAR>::Create(FileArchive.Get());
			FJsonSerializer::Serialize(RootObj.ToSharedRef(), Writer);
			Writer->Close();
			FileArchive->Close();
			Progress->bSuccess.store(!FileArchive->IsError());
		}
		else
		{
			Progress->bSuccess.store(false);
		}

		UE_LOGF(LogIoStoreDependencyViewer, Display, "Async dependency export complete: %ls", *OutputPath);
		Progress->bComplete.store(true);
	});

	return true;
}
