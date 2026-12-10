// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Cache/UnrealCanvasConvertCommandlet.h"

#include "Algo/StableSort.h"
#include "AssetCompilingManager.h"
#include "Async/Async.h"
#include "Async/TaskGraphInterfaces.h"
#include "Cache/UnrealCanvasAssetConversionCache.h"
#include "Cache/UnrealCanvasConverterProcess.h"
#include "Containers/Ticker.h"
#include "DerivedDataCacheInterface.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "PackageTools.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UnrealCanvasConvertCommandlet)

namespace UE::UnrealCanvas::Converter::Private
{
	/** How long the converter waits for another job before it exits. The editor starts one again for its next job. */
	constexpr double IdleExitSeconds = 300.0;
	/** The longest the converter waits for an import that finishes after its importer returns. */
	constexpr double PendingImportTimeoutSeconds = 3600.0;
	/** The longest the converter waits for a job's derived-data writes before it answers anyway. */
	constexpr double DerivedDataWriteTimeoutSeconds = 60.0;

	/** Exit codes the editor reads as an abnormal end. */
	constexpr int32 ExitNoJobFolder = 1;
	constexpr int32 ExitImportTimedOut = 2;
	constexpr int32 ExitAnswerUnwritten = 3;

	/** Where the converter saves a job's packages before they move into the entry folder: beside the cache's folder, so
	 *  on the same volume, and outside the folder the editor watches. */
	FString StagingRoot(const FString& DiskRoot)
	{
		FString CacheFolder = DiskRoot;
		FPaths::NormalizeDirectoryName(CacheFolder);
		return FPaths::GetPath(CacheFolder) / TEXT("unreal-cache-converting");
	}

	/** Moves a job's saved files into its entry folder, each package written out to disk first. The editor reads a
	 *  package as soon as it appears there, unbuffered, and the OS makes that read, and the editor's load, wait while
	 *  it writes out and drops what it still caches of the file (about 0.3 s for 650 MB). */
	bool MoveIntoEntryFolder(const FString& StagingFolder, const FString& EntryFolder, FString& OutError)
	{
		IFileManager& FileManager = IFileManager::Get();
		IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
		TArray<FString> Files;
		FileManager.FindFilesRecursive(Files, *StagingFolder, TEXT("*"), /*Files=*/true, /*Directories=*/false);
		if (Files.IsEmpty())
		{
			OutError = TEXT("the import saved no files");
			return false;
		}
		// Packages last, so none is in the entry folder before the files that go with it.
		Algo::StableSortBy(Files, [](const FString& File) { return FPackageName::IsPackageFilename(File); });
		for (const FString& File : Files)
		{
			if (FPackageName::IsPackageFilename(File))
			{
				TUniquePtr<IFileHandle> Handle(PlatformFile.OpenWrite(*File, /*bAppend=*/true, /*bAllowRead=*/true));
				if (Handle)
				{
					Handle->Flush(/*bFullFlush=*/true);
				}
				Handle.Reset();
				// Drops the written-out file from the OS cache, as the editor's unbuffered read otherwise would.
				FFileOpenResult Opened = PlatformFile.OpenReadNoBuffering(*File, IPlatformFile::EOpenReadFlags::NoBuffering);
			}
		}
		for (const FString& File : Files)
		{
			FString RelativePath = File;
			FPaths::MakePathRelativeTo(RelativePath, *(StagingFolder + TEXT("/")));
			if (!FileManager.Move(*(EntryFolder / RelativePath), *File, /*Replace=*/true, /*EvenIfReadOnly=*/false, /*Attributes=*/false, /*bDoNotRetryOrError=*/true))
			{
				OutError = FString::Printf(TEXT("could not move %s into the entry folder"), *RelativePath);
				return false;
			}
		}
		return true;
	}

	/** Runs one job. False when its import did not finish in time: it may still be writing its packages, so the
	 *  converter must exit rather than answer, and the editor fails the job. */
	bool RunJob(const FJobSpec& Spec, FString& InOutMountedRoot, FJobResult& OutResult)
	{
		FJobResult& Result = OutResult;
		const FUnrealCanvasConversionKindDesc* Desc = UUnrealCanvasAssetConversionCache::FindConversionKind(Spec.Kind);
		if (!Desc || !Desc->Import)
		{
			Result.Error = FString::Printf(TEXT("the converter has no importer for kind '%s'"), *Spec.Kind);
			Result.bCannotConvert = true;
			return true;
		}
		const FString Staging = StagingRoot(Spec.DiskRoot);
		if (Staging != InOutMountedRoot)
		{
			if (!InOutMountedRoot.IsEmpty())
			{
				FPackageName::UnRegisterMountPoint(UUnrealCanvasAssetConversionCache::MountRoot, InOutMountedRoot);
			}
			FPackageName::RegisterMountPoint(UUnrealCanvasAssetConversionCache::MountRoot, Staging);
			InOutMountedRoot = Staging;
		}
		const FString FolderInCache = Spec.Folder.RightChop(FCString::Strlen(UUnrealCanvasAssetConversionCache::MountRoot));
		const FString StagingFolder = Staging / FolderInCache;
		// What a converter stopped mid-import left behind. The editor's claim on the entry keeps other converters out.
		IFileManager::Get().DeleteDirectory(*StagingFolder, /*RequireExists=*/false, /*Tree=*/true);
		IFileManager::Get().MakeDirectory(*StagingFolder, /*Tree=*/true);

		const double StartedAt = FPlatformTime::Seconds();
		FUnrealCanvasPendingImport Pending;
		UObject* Primary = Desc->Import(Spec.FilePath, Spec.Folder, Spec.AssetName, Result.Siblings, Result.Error, Pending);
		if (Pending.IsDone && Pending.Finish)
		{
			// An importer that still went async: run what its import waits on until it is done.
			const double GiveUpAt = FPlatformTime::Seconds() + PendingImportTimeoutSeconds;
			while (!Pending.IsDone())
			{
				if (FPlatformTime::Seconds() > GiveUpAt)
				{
					return false;
				}
				FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
				FTSTicker::GetCoreTicker().Tick(0.01f);
				FAssetCompilingManager::Get().ProcessAsyncTasks();
				FPlatformProcess::Sleep(0.01f);
			}
			Primary = Pending.Finish(Result.Siblings, Result.Error);
		}
		if (Primary)
		{
			if (MoveIntoEntryFolder(StagingFolder, Spec.DiskRoot / FolderInCache, Result.Error))
			{
				Result.Primary = Primary->GetPathName();
			}
			else
			{
				// The editor imports it itself.
				Result.Siblings.Reset();
				Result.bCannotConvert = true;
			}
		}
		IFileManager::Get().DeleteDirectory(*StagingFolder, /*RequireExists=*/false, /*Tree=*/true);
		Result.Seconds = FPlatformTime::Seconds() - StartedAt;
		return true;
	}

	/** Unloads what a job imported once it is saved: a burst of big conversions would otherwise pile up in memory. */
	void UnloadJobPackages(const FString& Folder)
	{
		const FString Prefix = Folder + TEXT("/");
		TArray<UPackage*> Packages;
		for (TObjectIterator<UPackage> It; It; ++It)
		{
			if (It->GetName().StartsWith(Prefix))
			{
				// Saved already: whatever dirtied it since (a late material compile) would keep it loaded.
				It->SetDirtyFlag(false);
				Packages.Add(*It);
			}
		}
		if (!Packages.IsEmpty())
		{
			UPackageTools::UnloadPackages(Packages);
		}
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	}
}

UUnrealCanvasConvertCommandlet::UUnrealCanvasConvertCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
	ShowErrorCount = false;
	// The editor reads the exit code: an error logged while starting (a missing console variable) is no abnormal end.
	UseCommandletResultAsExitCode = true;
	// Every job's packages are saved before Main returns.
	FastExit = true;
}

int32 UUnrealCanvasConvertCommandlet::Main(const FString& Params)
{
	using namespace UE::UnrealCanvas::Converter;
	FString JobDir;
	uint32 ParentId = 0;
	if (!FParse::Value(FCommandLine::Get(), JobDirSwitch, JobDir) || JobDir.IsEmpty())
	{
		UE_LOGF(LogUnrealCanvasConverter, Error, "No job folder: start the converter with -%ls<folder>.", JobDirSwitch);
		return Private::ExitNoJobFolder;
	}
	FParse::Value(FCommandLine::Get(), ParentSwitch, ParentId);
	// Through a handle where one opens, not the process ID alone: an ID is reused once its process has gone.
	FProcHandle Parent = ParentId != 0 ? FPlatformProcess::OpenProcess(ParentId) : FProcHandle();
	auto IsEditorRunning = [ParentId](FProcHandle& Handle)
	{
		return Handle.IsValid() ? FPlatformProcess::IsProcRunning(Handle) : (ParentId == 0 || FPlatformProcess::IsApplicationRunning(ParentId));
	};
	if (ParentId != 0)
	{
		// The editor may end in the middle of an import, which holds the loop below for minutes. Nobody would keep its
		// claim on the entry folder fresh, and another editor would take the folder over while this one still writes.
		Async(EAsyncExecution::Thread, [Parent, IsEditorRunning]() mutable
		{
			while (IsEditorRunning(Parent))
			{
				FPlatformProcess::Sleep(1.0f);
			}
			FPlatformMisc::RequestExit(/*Force=*/true, TEXT("UnrealCanvasConvertCommandlet"));
		});
	}
	// Copies of artifacts a converter that was stopped mid-import left in this project's Saved folder.
	DeleteLeftoverImportCopies();
	UE_LOGF(LogUnrealCanvasConverter, Display, "Converting the jobs in %ls for process %u.", *JobDir, ParentId);

	IFileManager& FileManager = IFileManager::Get();
	FString MountedRoot;
	double IdleSince = FPlatformTime::Seconds();
	while (IsEditorRunning(Parent))
	{
		TArray<FString> Waiting;
		FileManager.FindFiles(Waiting, *(JobDir / TEXT("*.job")), /*Files=*/true, /*Directories=*/false);
		Waiting.RemoveAll([](const FString& File) { return !File.EndsWith(TEXT(".job")); });
		if (Waiting.IsEmpty())
		{
			if (FPlatformTime::Seconds() - IdleSince > Private::IdleExitSeconds)
			{
				break;
			}
			FPlatformProcess::Sleep(0.1f);
			continue;
		}
		Waiting.Sort();
		const FString Name = FPaths::GetBaseFilename(Waiting[0]);

		// Taken by renaming: the editor reads a taken job with no answer as the one this process died on.
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *JobFile(JobDir, Name))
			|| !FileManager.Move(*RunningFile(JobDir, Name), *JobFile(JobDir, Name), /*Replace=*/true, /*EvenIfReadOnly=*/false, /*Attributes=*/false, /*bDoNotRetryOrError=*/true))
		{
			FPlatformProcess::Sleep(0.1f);
			continue;
		}
		FJobSpec Spec;
		FJobResult Result;
		if (!JobFromJson(Text, Spec))
		{
			Result.Error = TEXT("the job file is unreadable");
			Result.bCannotConvert = true;
		}
		else if (!Private::RunJob(Spec, MountedRoot, Result))
		{
			UE_LOGF(LogUnrealCanvasConverter, Error, "%ls: the import did not finish within an hour.", *Name);
			return Private::ExitImportTimedOut;
		}
		UE_LOGF(LogUnrealCanvasConverter, Display, "%ls: %ls in %.1f s.", *Name,
			Result.Primary.IsEmpty() ? *FString::Printf(TEXT("failed (%s)"), *Result.Error) : *Result.Primary, Result.Seconds);
		// The import's derived data is written in the background. The editor loads the result as soon as it is answered,
		// and would find no derived data and build it again on its game thread. A write that never finishes costs the
		// editor that build, not the job.
		const double WritesGiveUpAt = FPlatformTime::Seconds() + Private::DerivedDataWriteTimeoutSeconds;
		while (GetDerivedDataCacheRef().AnyAsyncRequestsRemaining())
		{
			if (FPlatformTime::Seconds() > WritesGiveUpAt)
			{
				UE_LOGF(LogUnrealCanvasConverter, Warning, "%ls: answering while derived data is still being written after %.0f s.", *Name, Private::DerivedDataWriteTimeoutSeconds);
				break;
			}
			FPlatformProcess::Sleep(0.01f);
		}
		if (!WriteFileAtomically(ResultFile(JobDir, Name), ResultToJson(Result), /*bRetryMove=*/true))
		{
			// The job stays taken and unanswered, which the editor reads as this process having died on it.
			UE_LOGF(LogUnrealCanvasConverter, Error, "%ls: could not write the answer.", *Name);
			return Private::ExitAnswerUnwritten;
		}
		FileManager.Delete(*RunningFile(JobDir, Name));
		if (!Spec.Folder.IsEmpty())
		{
			Private::UnloadJobPackages(Spec.Folder);
		}
		IdleSince = FPlatformTime::Seconds();
	}
	UE_LOGF(LogUnrealCanvasConverter, Display, "Converter exiting.");
	return 0;
}
