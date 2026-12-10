// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Recording/RecordingRetention.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Logging/LogMacros.h"
#include "Misc/CString.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Optional.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/Timespan.h"
#include "SceneCaptureToolsetLog.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace UE::SceneCaptureToolset::Recording
{
	namespace
	{
		struct FRecordingFile
		{
			FString Path;
			FString Name;
			int64 Bytes = 0;
			FDateTime ModificationTime;
		};

		// Matched by hand rather than with a FindFiles wildcard: Windows matches "*.mp4" against 8.3 short
		// names too, which would let "Viewport_X.mp4.partial" through.
		bool IsRecordingFileName(const FString& Name)
		{
			return Name.StartsWith(TEXT("Viewport_"), ESearchCase::IgnoreCase) && Name.EndsWith(TEXT(".mp4"), ESearchCase::IgnoreCase);
		}

		bool IsPartialRecordingFileName(const FString& Name)
		{
			return Name.StartsWith(TEXT("Viewport_"), ESearchCase::IgnoreCase) && Name.EndsWith(TEXT(".mp4.partial"), ESearchCase::IgnoreCase);
		}

		const TCHAR* const OwnerSuffix = TEXT(".owner");

		bool IsPartialRecordingOwnerFileName(const FString& Name)
		{
			return Name.StartsWith(TEXT("Viewport_"), ESearchCase::IgnoreCase) && Name.EndsWith(TEXT(".mp4.partial.owner"), ESearchCase::IgnoreCase);
		}

		// The rule for a partial with no owner sidecar. The video writer opens its output with delete sharing, so an
		// open handle in another editor instance does not stop the delete.
		const FTimespan PartialRecordingMinAge = FTimespan::FromMinutes(10);

#if PLATFORM_WINDOWS
		/** Creation time of the process behind Process, or 0 if it cannot be read. */
		int64 GetProcessStartTime(HANDLE Process)
		{
			FILETIME Creation;
			FILETIME Exit;
			FILETIME Kernel;
			FILETIME User;
			if (!::GetProcessTimes(Process, &Creation, &Exit, &Kernel, &User))
			{
				return 0;
			}
			return (static_cast<int64>(Creation.dwHighDateTime) << 32) | static_cast<int64>(Creation.dwLowDateTime);
		}
#endif

		bool IsOwnerRunning(const FPartialRecordingOwner& Owner)
		{
			if (Owner.ProcessId == 0)
			{
				return false;
			}
#if PLATFORM_WINDOWS
			const HANDLE Process = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, 0, Owner.ProcessId);
			if (!Process)
			{
				// A process that belongs to another user cannot be opened, and is not known to have exited.
				return ::GetLastError() == ERROR_ACCESS_DENIED;
			}
			DWORD ExitCode = 0;
			const bool bActive = ::GetExitCodeProcess(Process, &ExitCode) && ExitCode == STILL_ACTIVE;
			const int64 StartTime = GetProcessStartTime(Process);
			::CloseHandle(Process);
			// A later process that reused the id does not own the file.
			return bActive && (Owner.ProcessStartTime == 0 || StartTime == 0 || StartTime == Owner.ProcessStartTime);
#else
			return FPlatformProcess::IsApplicationRunning(Owner.ProcessId);
#endif
		}

		/** The owner a sidecar names, or unset if there is no sidecar or it names no process. */
		TOptional<FPartialRecordingOwner> ReadOwner(const FString& OwnerPath)
		{
			FString Text;
			FPartialRecordingOwner Owner;
			if (!FFileHelper::LoadFileToString(Text, *OwnerPath) || !FParse::Value(*Text, TEXT("ProcessId="), Owner.ProcessId))
			{
				return {};
			}
			FParse::Value(*Text, TEXT("ProcessStartTime="), Owner.ProcessStartTime);
			return Owner;
		}
	}

	FPartialRecordingOwner GetCurrentPartialRecordingOwner()
	{
		FPartialRecordingOwner Owner;
		Owner.ProcessId = FPlatformProcess::GetCurrentProcessId();
#if PLATFORM_WINDOWS
		Owner.ProcessStartTime = GetProcessStartTime(::GetCurrentProcess());
#endif
		return Owner;
	}

	FString GetPartialRecordingOwnerPath(const FString& RecordingPath)
	{
		return RecordingPath + TEXT(".partial") + OwnerSuffix;
	}

	bool WritePartialRecordingOwner(const FString& RecordingPath, const FPartialRecordingOwner& Owner)
	{
		const FString Text = FString::Printf(TEXT("ProcessId=%u\nProcessStartTime=%lld\n"), Owner.ProcessId, static_cast<long long>(Owner.ProcessStartTime));
		return FFileHelper::SaveStringToFile(Text, *GetPartialRecordingOwnerPath(RecordingPath));
	}

	void DeletePartialRecordingOwner(const FString& RecordingPath)
	{
		IFileManager::Get().Delete(*GetPartialRecordingOwnerPath(RecordingPath), false, true, true);
	}

	FRetentionOutcome PruneRecordings(const FString& Directory, int64 BudgetBytes, const FString& KeptFile)
	{
		FRetentionOutcome Outcome;
		IFileManager& FileManager = IFileManager::Get();

		TArray<FRecordingFile> Files;
		FileManager.IterateDirectoryStat(*Directory, [&Files](const TCHAR* Path, const FFileStatData& Stat)
		{
			const FString Name = FPaths::GetCleanFilename(Path);
			if (!Stat.bIsDirectory && IsRecordingFileName(Name))
			{
				Files.Add(FRecordingFile{ FString(Path), Name, Stat.FileSize, Stat.ModificationTime });
			}
			return true;
		});
		Files.Sort([](const FRecordingFile& A, const FRecordingFile& B)
		{
			return A.ModificationTime != B.ModificationTime ? A.ModificationTime < B.ModificationTime : A.Name < B.Name;
		});

		int64 KeptBytes = 0;
		for (const FRecordingFile& File : Files)
		{
			Outcome.TotalBytesAfter += File.Bytes;
			if (FPaths::IsSamePath(File.Path, KeptFile))
			{
				KeptBytes = File.Bytes;
			}
		}

		for (const FRecordingFile& File : Files)
		{
			if (Outcome.TotalBytesAfter <= BudgetBytes)
			{
				break;
			}
			if (FPaths::IsSamePath(File.Path, KeptFile))
			{
				continue;
			}
			// A file that will not delete, being open in a player for instance, still counts.
			if (FileManager.Delete(*File.Path, false, false, true))
			{
				Outcome.TotalBytesAfter -= File.Bytes;
				Outcome.DeletedFiles.Add(File.Path);
			}
		}

		Outcome.bKeptFileExceedsBudget = KeptBytes > BudgetBytes;
		return Outcome;
	}

	TArray<FString> SweepStalePartialRecordings(const FString& Directory)
	{
		TArray<FString> DeletedFiles;
		IFileManager& FileManager = IFileManager::Get();
		if (!FileManager.DirectoryExists(*Directory))
		{
			return DeletedFiles;
		}

		TArray<FString> Candidates;
		TArray<FString> OwnerFiles;
		FileManager.IterateDirectory(*Directory, [&Candidates, &OwnerFiles](const TCHAR* Path, bool bIsDirectory)
		{
			const FString Name = FPaths::GetCleanFilename(Path);
			if (!bIsDirectory && IsPartialRecordingFileName(Name))
			{
				Candidates.Add(FString(Path));
			}
			else if (!bIsDirectory && IsPartialRecordingOwnerFileName(Name))
			{
				OwnerFiles.Add(FString(Path));
			}
			return true;
		});

		const FDateTime Now = FDateTime::UtcNow();
		for (const FString& Path : Candidates)
		{
			const FString OwnerPath = Path + OwnerSuffix;
			if (const TOptional<FPartialRecordingOwner> Owner = ReadOwner(OwnerPath))
			{
				// Ownership rather than age, since a live recording goes unwritten for as long as its viewport is hidden.
				if (IsOwnerRunning(Owner.GetValue()))
				{
					UE_LOGF(LogSceneCaptureToolset, Verbose, "Kept %ls: process %u is still recording it.", *Path, Owner->ProcessId);
					continue;
				}
			}
			else
			{
				// Read per file rather than from the directory listing, whose timestamps can lag behind an open writer.
				const FDateTime ModificationTime = FileManager.GetTimeStamp(*Path);
				if (ModificationTime == FDateTime::MinValue() || Now - ModificationTime < PartialRecordingMinAge)
				{
					UE_LOGF(LogSceneCaptureToolset, Verbose, "Kept %ls: modified too recently to be abandoned.", *Path);
					continue;
				}
			}
			if (FileManager.Delete(*Path, false, false, true))
			{
				UE_LOGF(LogSceneCaptureToolset, Log, "Deleted unfinished viewport recording %ls.", *FPaths::GetCleanFilename(Path));
				DeletedFiles.Add(Path);
				FileManager.Delete(*OwnerPath, false, true, true);
			}
			else
			{
				UE_LOGF(LogSceneCaptureToolset, Verbose, "Could not delete unfinished viewport recording %ls; it may still be open.", *Path);
			}
		}

		// Left by an editor that exited after its partial was finalized or deleted but before its sidecar was.
		for (const FString& OwnerPath : OwnerFiles)
		{
			if (FileManager.FileExists(*OwnerPath.LeftChop(FCString::Strlen(OwnerSuffix))))
			{
				continue;
			}
			const TOptional<FPartialRecordingOwner> Owner = ReadOwner(OwnerPath);
			if (!Owner.IsSet() || !IsOwnerRunning(Owner.GetValue()))
			{
				FileManager.Delete(*OwnerPath, false, true, true);
			}
		}
		return DeletedFiles;
	}
}
