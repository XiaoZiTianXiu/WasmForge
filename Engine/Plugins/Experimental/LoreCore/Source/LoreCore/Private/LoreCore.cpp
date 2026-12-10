// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreCore.h"
#include "LoreLog.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformOutputDevices.h"
#include "HAL/PlatformProcess.h"
#include "Misc/OutputDeviceFile.h"
#include "Misc/Paths.h"

#define WITH_LORE_LLM 0

#if WITH_URC2
extern "C" {
#include "lore.h"
}
#endif // WITH_URC2

IMPLEMENT_MODULE(FLoreCore, LoreCore)

#if WITH_URC2
static const FString LogFileName = TEXT("Lore");
#endif // WITH_URC2

#if WITH_URC2
static void BackupLogFiles(const FString& LogDirectory)
{
	const FString LogWildcard = FString::Printf(TEXT("%s/%s*"), *LogDirectory, *LogFileName);

	TArray<FString> LogFiles;
	IFileManager::Get().FindFiles(LogFiles, *LogWildcard, /*Files=*/true, /*Directories=*/false);

	for (const FString& LogFile : LogFiles)
	{
		const FString FullPath = FPaths::Combine(LogDirectory, LogFile);
		if (!FOutputDeviceFile::IsBackupCopy(*FullPath))
		{
			// Backup the old log file.
			FOutputDeviceFile::CreateBackupCopy(*FullPath);

			// Delete the old log file so the new log starts clean.
			IFileManager::Get().Delete(*FullPath, /*RequireExists=*/false, /*EvenReadOnly=*/false, /*Quiet=*/true);
		}
	}
}
#endif // WITH_URC2

#if WITH_URC2
namespace LoreAlloc
{

#if WITH_LORE_LLM
LLM_DEFINE_TAG(LoreCore);
#endif // WITH_LORE_LLM

// NOTE: 
// The argument order for Alignment and Size differs between UE and Lore.

static void* Allocate(size_t Alignment, size_t Size)
{
#if WITH_LORE_LLM
	LLM_SCOPE_BYTAG(LoreCore);
#endif // WITH_LORE_LLM
	return FMemory::Malloc(Size, Alignment);
}

static void* AllocateZeroed(size_t Alignment, size_t Size)
{
#if WITH_LORE_LLM
	LLM_SCOPE_BYTAG(LoreCore);
#endif // WITH_LORE_LLM
	return FMemory::MallocZeroed(Size, Alignment);
}

static void* Reallocate(void* Pointer, size_t Alignment, size_t Size)
{
#if WITH_LORE_LLM
	LLM_SCOPE_BYTAG(LoreCore);
#endif // WITH_LORE_LLM
	return FMemory::Realloc(Pointer, Size, Alignment);
}

static void Dealloc(void* Pointer)
{
#if WITH_LORE_LLM
	LLM_SCOPE_BYTAG(LoreCore);
#endif // WITH_LORE_LLM
	FMemory::Free(Pointer);
}

}
#endif // WITH_URC2

void FLoreCore::StartupModule()
{
	StaticInitializeLore();
}

void FLoreCore::ShutdownModule()
{
	StaticShutdownLore();
}

void FLoreCore::StaticInitializeLore()
{
#if WITH_URC2
	if (LoreDllHandle == nullptr)
	{
		const FString LogDirectory = IFileManager::Get().ConvertToAbsolutePathForExternalAppForWrite(
			*FPaths::GetPath(FPlatformOutputDevices::GetAbsoluteLogFilename())
		);
		BackupLogFiles(LogDirectory);

		FPlatformMisc::SetEnvironmentVar(TEXT("LORE_LOG_DIRECTORY"), *LogDirectory);
		FPlatformMisc::SetEnvironmentVar(TEXT("LORE_LOG_INTERVAL"), TEXT("infinite"));

		LoreDllHandle = FPlatformProcess::GetDllHandle(TEXT(LORE_LIBRARY_NAME));

		if (LoreDllHandle != nullptr)
		{
			// Route Lore allocations to engine.
			{
				const int32 Result = lore_set_allocator(
					&LoreAlloc::Allocate,
					&LoreAlloc::AllocateZeroed,
					&LoreAlloc::Reallocate,
					&LoreAlloc::Dealloc
				);
				ensureMsgf(Result == 0, TEXT("Lore allocations not routed via engine allocators."));
			}

			// Detect binary / header mismatches.
			// Ideally, this should be the first call, but `lore_version()` allocates internally which causes a subsequent `lore_set_allocator()` to fail.
			const FString BinaryVersion = lore_version();
			const FString HeaderVersion = LORE_INTERFACE_VERSION;
			checkf(BinaryVersion.StartsWith(HeaderVersion), TEXT("Lore binary mismatch. Found '%s', Expected '%s'."), *BinaryVersion, *HeaderVersion);

			// Limit Lore threads to engine settings.
			{
				const int32 NumThreads = FMath::Min(64, FPlatformMisc::NumberOfWorkerThreadsToSpawn());
				const int32 Result = lore_set_thread_limit(NumThreads);
				ensureMsgf(Result == 0, TEXT("Lore threads not limited to engine settings."));
			}

			// Route Lore logs next to engine logs.
			if (LogDirectory.Len() > 0)
			{
				TUniquePtr<FTCHARToUTF8> LogLogDirectoryUTF8 = MakeUnique<FTCHARToUTF8>(*LogDirectory);
				TUniquePtr<FTCHARToUTF8> LogFileNameUTF8 = MakeUnique<FTCHARToUTF8>(*LogFileName);

				lore_log_config_t LoreLogConfig = {};
				LoreLogConfig.file = 1;
				LoreLogConfig.file_rolling = 0;
				LoreLogConfig.level = LORE_LOG_LEVEL_DEBUG;
				LoreLogConfig.file_path = lore_string_t{ LogLogDirectoryUTF8->Get(), StaticCast<uintptr_t>(LogLogDirectoryUTF8->Length()) };
				LoreLogConfig.file_prefix = lore_string_t{ LogFileNameUTF8->Get(), StaticCast<uintptr_t>(LogFileNameUTF8->Length()) };

				const int32 Result = lore_log_configure(&LoreLogConfig);
				ensureMsgf(Result == 0, TEXT("Lore logging not routed next to engine logs."));
			}

			UE_LOGF(LogLore, Display, "Successfully initialized Lore SDK (%ls)", *BinaryVersion);
		}
	}
#endif // WITH_URC2
}

void FLoreCore::StaticShutdownLore()
{
#if WITH_URC2
	if (LoreDllHandle != nullptr)
	{
		lore_shutdown();

		FPlatformProcess::FreeDllHandle(LoreDllHandle);
		LoreDllHandle = nullptr;
	}
#endif // WITH_URC2
}

#if WITH_URC2
void* FLoreCore::LoreDllHandle = nullptr;
#endif // WITH_URC2