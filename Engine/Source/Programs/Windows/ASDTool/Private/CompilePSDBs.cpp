// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ASDToolCommands.h"

#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

#include "SODBFile.h"
#include "SODBSharedRegion.h"
#include "ASDToolUtil.h"
#include "ASDCompression.h"
#include "ASDSqlUtils.h"
#include "ASDD3D12Utils.h"
#include "ASDCompileJobList.h"
#include "ASDCacheKey.h"
#include "PSDBFile.h"

#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"

// DDC headers for the cache phases.
#include "DerivedDataCache.h"
#include "DerivedDataCacheKey.h"
#include "DerivedDataCachePolicy.h"
#include "DerivedDataCacheRecord.h"
#include "DerivedDataRequestOwner.h"
#include "DerivedDataRequestTypes.h"
#include "DerivedDataValueId.h"

#include "Async/Async.h"
#include "Async/ParallelFor.h"
#include "Containers/SharedString.h"

#include "Modules/ModuleManager.h"

namespace ASDTool
{

//--------------------------------------------------------------------------------------------------
// Command-line arguments
//--------------------------------------------------------------------------------------------------

// Dispatcher command-line args.
struct FCompilePSDBsArgs
{
	FString JobListFile;
	int32   JobIndex          = INDEX_NONE;
	bool    bUseCompilerExe   = false;     // Compile via D3D12StateObjectCompiler.exe instead of spawning workers
	bool    bNoCompress       = false;     // Skip Kraken compression of the output PSDB (local debug only)
	int32   NumWorkers        = 0;         // 0 = auto (all hardware cores)
	int32   DDCPutBatchSize   = -1;        // -1 = single batch (all PSOs in one Cache.Put); N>=1 chunks per N records (debug knob)
};

//--------------------------------------------------------------------------------------------------
// Exe compilation
//--------------------------------------------------------------------------------------------------

/** Compile the job via D3D12StateObjectCompiler.exe. */
static bool CompileWithExe(
	const ASDCore::FASDCompileJobCommon& Common,
	const ASDCore::FASDCompileJobItem&   Job)
{
	UE_LOGF(LogASDTool, Display, "=== Compiling PSDB (EXE): %ls | ABI %llu | %ls ===",
		*Job.AdapterFamily, Job.ABI, *Job.SODBName);

	const FString CompilerExe = FindAgilitySDKFile(TEXT("D3D12StateObjectCompiler.exe"));
	if (CompilerExe.IsEmpty())
	{
		UE_LOGF(LogASDTool, Error, "D3D12StateObjectCompiler.exe not found in the AgilitySDK drop.");
		return false;
	}

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Job.OutputPath), true);

	// D3D12StateObjectCompiler.exe reads SQLite directly and can't consume our compressed header.
	// Decompress on disk; idempotent (no-op when already uncompressed) so subsequent runs are free.
	if (!ASDCore::DecompressFileInPlace(Job.SODBPath, ASDCore::SODBCompressedMagic))
	{
		UE_LOGF(LogASDTool, Error, "Failed to decompress SODB in place for EXE compile: %ls", *Job.SODBPath);
		return false;
	}

	const FString Args = FString::Printf(
		TEXT("compile \"%s\" \"%s\" --plugin \"%s\" --adapter-family \"%s\" --abi %llu --name \"%s\" --exe-filename \"%s\" --engine \"%s\""),
		*Job.SODBPath, *Job.OutputPath, *Job.PluginDLL,
		*Job.AdapterFamily, Job.ABI, *Common.AppName, *Common.ExeFilename, *Common.EngineName);

	FString Output;
	const int32 ExitCode = RunProcess(CompilerExe, Args, Output, true);
	if (ExitCode != 0)
	{
		UE_LOGF(LogASDTool, Error, "  FAILED [%ls, ABI %llu, %ls] exit code %d",
			*Job.AdapterFamily, Job.ABI, *Job.SODBName, ExitCode);
		return false;
	}
	return true;
}



/** Per-worker bookkeeping owned by CompileWithProcesses. No threads, no IPC handles --
 *  workers communicate with the coordinator entirely through the shared SODB region. */
struct FWorkerHandler
{
	int32       WorkerIndex = INDEX_NONE;
	FString     OutputPath;     // Where this worker writes its per-process PSDB
	FProcHandle Process;
};

//--------------------------------------------------------------------------------------------------
// DDC cache phases. CompileWithProcesses runs them inline:
//   0   compute per-PSO cache keys
//   1   batched DDC.Get(Query|SkipData) -> hit/miss bitset
//   2a  batched DDC.Get(hits, full data) -> TArray<FPSDBEntry>
//   2b  spawn workers (existing path) for the misses
//   3   read worker shards, batched DDC.Put for new entries, write merged PSDB
//--------------------------------------------------------------------------------------------------

static void ComputeCacheKeysParallel(
	const TArray<FSODBEntry>&                 SODBEntries,
	const FIoHash&                            GlobalInputHash,
	TArray<UE::DerivedData::FCacheKey>&       OutKeys)
{
	OutKeys.SetNum(SODBEntries.Num());
	ParallelFor(SODBEntries.Num(), [&](int32 i)
	{
		OutKeys[i] = ComposePSODecCacheKey(GlobalInputHash, SODBEntries[i]);
	});
}

/** Existence check via Query|SkipData. OutIsHit is parallel to Keys; OutNumHits = popcount. */
static bool ExistenceCheck(
	TConstArrayView<UE::DerivedData::FCacheKey> Keys,
	TArray<bool>&                               OutIsHit,
	int32&                                      OutNumHits)
{
	using namespace UE::DerivedData;

	OutIsHit.Init(false, Keys.Num());
	OutNumHits = 0;

	if (Keys.IsEmpty())
	{
		return true;
	}

	ICache* Cache = TryGetCache();
	if (!Cache)
	{
		UE_LOG(LogASDTool, Warning, TEXT("DDC: cache not available, skipping cache lookups"));
		return false;
	}

	static const UE::FSharedString RequestName(TEXTVIEW("ASDPSDB.Exists"));

	TArray<FCacheGetRequest> Requests;
	Requests.Reserve(Keys.Num());
	for (int32 i = 0; i < Keys.Num(); ++i)
	{
		FCacheGetRequest R;
		R.Name     = RequestName;
		R.Key      = Keys[i];
		R.Policy   = FCacheRecordPolicy(ECachePolicy::Query | ECachePolicy::SkipData | ECachePolicy::SkipMeta);
		R.UserData = (uint64)i;
		Requests.Add(MoveTemp(R));
	}

	// EPriority::Blocking: we Wait() right after, so let DDC do work on this thread instead
	// of always offloading to workers.
	FRequestOwner Owner(EPriority::Blocking);
	FThreadSafeCounter Hits(0);

	Cache->Get(Requests, Owner, [&OutIsHit, &Hits](FCacheGetResponse&& Response)
	{
		const int32 i = (int32)Response.UserData;
		if (Response.Status == EStatus::Ok)
		{
			OutIsHit[i] = true;
			Hits.Increment();
		}
	});

	Owner.Wait();
	OutNumHits = Hits.GetValue();
	return true;
}

//--------------------------------------------------------------------------------------------------
// CompileWithProcesses building blocks
//
// The orchestrator (CompileWithProcesses) is intentionally thin: it builds a plan, kicks the DDC
// fetch on a worker task, drives the worker-process compile inline, then merges both streams into
// a single PSDB. Each step below owns one concrete responsibility.
//--------------------------------------------------------------------------------------------------

/** Output of PlanCompileJob: everything CompileWithProcesses needs to know after DDC phases 0+1. */
struct FCompilePlan
{
	// Hit-only cache keys, ready to feed into FetchCachedEntriesFromDDC.
	TArray<UE::DerivedData::FCacheKey>              CachedKeys;
	// 8-byte SODB key -> cache key for the misses. Lets us recover the cache key for any
	// worker-emitted shard entry by looking up its GroupKey prefix.
	TMap<TArray<uint8>, UE::DerivedData::FCacheKey> MissSodbKeyToCacheKey;
	// SODB entries that need to be compiled (the misses).
	TArray<FSODBEntry>                              MissEntries;
	int32 NumTotalPSOs = 0;
	int32 NumHits      = 0;
	int32 NumMisses    = 0;
	bool  bCacheEnabled = false;
};

/** Read SODB entries; run DDC phases 0 (key compute) + 1 (existence check); split into hits/misses. */
static bool PlanCompileJob(
	const ASDCore::FASDCompileJobCommon& Common,
	const ASDCore::FASDCompileJobItem&   Job,
	FCompilePlan&                        OutPlan)
{
	TArray<FSODBEntry> SODBEntries;
	if (!ReadSODBEntries(Job.SODBPath, SODBEntries))
	{
		UE_LOGF(LogASDTool, Error, "Failed to read SODB entries from: %ls", *Job.SODBPath);
		return false;
	}
	if (SODBEntries.IsEmpty())
	{
		UE_LOGF(LogASDTool, Error, "  No SODB entries available for: %ls", *Job.SODBName);
		return false;
	}

	OutPlan.NumTotalPSOs  = SODBEntries.Num();
	OutPlan.NumMisses     = SODBEntries.Num();

	// DDC caching is opt-in via Common.bUseDDCCache
	if (Common.bUseDDCCache)
	{
		// GetCache() loads the DerivedDataCache module on first call and returns a non-null
		// reference, so the existence of the cache is implied by reaching this branch.
		UE::DerivedData::GetCache();
		OutPlan.bCacheEnabled = true;
	}
	else
	{
		OutPlan.bCacheEnabled = false;
	}

	if (!OutPlan.bCacheEnabled)
	{
		OutPlan.MissEntries = MoveTemp(SODBEntries);
		return true;
	}

	const double CachePhase0Start = FPlatformTime::Seconds();
	const FIoHash GlobalInputHash = ComputeGlobalInputHash(Common, Job);
	if (GlobalInputHash.IsZero())
	{
		UE_LOGF(LogASDTool, Warning,
			"  DDC: global input hash unavailable, falling back to full compile (no cache)");
		OutPlan.bCacheEnabled = false;
		OutPlan.MissEntries   = MoveTemp(SODBEntries);
		return true;
	}

	TArray<UE::DerivedData::FCacheKey> AllKeys;       // parallel to SODBEntries
	ComputeCacheKeysParallel(SODBEntries, GlobalInputHash, AllKeys);
	const double CachePhase0Sec = FPlatformTime::Seconds() - CachePhase0Start;

	const double CachePhase1Start = FPlatformTime::Seconds();
	TArray<bool> IsHit;
	ExistenceCheck(AllKeys, IsHit, OutPlan.NumHits);
	const double CachePhase1Sec = FPlatformTime::Seconds() - CachePhase1Start;

	OutPlan.NumMisses = SODBEntries.Num() - OutPlan.NumHits;
	UE_LOGF(LogASDTool, Display,
		"  DDC: %d / %d cache hits (%.1f%%) -- keys %.2fs, query %.2fs",
		OutPlan.NumHits, SODBEntries.Num(),
		SODBEntries.Num() > 0 ? (100.0 * OutPlan.NumHits / SODBEntries.Num()) : 0.0,
		CachePhase0Sec, CachePhase1Sec);

	// Build the hit-only key list for the fetch task, and split misses into MissEntries
	// while capturing each miss's cache key for the Phase 3 puts.
	OutPlan.CachedKeys.Reserve(OutPlan.NumHits);
	OutPlan.MissEntries.Reserve(OutPlan.NumMisses);
	OutPlan.MissSodbKeyToCacheKey.Reserve(OutPlan.NumMisses);
	for (int32 i = 0; i < SODBEntries.Num(); ++i)
	{
		if (IsHit[i])
		{
			OutPlan.CachedKeys.Add(AllKeys[i]);
		}
		else
		{
			OutPlan.MissSodbKeyToCacheKey.Add(SODBEntries[i].Key, AllKeys[i]);
			OutPlan.MissEntries.Add(MoveTemp(SODBEntries[i]));
		}
	}

	return true;
}

/** Build the FPSDBMetadata once from Common/Job. */
static FPSDBMetadata BuildJobMetadata(
	const ASDCore::FASDCompileJobCommon& Common,
	const ASDCore::FASDCompileJobItem&   Job)
{
	FPSDBMetadata Metadata;
	Metadata.AppName    = Common.AppName;
	Metadata.ExePath    = Common.ExeFilename;
	Metadata.EngineName = Common.EngineName;
	Metadata.Abi        = Job.ABI;
	Metadata.Family     = Job.AdapterFamily;
	return Metadata;
}

/** Phase 2a: batched DDC.Get of full payloads for the hits. Decodes into OutEntries; returns count. */
static int32 FetchCachedEntriesFromDDC(
	TConstArrayView<UE::DerivedData::FCacheKey> CachedKeys,
	TArray<FPSDBEntry>&                         OutEntries)
{
	using namespace UE::DerivedData;

	if (CachedKeys.IsEmpty())
	{
		return 0;
	}

	ICache* Cache = TryGetCache();
	if (!Cache)
	{
		return 0;
	}

	TArray<FCacheGetRequest> Requests;
	Requests.Reserve(CachedKeys.Num());
	for (int32 i = 0; i < CachedKeys.Num(); ++i)
	{
		FCacheGetRequest R;
		R.Name     = TEXTVIEW("ASDPSDB.Get");
		R.Key      = CachedKeys[i];
		R.Policy   = FCacheRecordPolicy(ECachePolicy::Default);
		R.UserData = (uint64)i;
		Requests.Add(MoveTemp(R));
	}

	FRequestOwner Owner(EPriority::Normal);
	FCriticalSection Lock;
	int32 NumDecoded = 0;

	Cache->Get(Requests, Owner, [&Lock, &OutEntries, &NumDecoded](FCacheGetResponse&& Response)
	{
		if (Response.Status != EStatus::Ok)
		{
			return;
		}
		FPSDBEntry Pso;
		if (!DecodeCacheRecord(Response.Record, Pso))
		{
			return;
		}
		FScopeLock SL(&Lock);
		OutEntries.Add(MoveTemp(Pso));
		++NumDecoded;
	});

	Owner.Wait();
	return NumDecoded;
}

//--------------------------------------------------------------------------------------------------
// CompileMissesViaWorkers internals
//--------------------------------------------------------------------------------------------------

/** RAII wrapper around the named shared SODB region + serialized payload + coordinator view.
 *  Maps on Open(), unmaps in destructor. CompileMissesViaWorkers holds one of these on the stack. */
class FSharedSODBRegion
{
public:
	~FSharedSODBRegion()
	{
		if (Region)
		{
			FPlatformMemory::UnmapNamedSharedMemoryRegion(Region);
			Region = nullptr;
		}
	}

	/** Allocate the named region, serialize SODBEntries into it, and bind the coordinator view. */
	bool Open(TArray<FSODBEntry>& SODBEntries)
	{
		const double SerializeStart = FPlatformTime::Seconds();
		SharedSize = FSODBSharedRegionWriter::ComputeRequiredSize(SODBEntries);
		// MapNamedSharedMemoryRegion only skips the Global\ namespace (avoids needing
		// SeCreateGlobalPrivilege) when the name is EGuidFormats::DigitsWithHyphensInBraces.
		SharedName = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensInBraces);

		Region = FPlatformMemory::MapNamedSharedMemoryRegion(
			SharedName,
			/*bCreate=*/true,
			FPlatformMemory::ESharedMemoryAccess::Read | FPlatformMemory::ESharedMemoryAccess::Write,
			(SIZE_T)SharedSize);
		if (!Region)
		{
			UE_LOGF(LogASDTool, Error, "Failed to map named shared memory region '%ls' (%llu bytes).",
				*SharedName, (unsigned long long)SharedSize);
			return false;
		}

		if (!FSODBSharedRegionWriter::Serialize(SODBEntries, Region->GetAddress(), Region->GetSize()))
		{
			UE_LOGF(LogASDTool, Error, "FSODBSharedRegionWriter::Serialize failed.");
			return false;
		}

		// Coordinator no longer needs the in-process FSODBEntry copies -- workers read straight
		// out of shared memory.
		SODBEntries.Empty();

		if (!CoordView.Open(Region->GetAddress(), Region->GetSize()))
		{
			UE_LOGF(LogASDTool, Error, "Coordinator failed to open shared SODB view.");
			return false;
		}

		const double SerializeSeconds = FPlatformTime::Seconds() - SerializeStart;
		UE_LOGF(LogASDTool, Display,
			"  Shared SODB: published %.1f MB to '%ls' in %.2f s",
			(double)SharedSize / (1024.0 * 1024.0), *SharedName, SerializeSeconds);

		return true;
	}

	const FString&   Name() const { return SharedName; }
	uint64           Size() const { return SharedSize; }
	FSODBSharedView& View()       { return CoordView;  }

private:
	FString                              SharedName;
	uint64                               SharedSize = 0;
	FPlatformMemory::FSharedMemoryRegion* Region    = nullptr;
	FSODBSharedView                      CoordView;
};

/** Wipe + recreate the per-job temp directory used for worker shard PSDBs. */
static void PrepareTempDir(const FString& TempBaseDir)
{
	if (IFileManager::Get().DirectoryExists(*TempBaseDir))
	{
		IFileManager::Get().DeleteDirectory(*TempBaseDir, false, true);
	}
	IFileManager::Get().MakeDirectory(*TempBaseDir, true);
}

/** Forcibly terminate + reap any workers we've already spawned. Used by the spawn loop's
 *  partial-failure path -- without this, a partial-spawn failure leaves the already-running
 *  workers orphaned: they keep claiming PSO indices and writing per-worker PSDBs that nobody
 *  will merge, burning CPU for minutes after the dispatcher has already returned failure. */
static void TerminateAllWorkers(TArray<TUniquePtr<FWorkerHandler>>& Handlers)
{
	for (TUniquePtr<FWorkerHandler>& H : Handlers)
	{
		if (H->Process.IsValid())
		{
			FPlatformProcess::TerminateProc(H->Process, /*KillTree=*/false);
			FPlatformProcess::WaitForProc(H->Process);
			FPlatformProcess::CloseProc(H->Process);
		}
	}
	Handlers.Reset();
}

/** Spawn NumWorkers child ASDTool processes, each pointed at the shared SODB region. */
static bool SpawnWorkers(
	const FCompilePSDBsArgs&             Args,
	const FString&                       TempBaseDir,
	const FString&                       SharedSODBName,
	uint64                               SharedSODBSize,
	int32                                NumWorkers,
	TArray<TUniquePtr<FWorkerHandler>>&  OutHandlers)
{
	OutHandlers.Reserve(NumWorkers);

	const FString ExePath = FPlatformProcess::ExecutablePath();
	if (ExePath.IsEmpty())
	{
		UE_LOGF(LogASDTool, Error, "Could not locate own executable path for worker spawn.");
		return false;
	}

	const double SpawnStartTime = FPlatformTime::Seconds();

	for (int32 i = 0; i < NumWorkers; ++i)
	{
		TUniquePtr<FWorkerHandler> H = MakeUnique<FWorkerHandler>();
		H->WorkerIndex = i;
		H->OutputPath  = TempBaseDir / FString::Printf(TEXT("worker_%d.psdb"), i);

		const FString WorkerArgs = FString::Printf(
			TEXT("compilepsdbworker -JobListFile=\"%s\" -JobIndex=%d")
			TEXT(" -WorkerOutput=\"%s\" -SharedSODBName=\"%s\" -SharedSODBSize=%llu"),
			*Args.JobListFile, Args.JobIndex,
			*H->OutputPath, *SharedSODBName, (unsigned long long)SharedSODBSize);

		uint32 ChildProcessId = 0;
		H->Process = FPlatformProcess::CreateProc(
			*ExePath,
			*WorkerArgs,
			/*bLaunchDetached=*/false,
			/*bLaunchHidden=*/true,
			/*bLaunchReallyHidden=*/true,
			&ChildProcessId,
			/*PriorityModifier=*/0,
			/*OptionalWorkingDirectory=*/nullptr,
			/*PipeWriteChild=*/nullptr,
			/*PipeReadChild=*/nullptr);

		if (!H->Process.IsValid())
		{
			UE_LOGF(LogASDTool, Error, "Failed to spawn worker %d; terminating %d already-spawned workers.",
				i, OutHandlers.Num());
			TerminateAllWorkers(OutHandlers);
			return false;
		}

		OutHandlers.Add(MoveTemp(H));
	}

	const double SpawnSeconds = FPlatformTime::Seconds() - SpawnStartTime;
	UE_LOGF(LogASDTool, Display, "  Spawned %d workers in %.2f s", NumWorkers, SpawnSeconds);
	return true;
}

/** Poll until every worker has exited (or the timeout fires). Returns true on clean drain,
 *  false on timeout (caller terminates remaining workers). DispatchSeconds out-param captures
 *  the elapsed wall-clock for downstream throughput stats. */
static bool PollUntilDone(
	TConstArrayView<TUniquePtr<FWorkerHandler>> Handlers,
	FSODBSharedView&                            CoordView,
	int32                                       TotalPSOs,
	double&                                     OutDispatchSeconds)
{
	const double DispatchStartTime = FPlatformTime::Seconds();
	constexpr double DispatchTimeoutSeconds = 30.0 * 60.0;  // 30 min hard cap; abort hung workers
	uint32 LastProgress = 0;
	for (;;)
	{
		bool bAnyAlive = false;
		for (const TUniquePtr<FWorkerHandler>& H : Handlers)
		{
			if (H->Process.IsValid() && FPlatformProcess::IsProcRunning(H->Process))
			{
				bAnyAlive = true;
				break;
			}
		}

		const uint32 NumCompiledNow = CoordView.GetCompiledCount();
		// Round down to a 500-PSO milestone so we don't double-log the same boundary.
		const uint32 ProgressMilestone = (NumCompiledNow / 500) * 500;
		if (ProgressMilestone > LastProgress && ProgressMilestone > 0)
		{
			UE_LOGF(LogASDTool, Display, "    Progress: %u / %d compiled", ProgressMilestone, TotalPSOs);
			LastProgress = ProgressMilestone;
		}

		if (FPlatformTime::Seconds() - DispatchStartTime > DispatchTimeoutSeconds)
		{
			UE_LOGF(LogASDTool, Error,
				"Compile dispatch exceeded %.0f s (%u / %d compiled, %u failed); terminating workers.",
				DispatchTimeoutSeconds, NumCompiledNow, TotalPSOs, CoordView.GetFailedCount());
			OutDispatchSeconds = FPlatformTime::Seconds() - DispatchStartTime;
			return false;
		}

		if (!bAnyAlive)
		{
			break;
		}
		FPlatformProcess::Sleep(0.25f);
	}

	OutDispatchSeconds = FPlatformTime::Seconds() - DispatchStartTime;
	return true;
}

struct FWorkerHarvestStats
{
	int32 NumExited     = 0;
	int32 NumFailedExit = 0;
};

/** WaitForProc + GetProcReturnCode on each worker; scrape any .err sentinel files. */
static FWorkerHarvestStats HarvestExits(TArray<TUniquePtr<FWorkerHandler>>& Handlers)
{
	FWorkerHarvestStats Stats;
	for (TUniquePtr<FWorkerHandler>& H : Handlers)
	{
		if (!H->Process.IsValid())
		{
			continue;
		}
		FPlatformProcess::WaitForProc(H->Process);
		int32 ExitCode = 0;
		FPlatformProcess::GetProcReturnCode(H->Process, &ExitCode);
		FPlatformProcess::CloseProc(H->Process);
		++Stats.NumExited;
		if (ExitCode != 0)
		{
			++Stats.NumFailedExit;
			const FString ErrPath = H->OutputPath + TEXT(".err");
			FString ErrMsg;
			if (FFileHelper::LoadFileToString(ErrMsg, *ErrPath))
			{
				UE_LOGF(LogASDTool, Warning, "  Worker %d exited with code %d: %ls",
					H->WorkerIndex, ExitCode, *ErrMsg);
			}
			else
			{
				UE_LOGF(LogASDTool, Warning, "  Worker %d exited with code %d (no .err file)",
					H->WorkerIndex, ExitCode);
			}
		}
	}
	return Stats;
}

/** Aggregate dispatch throughput + write the .fail file (one line per record). PSO indices are
 *  stable across runs (SODB read order is deterministic), so the .fail file can be fed straight
 *  into `compilepso -FailFile=...` for an in-debugger repro. */
static void ReportStatsAndWriteFailFile(
	const ASDCore::FASDCompileJobItem& Job,
	FSODBSharedView&                   CoordView,
	const FWorkerHarvestStats&         Harvest,
	int32                              TotalPSOs,
	int32                              NumWorkers,
	double                             DispatchSeconds)
{
	const int32 NumCompiled  = (int32)CoordView.GetCompiledCount();
	const int32 NumFailed    = (int32)CoordView.GetFailedCount();
	const int32 NumProcessed = NumCompiled + NumFailed;

	// Aggregate throughput across all worker processes for the dispatch phase. Coarse
	// "effective" per-PSO number rather than the actual CompilePipelineState cost.
	const double PSOsPerSecond  = (DispatchSeconds > 0.0) ? (double)NumProcessed / DispatchSeconds : 0.0;
	const double PerWorkerAvgMs = (NumProcessed > 0)
		? (DispatchSeconds * 1000.0 * (double)NumWorkers) / (double)NumProcessed
		: 0.0;

	UE_LOGF(LogASDTool, Display,
		"  Process compile done: %d compiled, %d failed (%d processed) in %.1f s | %d workers | %.1f PSO/s | %.1f ms/PSO/worker",
		NumCompiled, NumFailed, NumProcessed, DispatchSeconds, NumWorkers, PSOsPerSecond, PerWorkerAvgMs);
	if (Harvest.NumFailedExit > 0)
	{
		UE_LOGF(LogASDTool, Warning, "  %d / %d workers exited non-zero", Harvest.NumFailedExit, Harvest.NumExited);
	}

	// Surface ghost PSOs: indices that were claimed via NextIndex.fetch_add but never reached
	// IncrementCompiled or IncrementFailed -- typically because the worker that claimed them
	// was killed mid-compile (segfault inside the IHV plugin, OOM, etc.). NumProcessed <
	// TotalPSOs means real work was lost; the .fail file won't show these.
	const int32 NumMissing = TotalPSOs - NumProcessed;
	if (NumMissing > 0)
	{
		UE_LOGF(LogASDTool, Warning,
			"  %d PSO(s) claimed by a worker but never reported back -- likely a worker crashed mid-compile",
			NumMissing);
	}

	if (NumFailed > 0)
	{
		TArray<FSODBSharedFailureRecord> FailureRecords;
		const uint32 NumRecorded = CoordView.GetFailureRecords(FailureRecords);
		const bool   bOverflow   = ((uint32)NumFailed > NumRecorded);

		// Write the .fail file (one line per record). Bounded -- if the worker queue had more
		// failures than the in-memory cap, an overflow note is appended at the end.
		const FString FailPath = Job.OutputPath + TEXT(".fail");
		FString FailContent;
		FailContent.Reserve(NumRecorded * 48);
		for (const FSODBSharedFailureRecord& R : FailureRecords)
		{
			FailContent += FString::Printf(TEXT("index=%u hresult=0x%08X\n"), R.PSOIndex, R.HResult);
		}
		if (bOverflow)
		{
			FailContent += FString::Printf(
				TEXT("# %d additional failures beyond the in-memory cap of %u were dropped from this list (real total: %d)\n"),
				NumFailed - (int32)NumRecorded, (uint32)SODB_MAX_FAILURE_RECORDS, NumFailed);
		}
		FFileHelper::SaveStringToFile(FailContent, *FailPath);

		// Surface the first few in the log -- enough to spot a pattern, bounded so we don't
		// drown the dispatcher's output on a catastrophic run.
		constexpr int32 LogPreviewMax = 16;
		const int32 PreviewCount = FMath::Min((int32)NumRecorded, LogPreviewMax);
		UE_LOGF(LogASDTool, Warning, "  %d PSO compile failures (full list: %ls)", NumFailed, *FailPath);
		for (int32 i = 0; i < PreviewCount; ++i)
		{
			UE_LOGF(LogASDTool, Warning, "    PSO %u: HRESULT 0x%08X",
				FailureRecords[i].PSOIndex, FailureRecords[i].HResult);
		}
		if ((int32)NumRecorded > PreviewCount)
		{
			UE_LOGF(LogASDTool, Warning, "    ... %d more in %ls",
				(int32)NumRecorded - PreviewCount, *FailPath);
		}
		if (bOverflow)
		{
			UE_LOGF(LogASDTool, Warning,
				"    %d additional failures not recorded individually (cap by SODB_MAX_FAILURE_RECORDS).",
				NumFailed - (int32)NumRecorded);
		}
	}
}

/** Phase 3: read each worker's shard PSDB, accumulate FPSDBEntry[] and DDC put requests, and
 *  validate metadata against the expected job metadata. Returns false on any shard read failure
 *  (caller preserves the temp dir as a diagnostic aid in that case). */
static bool ReadShardsAndBuildPuts(
	TConstArrayView<TUniquePtr<FWorkerHandler>>             Handlers,
	const FPSDBMetadata&                                    ExpectedMetadata,
	const TMap<TArray<uint8>, UE::DerivedData::FCacheKey>&  MissSodbKeyToCacheKey,
	bool                                                    bCacheEnabled,
	TArray<FPSDBEntry>&                                     OutCompiledEntries,
	TArray<UE::DerivedData::FCachePutRequest>&              OutPutRequests)
{
	bool bAllOk = true;

	// Diagnostics for the GroupKey -> cache-key remap below. A spike in NumUnmapped means the
	// IHV plugin changed how it lays out groupkeys.key and the 8-byte-prefix assumption no
	// longer holds -- caching silently stops working, so we surface it loudly after the loop.
	int32         NumMapped            = 0;
	int32         NumUnmapped          = 0;
	int32         FirstUnmappedNumBytes = 0;
	TArray<uint8> FirstUnmappedGroupKey;

	for (const TUniquePtr<FWorkerHandler>& H : Handlers)
	{
		const FString& ShardPath = H->OutputPath;
		if (!FPaths::FileExists(ShardPath))
		{
			continue;
		}

		FPSDBMetadata     ShardMeta;
		TArray<FPSDBEntry> ShardEntries;
		if (!ReadPSDBEntries(ShardPath, EPSDBBackend::Sql, ShardMeta, ShardEntries))
		{
			UE_LOGF(LogASDTool, Warning, "  ReadPSDBEntries failed for shard: %ls", *ShardPath);
			bAllOk = false;
			continue;
		}

		// Metadata option C: shards must agree with the job's expected metadata. Mismatches
		// are warnings, not fatal -- the canonical metadata still comes from ExpectedMetadata.
		if (ShardMeta.AppName    != ExpectedMetadata.AppName ||
			ShardMeta.ExePath    != ExpectedMetadata.ExePath ||
			ShardMeta.EngineName != ExpectedMetadata.EngineName ||
			ShardMeta.Abi        != ExpectedMetadata.Abi ||
			ShardMeta.Family     != ExpectedMetadata.Family)
		{
			UE_LOGF(LogASDTool, Warning,
				"  Shard metadata mismatch in %ls -- using job metadata as canonical",
				*ShardPath);
		}

		// Recover the cache key for each shard entry from the leading 8 bytes of its GroupKey,
		// which (for every IHV plugin seen to date) carry the SODB key that seeded the compile.
		// This is an IHV-layout assumption, not a contract -- if a future plugin lays the key
		// out differently the lookup fails; we count those and error out (but continue) after
		// the loop so the regression is diagnosable rather than a silent loss of caching.
		if (bCacheEnabled)
		{
			for (const FPSDBEntry& Pso : ShardEntries)
			{
				bool bMapped = false;
				if (Pso.GroupKey.Num() >= 8)
				{
					TArray<uint8> SodbKey;
					SodbKey.SetNumUninitialized(8);
					FMemory::Memcpy(SodbKey.GetData(), Pso.GroupKey.GetData(), 8);

					if (const UE::DerivedData::FCacheKey* CacheKeyPtr = MissSodbKeyToCacheKey.Find(SodbKey))
					{
						// BuildCacheRecord requires ValueKeys/Types/Values to be the same length;
						// DecodeCacheRecord rejects any record where they aren't. 
						if (Pso.ValueKeys.Num() != Pso.Types.Num() || Pso.Types.Num() != Pso.Values.Num())
						{
							UE_LOGF(LogASDTool, Warning,
								"  DDC: skipping Put for a shard entry with mismatched arrays "
								"(vk=%d types=%d values=%d) in %ls",
								Pso.ValueKeys.Num(), Pso.Types.Num(), Pso.Values.Num(), *ShardPath);
						}
						else
						{
							OutPutRequests.Add(UE::DerivedData::FCachePutRequest
							{
								/*Name    */ UE::FSharedString(TEXTVIEW("ASDPSDB.Put")),
								/*Record  */ BuildCacheRecord(*CacheKeyPtr, Pso),
								/*Policy  */ UE::DerivedData::FCacheRecordPolicy(UE::DerivedData::ECachePolicy::Default),
								/*UserData*/ 0
							});
							bMapped = true;
						}
					}
				}

				if (bMapped)
				{
					++NumMapped;
				}
				else
				{
					++NumUnmapped;
					if (NumUnmapped == 1)
					{
						FirstUnmappedNumBytes = Pso.GroupKey.Num();
						FirstUnmappedGroupKey = Pso.GroupKey;
					}
				}
			}
		}

		OutCompiledEntries.Append(MoveTemp(ShardEntries));
	}

	if (bCacheEnabled && NumUnmapped > 0)
	{
		// Hex-preview the first unmapped GroupKey (bounded) so a layout change is obvious.
		FString HexPreview;
		const int32 PreviewBytes = FMath::Min(FirstUnmappedGroupKey.Num(), 16);
		for (int32 i = 0; i < PreviewBytes; ++i)
		{
			HexPreview += FString::Printf(TEXT("%02x"), FirstUnmappedGroupKey[i]);
		}

		UE_LOGF(LogASDTool, Error,
			"  DDC: %d / %d compiled PSO(s) could not be mapped back to a cache key and will NOT "
			"be cached -- the GroupKey -> SODB-key layout assumption may have changed. First "
			"unmapped GroupKey: %d bytes [%ls]",
			NumUnmapped, NumMapped + NumUnmapped, FirstUnmappedNumBytes, *HexPreview);
	}

	return bAllOk;
}

/** Fire DDC.Put batches without waiting. FRequestBarrier is required by FRequestOwner's contract
 *  for any request after the first, and is RAII-scoped per Put. BatchSize -1 = one Put carrying
 *  every request; N>=1 = ceil(Total/N) Puts of up to N records (debug knob; N=1 is what exposed
 *  the missing-barrier bug). */
static void DispatchDDCPuts(
	UE::DerivedData::ICache&                          Cache,
	TArray<UE::DerivedData::FCachePutRequest>&        PutRequests,
	UE::DerivedData::FRequestOwner&                   PutOwner,
	int32                                             DDCPutBatchSize)
{
	if (PutRequests.IsEmpty())
	{
		return;
	}

	const int32 BatchSize  = (DDCPutBatchSize < 0) ? PutRequests.Num() : DDCPutBatchSize;
	const int32 NumBatches = (PutRequests.Num() + BatchSize - 1) / BatchSize;
	UE_LOGF(LogASDTool, Display,
		"  Phase 3: dispatching DDC.Put for %d PSO(s) in %d batch(es) of up to %d",
		PutRequests.Num(), NumBatches, BatchSize);

	for (int32 Offset = 0; Offset < PutRequests.Num(); Offset += BatchSize)
	{
		const int32 Count = FMath::Min(BatchSize, PutRequests.Num() - Offset);
		UE::DerivedData::FRequestBarrier Barrier(PutOwner);
		Cache.Put(TArrayView<UE::DerivedData::FCachePutRequest>(PutRequests.GetData() + Offset, Count), PutOwner);
	}
}

/** Spawn workers, drive them to completion, harvest stats, read their shards into entries +
 *  DDC put requests, then dispatch the puts. Owns the temp dir, shared region, and PutOwner. */
static bool CompileMissesViaWorkers(
	const FCompilePSDBsArgs&                            Args,
	const ASDCore::FASDCompileJobItem&                  Job,
	TArray<FSODBEntry>&                                 MissEntries,
	const FPSDBMetadata&                                ExpectedMetadata,
	const TMap<TArray<uint8>, UE::DerivedData::FCacheKey>& MissSodbKeyToCacheKey,
	bool                                                bCacheEnabled,
	TArray<FPSDBEntry>&                                 OutCompiledEntries,
	UE::DerivedData::FRequestOwner&                     OutPutOwner)
{
	const int32   NumWorkers  = (Args.NumWorkers > 0) ? Args.NumWorkers : FPlatformMisc::NumberOfCoresIncludingHyperthreads();
	const int32   TotalPSOs   = MissEntries.Num();
	const FString TempBaseDir = FPaths::GetPath(Job.OutputPath) / TEXT(".tmp");

	PrepareTempDir(TempBaseDir);

	// Clean up TempBaseDir on every return path EXCEPT the merge-failure path, which
	// intentionally preserves per-worker PSDBs as a diagnostic aid.
	bool bPreserveTempDir = false;
	ON_SCOPE_EXIT { if (!bPreserveTempDir) { IFileManager::Get().DeleteDirectory(*TempBaseDir, false, true); } };

	UE_LOGF(LogASDTool, Display, "  Compiling %d PSOs across %d worker processes (per-process heap isolation)...",
		TotalPSOs, NumWorkers);

	// Publish SODB raw materials + atomic counters into a named shared region; kept mapped
	// until Region's destructor runs.
	FSharedSODBRegion Region;
	if (!Region.Open(MissEntries))
	{
		return false;
	}

	TArray<TUniquePtr<FWorkerHandler>> Handlers;
	if (!SpawnWorkers(Args, TempBaseDir, Region.Name(), Region.Size(), NumWorkers, Handlers))
	{
		return false;
	}

	double DispatchSeconds = 0.0;
	if (!PollUntilDone(Handlers, Region.View(), TotalPSOs, DispatchSeconds))
	{
		TerminateAllWorkers(Handlers);
		return false;
	}

	const FWorkerHarvestStats Harvest = HarvestExits(Handlers);
	ReportStatsAndWriteFailFile(Job, Region.View(), Harvest, TotalPSOs, NumWorkers, DispatchSeconds);

	// Phase 3: shard read + DDC put accumulation.
	UE::DerivedData::ICache* Cache = bCacheEnabled ? UE::DerivedData::TryGetCache() : nullptr;
	TArray<UE::DerivedData::FCachePutRequest> PutRequests;
	if (Cache)
	{
		PutRequests.Reserve(MissSodbKeyToCacheKey.Num());
	}

	const double Phase3Start = FPlatformTime::Seconds();
	const bool   bShardReadOk = ReadShardsAndBuildPuts(
		Handlers, ExpectedMetadata, MissSodbKeyToCacheKey, bCacheEnabled,
		OutCompiledEntries, PutRequests);

	const int32 NumCompiled = OutCompiledEntries.Num();
	const double Phase3Sec  = FPlatformTime::Seconds() - Phase3Start;
	UE_LOGF(LogASDTool, Display,
		"  Phase 3: read %d worker shards -> %d compiled PSOs in %.2fs",
		Handlers.Num(), NumCompiled, Phase3Sec);

	// Dispatch DDC.Put without waiting -- OutPutOwner is owned by the caller, which waits
	// on it after compression for network/Oodle overlap with the Kraken pass.
	if (Cache && !PutRequests.IsEmpty())
	{
		DispatchDDCPuts(*Cache, PutRequests, OutPutOwner, Args.DDCPutBatchSize);
	}

	if (!bShardReadOk)
	{
		UE_LOGF(LogASDTool, Warning, "  Phase 3 failed -- per-worker PSDBs preserved in: %ls", *TempBaseDir);
		bPreserveTempDir = true;
		return false;
	}

	return true;
}

//--------------------------------------------------------------------------------------------------
// CompileWithProcesses orchestrator
//--------------------------------------------------------------------------------------------------

/** Coordinator: plan the job (DDC phases 0/1), fetch hits + compile misses in parallel, merge
 *  into one PSDB. Phase 3's DDC.Put dispatch is moved out via OutPutOwner so the caller can
 *  Wait() after compression for network/Oodle overlap with the Kraken pass. */
static bool CompileWithProcesses(
	const FCompilePSDBsArgs&                            Args,
	const ASDCore::FASDCompileJobCommon&                Common,
	const ASDCore::FASDCompileJobItem&                  Job,
	UE::DerivedData::FRequestOwner&                     OutPutOwner)
{
	UE_LOGF(LogASDTool, Display, "=== Compiling PSDB (Processes): %ls | ABI %llu | %ls ===",
		*Job.AdapterFamily, Job.ABI, *Job.SODBName);

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Job.OutputPath), true);

	// Phase 0/1: plan -- read SODB, compute keys, existence check, split hits/misses.
	FCompilePlan Plan;
	if (!PlanCompileJob(Common, Job, Plan))
	{
		return false;
	}

	const FPSDBMetadata Metadata = BuildJobMetadata(Common, Job);

	// Phase 2a + 2b in parallel: DDC fetch of hits runs on a task while we drive the worker
	// processes for the misses on this thread.
	TArray<FPSDBEntry> CachedEntries;
	TFuture<int32> FetchFuture = Async(EAsyncExecution::TaskGraph, [&Plan, &CachedEntries]()
	{
		return FetchCachedEntriesFromDDC(Plan.CachedKeys, CachedEntries);
	});

	TArray<FPSDBEntry> CompiledEntries;
	bool bCompileOk = true;
	if (!Plan.MissEntries.IsEmpty())
	{
		bCompileOk = CompileMissesViaWorkers(
			Args, Job, Plan.MissEntries,
			Metadata, Plan.MissSodbKeyToCacheKey, Plan.bCacheEnabled,
			CompiledEntries, OutPutOwner);
	}

	const int32 NumDecoded = FetchFuture.Get();
	if (NumDecoded < Plan.NumHits)
	{
		// Decode-shortfall = best-effort + loud warning (locked design decision, option D).
		// If kASDCacheFormatVersion bumped, ALL hits should fail decode and self-heal next run.
		// If it's a real DecodeCacheRecord bug, hiding it under same-run retry would obscure it.
		UE_LOGF(LogASDTool, Warning,
			"  DDC: %d / %d hit record(s) failed to decode -- will be recompiled on next run",
			Plan.NumHits - NumDecoded, Plan.NumHits);
	}

	if (!bCompileOk)
	{
		return false;
	}

	// Merge + write: single write path. All-cached (MissEntries empty) falls through here too.
	TArray<FPSDBEntry> AllEntries = MoveTemp(CachedEntries);
	AllEntries.Append(MoveTemp(CompiledEntries));

	if (AllEntries.IsEmpty())
	{
		UE_LOGF(LogASDTool, Error, "  No PSO entries to write for: %ls", *Job.OutputPath);
		return false;
	}

	const bool bWriteOk = WritePSDBEntries(Job.OutputPath, EPSDBBackend::Sql, Metadata, AllEntries);
	if (!bWriteOk)
	{
		UE_LOGF(LogASDTool, Error, "  WritePSDBEntries failed: %ls", *Job.OutputPath);
		return false;
	}

	UE_LOGF(LogASDTool, Display,
		"  PSDB write done: %d PSO(s) -> %ls",
		AllEntries.Num(), *Job.OutputPath);
	return true;
}


//--------------------------------------------------------------------------------------------------
// Usage / arg parsing (dispatcher)
//--------------------------------------------------------------------------------------------------

static void PrintCompilePSDBsUsage()
{
	UE_LOGF(LogASDTool, Display, "compilepsdbs: compile a single job from a compile job list into a .psdb");
	UE_LOGF(LogASDTool, Display, "");
	UE_LOGF(LogASDTool, Display, "Use setupcompilejobs to produce the job list first.");
	UE_LOGF(LogASDTool, Display, "");
	UE_LOGF(LogASDTool, Display, "Required flags:");
	UE_LOGF(LogASDTool, Display, "    -JobListFile=<path>       Path to the job list JSON produced by setupcompilejobs");
	UE_LOGF(LogASDTool, Display, "    -JobIndex=<n>             Index of the job to run");
	UE_LOGF(LogASDTool, Display, "");
	UE_LOGF(LogASDTool, Display, "Optional flags:");
	UE_LOGF(LogASDTool, Display, "    -UseCompilerExe           Compile via D3D12StateObjectCompiler.exe (single-threaded, slow; debug fallback)");
	UE_LOGF(LogASDTool, Display, "    -NoCompress               Do not compress the output PSDB (compression is on by default)");
	UE_LOGF(LogASDTool, Display, "    -Workers=<n>              Number of worker processes (default: all hardware cores including hyperthreads)");
	UE_LOGF(LogASDTool, Display, "    -DDCPutBatchSize=<n>      DDC.Put chunk size for newly-compiled PSOs (default: -1 = single batch)");
	UE_LOGF(LogASDTool, Display, "    -Help                     Print this help message");
}

static bool ParseCompilePSDBsArgs(FCompilePSDBsArgs& OutArgs)
{
	const TCHAR* CmdLine = FCommandLine::Get();

	FParse::Value(CmdLine, TEXT("-JobListFile="), OutArgs.JobListFile);

	FString JobIndexStr;
	if (FParse::Value(CmdLine, TEXT("-JobIndex="), JobIndexStr))
	{
		OutArgs.JobIndex = FCString::Atoi(*JobIndexStr);
	}

	if (OutArgs.JobListFile.IsEmpty() || OutArgs.JobIndex == INDEX_NONE)
	{
		UE_LOGF(LogASDTool, Error, "compilepsdbs requires -JobListFile=<path> and -JobIndex=<N>. Run setupcompilejobs first.");
		PrintCompilePSDBsUsage();
		return false;
	}

	OutArgs.bUseCompilerExe = FParse::Param(CmdLine, TEXT("UseCompilerExe"));
	OutArgs.bNoCompress     = FParse::Param(CmdLine, TEXT("NoCompress"));

	FString WorkersStr;
	if (FParse::Value(CmdLine, TEXT("-Workers="), WorkersStr))
	{
		OutArgs.NumWorkers = FCString::Atoi(*WorkersStr);
	}
	else if (FParse::Value(CmdLine, TEXT("-Threads="), WorkersStr))
	{
		// Deprecated alias from the threaded-COM era. Some build scripts and cron jobs may
		// still pass -Threads=N; honor it with a warning so they keep working until updated.
		OutArgs.NumWorkers = FCString::Atoi(*WorkersStr);
		UE_LOGF(LogASDTool, Warning,
			"-Threads=%d is deprecated; use -Workers=%d instead. The flag is honored for now but will be removed.",
			OutArgs.NumWorkers, OutArgs.NumWorkers);
	}

	FString DDCPutBatchSizeStr;
	if (FParse::Value(CmdLine, TEXT("-DDCPutBatchSize="), DDCPutBatchSizeStr))
	{
		OutArgs.DDCPutBatchSize = FCString::Atoi(*DDCPutBatchSizeStr);
		if (OutArgs.DDCPutBatchSize == 0)
		{
			UE_LOGF(LogASDTool, Warning, "-DDCPutBatchSize=0 is invalid; treating as -1 (single batch).");
			OutArgs.DDCPutBatchSize = -1;
		}
	}

	return true;
}


//--------------------------------------------------------------------------------------------------
// compilepsdbs -- dispatcher entry point. Reads the job list, dispatches one entry through
// the EXE or process-pool path, optionally compresses the output.
//--------------------------------------------------------------------------------------------------

int32 CompilePSDBs()
{
	const TCHAR* CmdLine = FCommandLine::Get();

	if (FParse::Param(CmdLine, TEXT("h")) || FParse::Param(CmdLine, TEXT("help")))
	{
		PrintCompilePSDBsUsage();
		return 0;
	}

	const uint64 TotalStartCycles = FPlatformTime::Cycles64();

	// Parse args.
	FCompilePSDBsArgs Args;
	if (!ParseCompilePSDBsArgs(Args))
	{
		return 1;
	}

	// Load the job list and pick the requested entry.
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

	UE_LOGF(LogASDTool, Display,
		"compilepsdbs: job %d/%d, %ls ABI=%llu, output=%ls",
		Args.JobIndex, JobList.Jobs.Num(), *Job.AdapterFamily, Job.ABI, *Job.OutputPath);
	const TCHAR* PathLabel = Args.bUseCompilerExe ? TEXT("EXE") : TEXT("Processes (coordinator)");
	UE_LOGF(LogASDTool, Display, "Compile path: %ls", PathLabel);

	// Both paths produce a single-file PSDB at Job.OutputPath. The Processes path may use
	// PutOwner for in-flight DDC.Put work; we wait on it after compression. The owner is
	// always live -- if no Puts were dispatched it has no requests and Poll() returns true.
	bool bCompileSuccess;
	UE::DerivedData::FRequestOwner PutOwner(UE::DerivedData::EPriority::Normal);
	if (Args.bUseCompilerExe)
	{
		bCompileSuccess = CompileWithExe(Common, Job);
	}
	else
	{
		bCompileSuccess = CompileWithProcesses(Args, Common, Job, PutOwner);
	}

	// Compress in place. Default ON; -NoCompress skips. Runs in parallel with DDC.Put.
	const bool bShouldCompress = bCompileSuccess && !Args.bNoCompress;
	bool bCompressSuccess = true;
	if (bShouldCompress)
	{
		const int64 MinChunkSize = (int64)Common.CompressChunkSizeMB << 20;
		bCompressSuccess = ASDCore::CompressFileInPlace(Job.OutputPath, ASDCore::PSDBCompressedMagic, MinChunkSize);
		if (!bCompressSuccess)
		{
			UE_LOGF(LogASDTool, Error, "Compression failed for: %ls", *Job.OutputPath);
		}
	}

	// Drain in-flight DDC.Put (after compression so the overlap window is real). Poll()
	// returns true when there are no active requests, so skip the log spam in that case.
	if (!PutOwner.Poll())
	{
		const double PutWaitStart = FPlatformTime::Seconds();
		PutOwner.Wait();
		UE_LOGF(LogASDTool, Display,
			"  DDC.Put: drained in %.2fs (overlapped with compression)",
			FPlatformTime::Seconds() - PutWaitStart);
	}

	const double ElapsedSeconds = FPlatformTime::ToSeconds64(FPlatformTime::Cycles64() - TotalStartCycles);
	UE_LOGF(LogASDTool, Display, "");
	UE_LOGF(LogASDTool, Display, "=== compilepsdbs Summary ===");
	UE_LOGF(LogASDTool, Display, "  Compile:    %ls", bCompileSuccess  ? TEXT("OK") : TEXT("FAILED"));
	if (bShouldCompress)
	{
		UE_LOGF(LogASDTool, Display, "  Compress:   %ls", bCompressSuccess ? TEXT("OK") : TEXT("FAILED"));
	}
	UE_LOGF(LogASDTool, Display, "  Total time: %.1f s", ElapsedSeconds);
	UE_LOGF(LogASDTool, Display, "  Output:     %ls", *Job.OutputPath);

	return (bCompileSuccess && bCompressSuccess) ? 0 : 1;
}

}; // namespace ASDTool
