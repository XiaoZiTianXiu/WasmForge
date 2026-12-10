// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ASDToolCommands.h"

#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"

#include "ASDCompileJobList.h"
#include "ASDToolUtil.h"            // FindAgilitySDKFile
#include "CompilerContext.h"
#include "SODBSharedRegion.h"

namespace ASDTool
{

// compilepsdbworker -- spawned-child compile loop. Maps the shared SODB region, claims PSO
// indices via lock-free fetch_add, writes a per-worker PSDB shard. Silent on success; on
// fatal setup error writes a .err sentinel next to the output PSDB and exits non-zero.
// Not user-facing; only invoked by the compilepsdbs dispatcher.

struct FCompilePSDBWorkerArgs
{
	FString JobListFile;
	int32   JobIndex = INDEX_NONE;
	FString OutputPath;          // Where this worker writes its PSDB
	FString SharedSODBName;      // Name of the shared-memory region the dispatcher published.
	uint64  SharedSODBSize = 0;  // Size in bytes of that region.
};

static bool ParseCompilePSDBWorkerArgs(FCompilePSDBWorkerArgs& OutArgs)
{
	const TCHAR* CmdLine = FCommandLine::Get();

	FParse::Value(CmdLine, TEXT("-JobListFile="), OutArgs.JobListFile);
	FParse::Value(CmdLine, TEXT("-WorkerOutput="), OutArgs.OutputPath);
	FParse::Value(CmdLine, TEXT("-SharedSODBName="), OutArgs.SharedSODBName);

	FString JobIndexStr;
	if (FParse::Value(CmdLine, TEXT("-JobIndex="), JobIndexStr))
	{
		OutArgs.JobIndex = FCString::Atoi(*JobIndexStr);
	}

	FString SharedSizeStr;
	if (FParse::Value(CmdLine, TEXT("-SharedSODBSize="), SharedSizeStr))
	{
		OutArgs.SharedSODBSize = FCString::Strtoui64(*SharedSizeStr, nullptr, 10);
	}

	if (OutArgs.JobListFile.IsEmpty()
		|| OutArgs.JobIndex == INDEX_NONE
		|| OutArgs.OutputPath.IsEmpty()
		|| OutArgs.SharedSODBName.IsEmpty()
		|| OutArgs.SharedSODBSize == 0)
	{
		UE_LOGF(LogASDTool, Error,
			"compilepsdbworker requires -JobListFile=<path> -JobIndex=<n> -WorkerOutput=<path> -SharedSODBName=<guid> -SharedSODBSize=<bytes>");
		return false;
	}
	return true;
}

int32 CompilePSDBWorker()
{
	FCompilePSDBWorkerArgs Args;
	if (!ParseCompilePSDBWorkerArgs(Args))
	{
		return 1;
	}

	// Resolve the job we were told to run.
	ASDCore::FASDCompileJobList JobList;
	FString LoadError;
	if (!ASDCore::ReadASDCompileJobList(Args.JobListFile, JobList, LoadError))
	{
		UE_LOGF(LogASDTool, Error, "%ls", *LoadError);
		return 1;
	}
	if (!JobList.Jobs.IsValidIndex(Args.JobIndex))
	{
		UE_LOGF(LogASDTool, Error, "JobIndex %d is out of range (job list has %d entries)",
			Args.JobIndex, JobList.Jobs.Num());
		return 1;
	}

	const ASDCore::FASDCompileJobCommon& Common = JobList.Common;
	const ASDCore::FASDCompileJobItem&   Job    = JobList.Jobs[Args.JobIndex];

	// Helper: dump a fatal-error string to <OutputPath>.err so the dispatcher can surface it
	// after the child exits non-zero. Best-effort -- silent on filesystem failures.
	auto WriteErrorFile = [&](const FString& Msg)
	{
		UE_LOGF(LogASDTool, Error, "%ls", *Msg);
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Args.OutputPath), true);
		const FString ErrPath = Args.OutputPath + TEXT(".err");
		FFileHelper::SaveStringToFile(Msg, *ErrPath);
	};

	// Map the shared SODB region (Read|Write -- we mutate the atomic counters in-place).
	FPlatformMemory::FSharedMemoryRegion* SharedRegion = FPlatformMemory::MapNamedSharedMemoryRegion(
		Args.SharedSODBName,
		/*bCreate=*/false,
		FPlatformMemory::ESharedMemoryAccess::Read | FPlatformMemory::ESharedMemoryAccess::Write,
		(SIZE_T)Args.SharedSODBSize);
	if (!SharedRegion)
	{
		WriteErrorFile(FString::Printf(TEXT("Failed to map shared SODB region '%s' (%llu bytes)."),
			*Args.SharedSODBName, (unsigned long long)Args.SharedSODBSize));
		return 1;
	}

	auto UnmapShared = [&]()
	{
		if (SharedRegion)
		{
			FPlatformMemory::UnmapNamedSharedMemoryRegion(SharedRegion);
			SharedRegion = nullptr;
		}
	};

	FSODBSharedView SharedView;
	if (!SharedView.Open(SharedRegion->GetAddress(), SharedRegion->GetSize()))
	{
		WriteErrorFile(TEXT("Failed to open shared SODB view (header validation failed)."));
		UnmapShared();
		return 1;
	}
	const int32 TotalEntries = SharedView.Num();

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Args.OutputPath), true);

	const FString CompilerDllPath = FindAgilitySDKFile(TEXT("D3D12StateObjectCompiler.dll"));
	if (CompilerDllPath.IsEmpty())
	{
		WriteErrorFile(TEXT("D3D12StateObjectCompiler.dll not found in AgilitySDK directories."));
		UnmapShared();
		return 1;
	}

	D3D12_APPLICATION_DESC AppDesc = {};
	AppDesc.pExeFilename = *Common.ExeFilename;
	AppDesc.pName        = *Common.AppName;
	AppDesc.pEngineName  = *Common.EngineName;

	FCompilerContext Ctx;
	FString CtxError;
	if (!Ctx.Initialize(CompilerDllPath, Job.PluginDLL, Job.AdapterFamily, Job.ABI,
		Args.OutputPath, AppDesc, CtxError))
	{
		WriteErrorFile(FString::Printf(TEXT("Worker compiler setup failed: %ls"), *CtxError));
		UnmapShared();
		return 1;
	}

	// Per-PSO scratch buffers, reused across the compile loop -- no per-PSO heap traffic.
	TArray<uint8>                    StreamScratch;
	TArray<D3D12_INPUT_ELEMENT_DESC> InputElementsScratch;
	StreamScratch.Reserve(2048);
	InputElementsScratch.Reserve(32);

	for (;;)
	{
		// Atomic claim against the shared counter. Returns -1 once the queue is exhausted.
		const int32 Index = SharedView.ClaimNextIndex();
		if (Index < 0)
		{
			break;
		}
		check(Index < TotalEntries);

		HRESULT CompileHr = E_FAIL;
		D3D12_COMPILER_CACHE_GROUP_KEY  GroupKey   = {};
		D3D12_PIPELINE_STATE_STREAM_DESC StreamDesc = {};
		uint32 EntryVersion = 0;

		const uint8* KeyPtr  = nullptr;
		uint32       KeySize = 0;
		if (SharedView.BuildStreamForCompile(Index, StreamScratch, InputElementsScratch,
				KeyPtr, KeySize, EntryVersion))
		{
			GroupKey.pKey    = KeyPtr;
			GroupKey.KeySize = KeySize;
			StreamDesc.SizeInBytes = StreamScratch.Num();
			StreamDesc.pPipelineStateSubobjectStream = StreamScratch.GetData();
			CompileHr = Ctx.Compiler->CompilePipelineState(&GroupKey, EntryVersion, &StreamDesc);
		}
		else
		{
			// Malformed entry (missing required blobs); surface through the .fail file.
			CompileHr = E_INVALIDARG;
		}

		if (SUCCEEDED(CompileHr))
		{
			SharedView.IncrementCompiled();
		}
		else
		{
			SharedView.IncrementFailed();
			SharedView.RecordFailure((uint32)Index, (int32)CompileHr);
		}
	}

	Ctx.Shutdown();
	UnmapShared();
	return 0;
}

};
