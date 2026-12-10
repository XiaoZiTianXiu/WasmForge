// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Commandlets/ASDCompileCoordinatorCommandlet.h"

#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

#define ENABLE_ASD_COMPILE_COORDINATOR_COMMANDLET (PLATFORM_WINDOWS)

#if ENABLE_ASD_COMPILE_COORDINATOR_COMMANDLET
#include "ASDCompileJobList.h"
#include "ASDCompression.h"
#include "DistributedBuildControllerInterface.h"
#include "Features/IModularFeatures.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogASDCompileCoordinator, Log, All);

UASDCompileCoordinatorCommandlet::UASDCompileCoordinatorCommandlet(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
	ShowErrorCount = true;
	ShowProgress = true;
}

#if ENABLE_ASD_COMPILE_COORDINATOR_COMMANDLET

static IDistributedBuildController* FindController()
{
	TArray<IDistributedBuildController*> AvailableControllers =
		IModularFeatures::Get().GetModularFeatureImplementations<IDistributedBuildController>(
			IDistributedBuildController::GetModularFeatureType());

	for (IDistributedBuildController* Controller : AvailableControllers)
	{
		if (Controller && Controller->IsSupported())
		{
			UE_LOG(LogASDCompileCoordinator, Display, TEXT("Using distributed build controller: %s"), *Controller->GetName());
			return Controller;
		}
	}

	UE_LOG(LogASDCompileCoordinator, Error,
		TEXT("No supported IDistributedBuildController found. Enable UBA with -UBA or configure [Uba.Provider.Horde] in your ini."));
	return nullptr;
}

#endif // ENABLE_ASD_COMPILE_COORDINATOR_COMMANDLET

int32 UASDCompileCoordinatorCommandlet::Main(const FString& Params)
{
#if ENABLE_ASD_COMPILE_COORDINATOR_COMMANDLET
	using namespace ASDCore;

	// Parse commandlet arguments.
	FString JobListFile;
	FString ASDToolPath;
	FParse::Value(*Params, TEXT("-JobListFile="), JobListFile);
	FParse::Value(*Params, TEXT("-ASDToolPath="), ASDToolPath);

	// Debug flags (both off by default; production uses ASDTool with its COM compile path):
	//   -UseCompilerExe        Forwarded to ASDTool; runs the EXE child path instead of COM.
	//   -UseCompilerExeDirect  Skips ASDTool; dispatches the compiler exe directly. Requires
	//                          -CompilerExePath=<path>. Mutually exclusive with -UseCompilerExe.
	const bool bUseCompilerExe       = FParse::Param(*Params, TEXT("UseCompilerExe"));
	const bool bUseCompilerExeDirect = FParse::Param(*Params, TEXT("UseCompilerExeDirect"));
	if (bUseCompilerExe && bUseCompilerExeDirect)
	{
		UE_LOG(LogASDCompileCoordinator, Error,
			TEXT("-UseCompilerExe and -UseCompilerExeDirect are mutually exclusive."));
		return 1;
	}

	FString CompilerExePath;
	FParse::Value(*Params, TEXT("-CompilerExePath="), CompilerExePath);
	if (bUseCompilerExeDirect)
	{
		if (CompilerExePath.IsEmpty())
		{
			UE_LOG(LogASDCompileCoordinator, Error,
				TEXT("-UseCompilerExeDirect requires -CompilerExePath=<path-to-D3D12StateObjectCompiler.exe>"));
			return 1;
		}
		CompilerExePath = FPaths::ConvertRelativePathToFull(CompilerExePath);
		FPaths::NormalizeFilename(CompilerExePath);
		if (!FPaths::FileExists(CompilerExePath))
		{
			UE_LOG(LogASDCompileCoordinator, Error,
				TEXT("Compiler exe not found at -CompilerExePath: %s"), *CompilerExePath);
			return 1;
		}
	}

	if (JobListFile.IsEmpty())
	{
		UE_LOG(LogASDCompileCoordinator, Error, TEXT("Missing -JobListFile="));
		return 1;
	}
	if (!bUseCompilerExeDirect)
	{
		if (ASDToolPath.IsEmpty())
		{
			ASDToolPath = FPaths::Combine(FPaths::EngineDir(), TEXT("Binaries"), TEXT("Win64"), TEXT("ASDTool.exe"));
		}
		if (!FPaths::FileExists(ASDToolPath))
		{
			UE_LOG(LogASDCompileCoordinator, Error, TEXT("ASDTool not found: %s"), *ASDToolPath);
			return 1;
		}
	}

	// Absolute paths required: UBA's relative-path resolver (SessionServer::HandleGetApplication)
	// fails on Linux/Wine remote agents.
	JobListFile = FPaths::ConvertRelativePathToFull(JobListFile);
	FPaths::NormalizeFilename(JobListFile);
	if (!bUseCompilerExeDirect)
	{
		ASDToolPath = FPaths::ConvertRelativePathToFull(ASDToolPath);
		FPaths::NormalizeFilename(ASDToolPath);
	}

	// Both paths get interpolated/wrapped in the worker command line; an embedded '"' would
	// produce a malformed invocation. Rare but legal in some temp roots.
	const FString& WorkerExePath = bUseCompilerExeDirect ? CompilerExePath : ASDToolPath;
	if (JobListFile.Contains(TEXT("\"")) || WorkerExePath.Contains(TEXT("\"")))
	{
		UE_LOG(LogASDCompileCoordinator, Error,
			TEXT("Path contains an embedded quote, which is not supported (JobListFile='%s', WorkerExe='%s')"),
			*JobListFile, *WorkerExePath);
		return 1;
	}

	// Load the compile job list.
	FASDCompileJobList JobList;
	FString LoadError;
	if (!ReadASDCompileJobList(JobListFile, JobList, LoadError))
	{
		UE_LOG(LogASDCompileCoordinator, Error, TEXT("%s"), *LoadError);
		return 1;
	}

	UE_LOG(LogASDCompileCoordinator, Display, TEXT("Loaded %d jobs from %s"), JobList.Jobs.Num(), *JobListFile);
	if (bUseCompilerExeDirect)
	{
		UE_LOG(LogASDCompileCoordinator, Display, TEXT("Worker command: D3D12StateObjectCompiler.exe (direct, ASDTool bypassed)"));
		UE_LOG(LogASDCompileCoordinator, Display, TEXT("Compiler exe:   %s"), *CompilerExePath);
	}
	else
	{
		UE_LOG(LogASDCompileCoordinator, Display, TEXT("ASDTool: %s"), *ASDToolPath);
	}

	if (JobList.Jobs.Num() == 0)
	{
		UE_LOG(LogASDCompileCoordinator, Warning, TEXT("No jobs to run"));
		return 0;
	}

	// -UseCompilerExeDirect bypasses ASDTool's on-the-fly decompress. D3D12StateObjectCompiler.exe
	// reads SQLite directly and can't consume our compressed header, so decompress unique SODBs
	// in place up front. Idempotent (no-op when already uncompressed).
	if (bUseCompilerExeDirect)
	{
		TSet<FString> Decompressed;
		for (const FASDCompileJobItem& Job : JobList.Jobs)
		{
			bool bAlreadySeen = false;
			Decompressed.Add(Job.SODBPath, &bAlreadySeen);
			if (bAlreadySeen)
			{
				continue;
			}
			if (!ASDCore::DecompressFileInPlace(Job.SODBPath, ASDCore::SODBCompressedMagic))
			{
				UE_LOG(LogASDCompileCoordinator, Error,
					TEXT("Failed to decompress SODB in place for -UseCompilerExeDirect: %s"),
					*Job.SODBPath);
				return 1;
			}
		}
	}

	// Find a distributed build controller.
	IDistributedBuildController* Controller = FindController();
	if (!Controller)
	{
		return 1;
	}

	// Worker reads the job list as a virtual file (InputFileData backs InputFileName on the agent).
	// EXE-direct doesn't read the JSON -- every parameter is inlined into the command line -- so
	// skip virtualization on that path.
	TArray<uint8> JobListBytes;
	const bool bUseVirtualFiles = Controller->SupportsVirtualFiles() && !bUseCompilerExeDirect;
	if (bUseVirtualFiles)
	{
		if (!FFileHelper::LoadFileToArray(JobListBytes, *JobListFile))
		{
			UE_LOG(LogASDCompileCoordinator, Error, TEXT("Failed to load job list bytes for virtualization: %s"), *JobListFile);
			return 1;
		}
	}

	// Dispatch one task per job. The worker pulls everything else from the job list entry.
	TArray<TFuture<FDistributedBuildTaskResult>> Futures;
	Futures.Reserve(JobList.Jobs.Num());

	for (int32 Index = 0; Index < JobList.Jobs.Num(); ++Index)
	{
		const FASDCompileJobItem& Job = JobList.Jobs[Index];

		FTaskCommandData Data;

		// Leave output file name empty because that's used for SCW and does magic byte check at the beginning
		//Data.OutputFileName    = Job.OutputPath;

		// Pre-create + register the output dir
		const FString OutputDir = FPaths::GetPath(Job.OutputPath);
		IFileManager::Get().MakeDirectory(*OutputDir, /*Tree=*/true);
		Data.AdditionalOutputFolders.Add(OutputDir);
		Data.Description       = FString::Printf(TEXT("ASD %s ABI=%llu"), *Job.AdapterFamily, Job.ABI);
		Data.DispatcherPID     = FPlatformProcess::GetCurrentProcessId();

		if (bUseCompilerExeDirect)
		{
			Data.Command          = CompilerExePath;
			Data.WorkingDirectory = FPaths::GetPath(CompilerExePath);
			Data.ExtraCommandArgs = FString::Printf(
				TEXT("compile \"%s\" \"%s\" --plugin \"%s\" --adapter-family \"%s\" --abi %llu --name \"%s\" --exe-filename \"%s\" --engine \"%s\""),
				*Job.SODBPath, *Job.OutputPath, *Job.PluginDLL,
				*Job.AdapterFamily, Job.ABI,
				*JobList.Common.AppName, *JobList.Common.ExeFilename, *JobList.Common.EngineName);
		}
		else
		{
			Data.Command           = ASDToolPath;
			Data.WorkingDirectory  = FPaths::GetPath(ASDToolPath);
			Data.InputFileName     = JobListFile;

			FString ExtraArgs = FString::Printf(
				TEXT("compilepsdbs -JobListFile=\"%s\" -JobIndex=%d"),
				*JobListFile, Index);
			if (bUseCompilerExe)
			{
				ExtraArgs += TEXT(" -UseCompilerExe");
			}
			Data.ExtraCommandArgs = MoveTemp(ExtraArgs);

			// Per-task copy: the controller takes ownership of InputFileData and may free it.
			if (bUseVirtualFiles)
			{
				Data.InputFileData = JobListBytes;
			}
		}

		Futures.Add(Controller->EnqueueTask(Data));
	}

	UE_LOG(LogASDCompileCoordinator, Display, TEXT("Dispatched %d jobs. Waiting for completion..."), JobList.Jobs.Num());

	int32 NumSucceeded = 0;
	int32 NumFailed = 0;
	for (int32 Index = 0; Index < Futures.Num(); ++Index)
	{
		FDistributedBuildTaskResult Result = Futures[Index].Get();
		const FASDCompileJobItem& Job = JobList.Jobs[Index];

		// Output is always at Job.OutputPath -- compression is in place, no .oodle sibling.
		const bool bExitedCleanly = Result.bCompleted && Result.ReturnCode == 0;
		const bool bOutputExists  = FPaths::FileExists(Job.OutputPath);

		if (bExitedCleanly && bOutputExists)
		{
			++NumSucceeded;
			UE_LOG(LogASDCompileCoordinator, Display, TEXT("  [OK]   %s ABI=%llu"), *Job.AdapterFamily, Job.ABI);
		}
		else
		{
			++NumFailed;
			UE_LOG(LogASDCompileCoordinator, Error,
				TEXT("  [FAIL] %s ABI=%llu (exit=%d completed=%d output=%s)"),
				*Job.AdapterFamily, Job.ABI, Result.ReturnCode,
				Result.bCompleted ? 1 : 0,
				bOutputExists ? TEXT("present") : TEXT("missing"));
		}
	}

	UE_LOG(LogASDCompileCoordinator, Display, TEXT("=== Summary: %d succeeded, %d failed ==="), NumSucceeded, NumFailed);
	return NumFailed > 0 ? 1 : 0;
#else // ENABLE_ASD_COMPILE_COORDINATOR_COMMANDLET
	UE_LOG(LogASDCompileCoordinator, Error,
		TEXT("ASDCompileCoordinator commandlet is only supported on Windows."));
	return 1;
#endif // ENABLE_ASD_COMPILE_COORDINATOR_COMMANDLET
}
