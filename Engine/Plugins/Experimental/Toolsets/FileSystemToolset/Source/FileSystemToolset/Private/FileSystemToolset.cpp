// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FileSystemToolset.h"
#include "FileSystemToolsetAsync.h"
#include "FileSystemToolsetUtils.h"

#include "Async/Async.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "HAL/FileManager.h"
#include "Misc/Guid.h"
#include "Misc/MountPoint.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "SourceControlHelpers.h"
#include "Templates/RefCounting.h"
#include "ToolsetRegistry/RaiseScriptError.h"

#if WITH_EDITOR
#include "ToolsetRegistry/ToolsetLibrary.h"
#endif

#if PLATFORM_UNIX || PLATFORM_MAC
#include <sys/stat.h>
#endif

namespace UE::FileSystemToolset::Private
{
	bool TryResolvePath(const FString& Path, bool bRequireWritable, FString& OutFullPath)
	{
		FString Error;
		if (!UE::FileSystemToolset::TryResolvePath(Path, bRequireWritable, OutFullPath, Error))
		{
			UE::ToolsetRegistry::RaiseScriptError(Error);
			return false;
		}
		return true;
	}

	bool TryPrepareFileForWrite(const FString& FullPath, FString& OutError)
	{
		OutError.Reset();
		if (!IFileManager::Get().IsReadOnly(*FullPath))
		{
			return true;
		}
		if (USourceControlHelpers::CheckOutFile(FullPath, true))
		{
			return true;
		}
		OutError = FString::Printf(TEXT("File '%s' is read-only and could not be checked out."), *FullPath);
		return false;
	}

	bool MoveTemporaryFile(const FString& FullPath, const FString& TemporaryPath, bool bFileExists, FString& OutError)
	{
		IFileManager& FileManager = IFileManager::Get();
		if (!bFileExists)
		{
			if (FileManager.Move(*FullPath, *TemporaryPath, false, false, false, true))
			{
				return true;
			}
			OutError = FString::Printf(TEXT("Could not write '%s'."), *FullPath);
			return false;
		}

#if PLATFORM_UNIX || PLATFORM_MAC
		struct stat OriginalFileInfo;
		if (stat(TCHAR_TO_UTF8(*FullPath), &OriginalFileInfo) != 0 || chmod(TCHAR_TO_UTF8(*TemporaryPath), OriginalFileInfo.st_mode & 07777) != 0)
		{
			OutError = FString::Printf(TEXT("Could not preserve the permissions of '%s'."), *FullPath);
			return false;
		}
#endif
		const FString BackupPath = FPaths::Combine(FPaths::GetPath(FullPath), FString::Printf(TEXT("%s.%s.backup"), *FPaths::GetCleanFilename(FullPath), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		if (!FileManager.Move(*BackupPath, *FullPath, false, false, false, true))
		{
			OutError = FString::Printf(TEXT("Could not prepare '%s' for replacement."), *FullPath);
			return false;
		}
		if (FileManager.Move(*FullPath, *TemporaryPath, false, false, false, true))
		{
			FileManager.Delete(*BackupPath, false, true, true);
			return true;
		}
		if (!FileManager.Move(*FullPath, *BackupPath, false, false, false, true))
		{
			OutError = FString::Printf(TEXT("Could not replace '%s'. Its original content remains at '%s'."), *FullPath, *BackupPath);
			return false;
		}
		OutError = FString::Printf(TEXT("Could not replace '%s'."), *FullPath);
		return false;
	}

	FString MakeDirectoryEntryPath(const FString& DirectoryPath, const FString& EntryName)
	{
		FString Result = DirectoryPath.Replace(TEXT("\\"), TEXT("/"));
		while (Result.Len() > 1 && !Result.Equals(TEXT("file:///"), ESearchCase::IgnoreCase) && Result.EndsWith(TEXT("/"), ESearchCase::CaseSensitive))
		{
			Result.LeftChopInline(1);
		}
		return Result.EndsWith(TEXT("/"), ESearchCase::CaseSensitive) ? Result + EntryName : Result + TEXT("/") + EntryName;
	}

	void RaiseFileSystemError(const FString& Message)
	{
		UE::ToolsetRegistry::RaiseScriptError(FString::Printf(TEXT("FileSystemToolset: %s"), *Message));
	}

	void SetAsyncError(UAsyncFunctionResult& Result, const FString& Message)
	{
		Result.SetError(FString::Printf(TEXT("FileSystemToolset: %s"), *Message));
	}

	bool TryListDirectory(const FString& Path, const FString& FullPath, TFunctionRef<bool()> IsCancellationRequested, TArray<FFileSystemEntry>& Entries, FString& OutError)
	{
		IFileManager& FileManager = IFileManager::Get();
		if (!FileManager.DirectoryExists(*FullPath))
		{
			OutError = FString::Printf(TEXT("Directory '%s' does not exist."), *FullPath);
			return false;
		}
		FString FailedEntryPath;
		bool bEntryLimitExceeded = false;
		bool bCanceled = false;
		auto VisitEntry = [&Entries, &FailedEntryPath, &Path, IsCancellationRequested, &bEntryLimitExceeded, &bCanceled](const TCHAR* EntryPath, const FFileStatData& FileStatData)
		{
			if (IsCancellationRequested())
			{
				bCanceled = true;
				return false;
			}
			if (Entries.Num() >= MaximumScannedDirectoryEntryCount)
			{
				bEntryLimitExceeded = true;
				return false;
			}
			const int64 FileSize = FileStatData.bIsDirectory ? 0 : FileStatData.FileSize;
			if (!FileStatData.bIsValid || FileSize < 0)
			{
				FailedEntryPath = EntryPath;
				return false;
			}
			FFileSystemEntry& Entry = Entries.AddDefaulted_GetRef();
			Entry.Name = FPaths::GetCleanFilename(EntryPath);
			Entry.Path = MakeDirectoryEntryPath(Path, Entry.Name);
			Entry.bIsDirectory = FileStatData.bIsDirectory;
			Entry.Size = FileSize;
			return true;
		};
#if PLATFORM_WINDOWS
		const bool bTraversalSucceeded = FileManager.IterateDirectoryStat(*FullPath, VisitEntry);
#else
		// Unix stat iteration skips unreadable entries, so query metadata separately to report failures.
		const bool bTraversalSucceeded = FileManager.IterateDirectory(*FullPath, [&FileManager, &VisitEntry](const TCHAR* EntryPath, bool) { return VisitEntry(EntryPath, FileManager.GetStatData(EntryPath)); });
#endif
		if (bCanceled)
		{
			OutError = TEXT("Directory listing was canceled.");
			return false;
		}
		if (bEntryLimitExceeded)
		{
			OutError = FString::Printf(TEXT("Directory '%s' contains more than %d entries."), *FullPath, MaximumScannedDirectoryEntryCount);
			return false;
		}
		if (!FailedEntryPath.IsEmpty())
		{
			OutError = FString::Printf(TEXT("Could not read metadata for '%s'."), *FailedEntryPath);
			return false;
		}
		if (!bTraversalSucceeded)
		{
			OutError = FString::Printf(TEXT("Could not list directory '%s'."), *FullPath);
			return false;
		}

		return true;
	}

}

bool UToolCallAsyncResultFileSystemTextRead::SetValue(const FFileSystemTextReadResult& InValue)
{
	return MaybeBroadcastSuccessfulCompletion(FFileSystemTextReadResult(InValue), Value);
}

bool UToolCallAsyncResultFileSystemDirectoryList::SetValue(const FFileSystemDirectoryListResult& InValue)
{
	return MaybeBroadcastSuccessfulCompletion(FFileSystemDirectoryListResult(InValue), Value);
}

bool UFileSystemToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	// Native paths bypass asset permissions, including for read-only tools.
	return Provider->IsRestricted();
}

FString UFileSystemToolset::ResolvePath(const FString& Path)
{
	FString FullPath;
	if (!UE::FileSystemToolset::Private::TryResolvePath(Path, false, FullPath))
	{
		return {};
	}
	return FullPath;
}

UToolCallAsyncResultFileSystemDirectoryList* UFileSystemToolset::ListDirectory(const FString& Path, int32 FirstEntry, int32 MaximumEntries)
{
	using namespace UE::AsyncFunctionResult;

	if (FirstEntry < 1)
	{
		return MakeErrorResult<UToolCallAsyncResultFileSystemDirectoryList>(TEXT("FileSystemToolset: FirstEntry must be at least 1."));
	}
	if (MaximumEntries < 1 || MaximumEntries > UE::FileSystemToolset::Private::MaximumListedEntryCount)
	{
		return MakeErrorResult<UToolCallAsyncResultFileSystemDirectoryList>(FString::Printf(TEXT("FileSystemToolset: MaximumEntries must be from 1 through %d."), UE::FileSystemToolset::Private::MaximumListedEntryCount));
	}
	FString FullPath;
	if (!UE::FileSystemToolset::Private::TryResolvePath(Path, false, FullPath))
	{
		return MakeErrorResult<UToolCallAsyncResultFileSystemDirectoryList>(TEXT("FileSystemToolset: Path is invalid."));
	}
	TSharedPtr<UE::FileSystemToolset::Private::FTrackedAsyncWork, ESPMode::ThreadSafe> Work = UE::FileSystemToolset::Private::BeginTrackedAsyncWork();
	if (!Work.IsValid())
	{
		return MakeErrorResult<UToolCallAsyncResultFileSystemDirectoryList>(TEXT("FileSystemToolset: File system work is shutting down."));
	}
	UToolCallAsyncResultFileSystemDirectoryList* Result = NewObject<UToolCallAsyncResultFileSystemDirectoryList>();
	TSharedRef<TStrongObjectPtr<UToolCallAsyncResultFileSystemDirectoryList>, ESPMode::ThreadSafe> StrongResult = MakeShared<TStrongObjectPtr<UToolCallAsyncResultFileSystemDirectoryList>, ESPMode::ThreadSafe>(Result);
	Async(EAsyncExecution::ThreadPool, [Path, FullPath = MoveTemp(FullPath), FirstEntry, MaximumEntries, StrongResult, Work = MoveTemp(Work)]()
	{
		TArray<FFileSystemEntry> Entries;
		FString Error;
		const bool bSucceeded = UE::FileSystemToolset::Private::TryListDirectory(Path, FullPath, [StrongResult, Work]() { return (*StrongResult)->IsCanceled() || Work->IsCancellationRequested(); }, Entries, Error);
		AsyncTask(ENamedThreads::GameThread, [Path, FirstEntry, MaximumEntries, StrongResult, Work, Entries = MoveTemp(Entries), Error = MoveTemp(Error), bSucceeded]() mutable
		{
			if ((*StrongResult)->IsCanceled() || Work->IsCancellationRequested())
			{
				UE::FileSystemToolset::Private::SetAsyncError(**StrongResult, TEXT("Directory listing was canceled."));
			}
			else if (bSucceeded)
			{
#if WITH_EDITOR
				const FString NormalizedPath = Path.Replace(TEXT("\\"), TEXT("/"));
				const TRefCountPtr<UE::PackageName::IMountPoint> MountPoint = NormalizedPath.StartsWith(TEXT("/")) ? FPackageName::FindMountPointByChildLongPackageName(NormalizedPath) : nullptr;
				if (MountPoint && MountPoint->IsMounted())
				{
					Entries.RemoveAll([](const FFileSystemEntry& Entry) { return !UToolsetLibrary::IsPathVisible(Entry.Path); });
				}
#endif
				Entries.Sort([](const FFileSystemEntry& Left, const FFileSystemEntry& Right) { return Left.Path < Right.Path; });
				FFileSystemDirectoryListResult DirectoryList;
				const int32 FirstEntryIndex = FirstEntry - 1;
				if (Entries.IsValidIndex(FirstEntryIndex))
				{
					const int32 ReturnedEntryCount = FMath::Min(MaximumEntries, Entries.Num() - FirstEntryIndex);
					DirectoryList.Entries.Append(Entries.GetData() + FirstEntryIndex, ReturnedEntryCount);
					DirectoryList.FirstEntry = FirstEntry;
					DirectoryList.LastEntry = FirstEntry + ReturnedEntryCount - 1;
					DirectoryList.bTruncated = DirectoryList.LastEntry < Entries.Num();
				}
				(*StrongResult)->SetValue(DirectoryList);
			}
			else
			{
				UE::FileSystemToolset::Private::SetAsyncError(**StrongResult, Error);
			}
		});
	});
	return Result;
}

bool UFileSystemToolset::DeleteFile(const FString& Path)
{
	FString FullPath;
	if (!UE::FileSystemToolset::Private::TryResolvePath(Path, true, FullPath))
	{
		return false;
	}
	IFileManager& FileManager = IFileManager::Get();
	// Refused rather than removed: a caller that meant one file must not lose a tree to a typo.
	if (FileManager.DirectoryExists(*FullPath))
	{
		UE::FileSystemToolset::Private::RaiseFileSystemError(FString::Printf(TEXT("'%s' is a directory, and this tool deletes files only."), *FullPath));
		return false;
	}
	if (!FileManager.FileExists(*FullPath))
	{
		UE::FileSystemToolset::Private::RaiseFileSystemError(FString::Printf(TEXT("File '%s' does not exist."), *FullPath));
		return false;
	}
	const bool bDeleted = USourceControlHelpers::IsAvailable() ? USourceControlHelpers::MarkFileForDelete(FullPath, true) : FileManager.Delete(*FullPath);
	if (!bDeleted)
	{
		UE::FileSystemToolset::Private::RaiseFileSystemError(FString::Printf(TEXT("Could not delete '%s'."), *FullPath));
		return false;
	}
	return true;
}

bool UFileSystemToolset::CreateDirectory(const FString& Path)
{
	FString FullPath;
	if (!UE::FileSystemToolset::Private::TryResolvePath(Path, true, FullPath))
	{
		return false;
	}
	IFileManager& FileManager = IFileManager::Get();
	if (FileManager.DirectoryExists(*FullPath))
	{
		return true;
	}
	if (!FileManager.MakeDirectory(*FullPath, /*Tree*/ true))
	{
		UE::FileSystemToolset::Private::RaiseFileSystemError(FString::Printf(TEXT("Could not create directory '%s'."), *FullPath));
		return false;
	}
	return true;
}
