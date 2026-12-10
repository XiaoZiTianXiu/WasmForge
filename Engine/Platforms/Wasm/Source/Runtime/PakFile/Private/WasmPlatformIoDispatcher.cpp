// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WasmPlatformIoDispatcher.h"
#include "IoDispatcherFileBackend.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ScopeLock.h"
#include "WasmIoWorker.h"
#include "WasmStartup.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include <emscripten/threading.h>
#include <atomic>

// Set by PakFile_Wasm.Build.cs: without them the generic file IoStore would run instead, silently without range reads
static_assert(PLATFORM_IMPLEMENTS_IO && PLATFORM_FILE_IOSTORE_WITHOUT_THREADS, "PakFile_Wasm's rules must define PLATFORM_IMPLEMENTS_IO and PLATFORM_FILE_IOSTORE_WITHOUT_THREADS");

// The containers are WasmFS fetch-backed files. WasmFS holds a file's lock through a whole read, its fetch included, and the
// reader thread reads one block at a time, so every 1 MiB chunk the fetch backend had not fetched yet cost one serial round trip.
// A container the page's manifest names is read here with HTTP range fetches on the page's IO worker (WasmIoWorker.h): up to
// -WebIoRangeReads=<n> (16) reads in flight, contiguous ones in one fetch. A read that fails is read from the file as before;
// -NoWebIoRangeReads or n < 2: every read from the file

namespace UE::WasmIoStore
{
namespace
{
	/** One fetch: [Offset, Offset + Size) of the URL at Url (a UTF-8 string), scattered to NumDests destinations from FirstDest */
	struct FRange { double Url; double Offset; double Size; double FirstDest; double NumDests; };
	struct FDest { double Address; double Size; };

	// The batch lives in StartCustomReads' frame (State on the reader's stack) and is lent to the IO worker until State is 1
	struct FBatch
	{
		TArray<FRange> Ranges;
		TArray<FDest> Dests;
		TArray<int32> Results;
		std::atomic<int32> State{0};
	};

	/** Reads in flight by default (-WebIoRangeReads=<n>) */
	constexpr int32 DefaultMaxInFlight = 16;
	/** Fewer than this many reads in flight turns range reads off */
	constexpr int32 MinInFlight = 2;
	/** Contiguous reads of one container share a fetch up to this many bytes */
	constexpr uint64 MaxFetchBytes = 4 << 20;
	/** A batch still open after this long is logged once (it is not given up on: the IO worker settles it) */
	constexpr double LongBatchSeconds = 60.0;
	/** The reader's wait on a batch wakes this often, to check the IO worker's heartbeat */
	constexpr double WaitSliceMs = 1000.0;
	constexpr double MillisecondsPerSecond = 1000.0;
	constexpr float MinStallSeconds = 1.0f, MaxStallSeconds = 600.0f;
	constexpr float MinBatchSeconds = 1.0f, MaxBatchSeconds = 3600.0f;

	struct FSettings
	{
		bool bEnabled = false;
		int32 MaxInFlight = DefaultMaxInFlight;
	};

	/** The command line's range-read settings, read once */
	const FSettings& GetSettings()
	{
		static const FSettings Settings = []()
		{
			FSettings Result;
			if (FWasmStartup::IsNode() || FParse::Param(FCommandLine::Get(), TEXT("NoWebIoRangeReads")))
			{
				return Result;
			}
			FParse::Value(FCommandLine::Get(), TEXT("WebIoRangeReads="), Result.MaxInFlight);
			Result.bEnabled = Result.MaxInFlight >= MinInFlight;
			return Result;
		}();
		return Settings;
	}

	/** Starts the IO worker for range reads, once; false when range reads are off or the worker did not start */
	bool StartRangeReadWorker()
	{
		static const bool bStarted = []()
		{
			if (!GetSettings().bEnabled)
			{
				return false;
			}
			if (!UE::WasmIoWorker::Start())
			{
				UE_LOGF(LogIoDispatcher, Warning, "Wasm range reads off: the IO worker did not start");
				return false;
			}
			UE_LOGF(LogIoDispatcher, Log, "Wasm range reads: up to %d in flight (-WebIoRangeReads=<n>, n < %d or -NoWebIoRangeReads turns them off)", GetSettings().MaxInFlight, MinInFlight);
			return true;
		}();
		return bStarted;
	}

	/**
	 * The stall limit of a batch (WasmIoWorker.h FetchRanges): when none of a batch's open ranges has received a byte for this
	 * long, the IO worker settles those ranges as failed and aborts their fetches, and they are read from their files; the
	 * batch's other ranges keep what they read. It is the same 20 s as the IO worker's rule for file reads, so a connection that
	 * stopped is given up on after the same time whichever reader waits on it. A value that is too short re-reads a slow range
	 * from the file. Memory safety does not depend on it (every range settles, and the reader keeps the batch's memory until the
	 * batch settled).
	 */
	TAutoConsoleVariable<float> CVarRangeStallSeconds(
		TEXT("Wasm.IoRangeReadStallSeconds"),
		20.0f,
		TEXT("Wasm IoStore range reads: when none of a batch's open range fetches has received a byte for this many seconds, they are ")
		TEXT("aborted and their blocks read from the files (the batch's other ranges keep their bytes). Clamped to 1..600. Default 20."),
		ECVF_Default);

	/**
	 * The time cap of a batch: a batch still open this long after it was posted, however its ranges deliver, has its open ranges
	 * settled as failed and their fetches aborted by the IO worker, as the stall limit does. It bounds how long the reader thread,
	 * which serves every container, waits for one batch on a slow link; those blocks are then read from their files over the same
	 * link, so it helps only when one connection is much slower than a new one would be.
	 */
	TAutoConsoleVariable<float> CVarRangeMaxBatchSeconds(
		TEXT("Wasm.IoRangeReadMaxBatchSeconds"),
		120.0f,
		TEXT("Wasm IoStore range reads: a batch of range fetches still open this many seconds after it started has its open fetches ")
		TEXT("aborted and their blocks read from the files, even while they still receive bytes. Clamped to 1..3600. Default 120."),
		ECVF_Default);

	/**
	 * Fetches the batch's ranges at once and waits until every one has settled. The IO worker settles every range itself (the
	 * stall limit and the time cap above), so the wait has no limit of its own, by design: the batch's memory (Ranges, Dests, the
	 * URL texts, Results, State and the read buffers) is lent to the worker from the post until State is 1, and a reader that gave
	 * up earlier would free memory the worker may still write. Every fallback read of these containers goes through the same
	 * worker too, so there is nothing to fall back to while it does not run: a worker that stopped is reported to the page
	 * (UE::WasmIoWorker::CheckWorkerAlive). False when the worker did not take the batch (every result then -1).
	 */
	bool Run(FBatch& Batch)
	{
		Batch.Results.Init(0, Batch.Ranges.Num());
		Batch.State.store(0);
		const double StallMs = FMath::Clamp(CVarRangeStallSeconds.GetValueOnAnyThread(), MinStallSeconds, MaxStallSeconds) * MillisecondsPerSecond;
		const double MaxBatchMs = FMath::Clamp(CVarRangeMaxBatchSeconds.GetValueOnAnyThread(), MinBatchSeconds, MaxBatchSeconds) * MillisecondsPerSecond;
		if (!UE::WasmIoWorker::FetchRanges(Batch.Ranges.GetData(), Batch.Ranges.Num(), Batch.Dests.GetData(), Batch.Results.GetData(),
			reinterpret_cast<int32*>(&Batch.State), StallMs, MaxBatchMs))
		{
			Batch.Results.Init(-1, Batch.Ranges.Num());
			return false;
		}
		const double StartSeconds = FPlatformTime::Seconds();
		bool bLoggedLong = false;
		while (Batch.State.load() == 0)
		{
			emscripten_futex_wait(&Batch.State, 0, WaitSliceMs);
			if (Batch.State.load() != 0)
			{
				break;
			}
			const bool bWorkerAlive = UE::WasmIoWorker::CheckWorkerAlive();
			if (!bLoggedLong && FPlatformTime::Seconds() - StartSeconds > LongBatchSeconds)
			{
				bLoggedLong = true;
				UE_LOGF(LogIoDispatcher, Warning, "Wasm range reads: a batch of %d ranges is still open after %.0f s; %s", Batch.Ranges.Num(), LongBatchSeconds,
					bWorkerAlive ? "the IO worker runs (its heartbeat moves): the batch still receives bytes, and its time cap ends it"
						: "the IO worker stopped (no heartbeat): the batch cannot end");
			}
		}
		return true;
	}
}
}

bool FWasmFileIoStoreImpl::OpenContainer(const TCHAR* ContainerFilePath, uint64& ContainerFileHandle, uint64& ContainerFileSize)
{
	if (!FGenericFileIoStoreImpl::OpenContainer(ContainerFilePath, ContainerFileHandle, ContainerFileSize))
	{
		return false;
	}
	IPlatformFile& Ipf = UE::IsUsingZenPakFileStreaming() ? FPlatformFileManager::Get().GetPlatformFile() : IPlatformFile::GetPlatformPhysical();
	FString Url;
	const bool bRangeReads = UE::WasmIoStore::StartRangeReadWorker()
		&& FWasmStartup::GetFetchUrl(*Ipf.ConvertToAbsolutePathForExternalAppForRead(ContainerFilePath), Url);
	if (bRangeReads)
	{
		FScopeLock _(&RangeUrlsCritical);
		RangeUrls.Add(ContainerFileHandle, MoveTemp(Url));
	}
	UE_LOGF(LogIoDispatcher, Log, "Wasm container %ls: %s", ContainerFilePath, bRangeReads ? "range reads" : "file reads");
	return true;
}

void FWasmFileIoStoreImpl::CloseContainer(uint64 ContainerFileHandle)
{
	{
		FScopeLock _(&RangeUrlsCritical);
		RangeUrls.Remove(ContainerFileHandle);
	}
	FGenericFileIoStoreImpl::CloseContainer(ContainerFileHandle);
}

bool FWasmFileIoStoreImpl::StartCustomReads(FFileIoStoreRequestQueue& RequestQueue, FFileIoStoreReadRequest* FirstRequest)
{
	using namespace UE::WasmIoStore;
	if (!GetSettings().bEnabled)
	{
		return false;
	}
	struct FRead { FFileIoStoreReadRequest* Request; FString Url; };   // (a copy: a container mounted meanwhile may move the map)
	TArray<FRead, TInlineAllocator<64>> Reads;
	TArray<FFileIoStoreReadRequest*, TInlineAllocator<64>> Done;
	{
		FScopeLock _(&RangeUrlsCritical);
		const FString* Url = RangeUrls.Find(FirstRequest->ContainerFilePartition->FileHandle);
		if (!Url)
		{
			return false;
		}
		check(!FirstRequest->ImmediateScatter.Request);
		FirstRequest->Buffer = AcquiredBuffer;
		AcquiredBuffer = nullptr;
		Reads.Add({ FirstRequest, *Url });
		// The requests queued behind it, while buffers last (the queue gives them by priority, then offset)
		while (Reads.Num() < GetSettings().MaxInFlight)
		{
			FFileIoStoreBuffer* Buffer = BufferAllocator->AllocBuffer();
			if (!Buffer)
			{
				break;
			}
			FFileIoStoreReadRequest* Request = RequestQueue.Pop();
			if (!Request)
			{
				BufferAllocator->FreeBuffer(Buffer);
				break;
			}
			if (Request->bCancelled | Request->bFailed)
			{
				BufferAllocator->FreeBuffer(Buffer);
				Done.Add(Request);
				continue;
			}
			check(!Request->ImmediateScatter.Request);
			Request->Buffer = Buffer;
			const FString* RequestUrl = RangeUrls.Find(Request->ContainerFilePartition->FileHandle);
			Reads.Add({ Request, RequestUrl ? *RequestUrl : FString() });
		}
	}

	FBatch Batch;
	TArray<TArray<ANSICHAR>, TInlineAllocator<4>> UrlTexts;
	TArray<FString, TInlineAllocator<4>> UrlKeys;
	TArray<FFileIoStoreReadRequest*, TInlineAllocator<64>> Fetched, FromFile;
	Reads.StableSort([](const FRead& A, const FRead& B)
	{
		const int32 Order = A.Url.Compare(B.Url, ESearchCase::CaseSensitive);
		return Order != 0 ? Order < 0 : A.Request->Offset < B.Request->Offset;
	});
	for (const FRead& Read : Reads)
	{
		FFileIoStoreReadRequest* Request = Read.Request;
		if (BlockCache->Read(Request))
		{
			Done.Add(Request);
			continue;
		}
		if (Read.Url.IsEmpty())
		{
			FromFile.Add(Request);   // a container read from its file (not in the manifest)
			continue;
		}
		// URLs are case-sensitive (and the reads sorted by them, so one URL's reads are adjacent)
		int32 UrlIndex = UrlKeys.Num() - 1;
		if (UrlKeys.IsEmpty() || !UrlKeys.Last().Equals(Read.Url, ESearchCase::CaseSensitive))
		{
			UrlIndex = UrlKeys.Add(Read.Url);
			const FTCHARToUTF8 Text(*Read.Url);
			UrlTexts.AddDefaulted_GetRef().Append(reinterpret_cast<const ANSICHAR*>(Text.Get()), Text.Length() + 1);
		}
		Request->bFailed = true;
		FRange* Last = Batch.Ranges.IsEmpty() ? nullptr : &Batch.Ranges.Last();
		const double UrlAddress = double(UPTRINT(UrlTexts[UrlIndex].GetData()));
		if (Last && Last->Url == UrlAddress && uint64(Last->Offset + Last->Size) == Request->Offset && uint64(Last->Size) + Request->Size <= MaxFetchBytes)
		{
			Last->Size += double(Request->Size);
			Last->NumDests += 1.0;
		}
		else
		{
			Batch.Ranges.Add({ UrlAddress, double(Request->Offset), double(Request->Size), double(Batch.Dests.Num()), 1.0 });
		}
		Batch.Dests.Add({ double(UPTRINT(Request->Buffer->Memory)), double(Request->Size) });
		Fetched.Add(Request);
	}

	const auto Publish = [this](TArray<FFileIoStoreReadRequest*, TInlineAllocator<64>>& Requests)
	{
		{
			FScopeLock _(&CompletedRequestsCritical);
			for (FFileIoStoreReadRequest* Request : Requests)
			{
				CompletedRequests.Add(Request);
			}
		}
		Requests.Reset();
		WakeUpDispatcherThreadDelegate->Execute();
	};

	if (!Batch.Ranges.IsEmpty())
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(ReadBlocksFromRanges);
		// block-cache hits and cancelled reads complete now, not after the batch (which can take up to the batch cap)
		if (!Done.IsEmpty())
		{
			Publish(Done);
		}
		// Each read starts with its fetch, so the IoStore stats and trace see its whole latency; a read whose range fails keeps that
		// start and completes when its file read does
		for (FFileIoStoreReadRequest* Request : Fetched)
		{
			Stats->OnFilesystemReadStarted(Request);
		}
		const double StartSeconds = FPlatformTime::Seconds();
		Run(Batch);
		TArray<FFileIoStoreReadRequest*, TInlineAllocator<64>> Fallbacks;
		int32 DestIndex = 0;
		for (int32 RangeIndex = 0; RangeIndex < Batch.Ranges.Num(); ++RangeIndex)
		{
			const bool bOk = Batch.Results[RangeIndex] > 0;
			for (int32 Dest = 0; Dest < int32(Batch.Ranges[RangeIndex].NumDests); ++Dest, ++DestIndex)
			{
				FFileIoStoreReadRequest* Request = Fetched[DestIndex];
				if (bOk)
				{
					Request->bFailed = false;
					Stats->OnFilesystemReadCompleted(Request);
					BlockCache->Store(Request);
					Done.Add(Request);
				}
				else
				{
					Fallbacks.Add(Request);
				}
			}
		}
		UE_LOGF(LogIoDispatcher, Verbose, "Wasm range reads: %d reads in %d fetches took %.1f ms, %d read from the files after their range failed",
			Fetched.Num(), Batch.Ranges.Num(), (FPlatformTime::Seconds() - StartSeconds) * MillisecondsPerSecond, Fallbacks.Num());
		for (FFileIoStoreReadRequest* Request : Fallbacks)
		{
			ReadFromFile(Request);
			Done.Add(Request);
		}
	}
	for (FFileIoStoreReadRequest* Request : FromFile)
	{
		Stats->OnFilesystemReadStarted(Request);
		ReadFromFile(Request);
		Done.Add(Request);
	}
	if (!Done.IsEmpty())
	{
		Publish(Done);
	}
	return true;
}

TUniquePtr<IPlatformFileIoStore> CreatePlatformFileIoStore()
{
	return MakeUnique<FWasmFileIoStoreImpl>();
}
