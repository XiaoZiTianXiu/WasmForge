// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Staging buffers, fences and surface reads.

#include "WebGPUReadback.h"
#include "RHICommandList.h"
#include "RHITextureUtils.h"
#include "WebGPUStats.h"
#include "WebGPUBindGroups.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ScopeExit.h"

#include "Math/PackedVector.h"
using namespace UE::WebGPU;

namespace
{
	TAutoConsoleVariable<int32> CVarFenceWaitDrain(
		TEXT("r.WebGPU.FenceWaitDrain"), 0,
		TEXT("0 (default): a GPU fence wait waits for the work submitted up to that fence (its own work-done callback).\n")
		TEXT("1: the wait drains the queue (RHIBlockUntilGPUIdle) instead, submitting and waiting for everything recorded since, as\n")
		TEXT("before. In both modes a recorded write is flushed first and a fence with nothing outstanding returns at once."),
		ECVF_Default);
#if !UE_BUILD_SHIPPING
	// Test only (WebGPUHello T18): the order, failure and timing of readback maps
	TAutoConsoleVariable<int32> CVarWebGPUTestDelayMapCallback(TEXT("r.WebGPU.Test.DelayMapCallback"), 0,
		TEXT("Test only (not in Shipping). N > 0: the staging-buffer or CPU-readback-texture map of generation N (per destination) ")
		TEXT("hands its bytes over only after any later map's hand-over ran. 0: off"), ECVF_Default);
	TAutoConsoleVariable<int32> CVarWebGPUTestHoldMapUntilReleased(TEXT("r.WebGPU.Test.HoldMapUntilReleased"), 0,
		TEXT("Test only (not in Shipping). 1: the hand-over r.WebGPU.Test.DelayMapCallback holds waits until the test releases it ")
		TEXT("from an executor closure, not for a later hand-over"), ECVF_Default);
	TAutoConsoleVariable<int32> CVarWebGPUTestFailMap(TEXT("r.WebGPU.Test.FailMap"), 0,
		TEXT("Test only (not in Shipping). N > 0: the staging-buffer or CPU-readback-texture map of generation N is handled as a ")
		TEXT("failed map, its landing memory filled with a poison pattern. 0: off"), ECVF_Default);
	TAutoConsoleVariable<int32> CVarWebGPUTestFailMapRead(TEXT("r.WebGPU.Test.FailMapRead"), 0,
		TEXT("Test only (not in Shipping). N > 0: the staging-buffer or CPU-readback-texture map of generation N succeeds and its ")
		TEXT("read is handled as failed (the landing memory poisoned). 0: off"), ECVF_Default);
	TAutoConsoleVariable<int32> CVarWebGPUTestLockTimeoutMs(TEXT("r.WebGPU.Test.LockTimeoutMs"), 0,
		TEXT("Test only (not in Shipping). N > 0: a staging-buffer lock or staging-surface map waits at most N ms for unresolved ")
		TEXT("copies, instead of 10 s. 0: off"), ECVF_Default);
	TAutoConsoleVariable<int32> CVarWebGPUTestReleaseBetweenWaitAndRead(TEXT("r.WebGPU.Test.ReleaseBetweenWaitAndRead"), 0,
		TEXT("Test only (not in Shipping). 1: a staging-buffer lock or staging-surface map runs the held hand-overs on the executor ")
		TEXT("after its wait, between taking its snapshot and reporting on it. 0: off"), ECVF_Default);
	TAutoConsoleVariable<int32> CVarWebGPUTestAllowDoubleLock(TEXT("r.WebGPU.Test.AllowDoubleLock"), 0,
		TEXT("Test only (not in Shipping). 1: a second staging-buffer lock or staging-surface map before its unlock takes the path ")
		TEXT("of builds without checks (warned once; the first one's memory returned, or for a larger staging lock a copy of the ")
		TEXT("locked bytes, then zeros) instead of failing a check. 0: off"), ECVF_Default);
	FCriticalSection GHeldMapsLock;
	TArray<TUniqueFunction<void()>> GHeldMaps;   // GHeldMapsLock
	std::atomic<int32> GHeldMapCount{0};
	std::atomic<int32> GHeldMapsRun{0};
	std::atomic<int32> GReadbackFrees{0};
	std::atomic<int32> GReadbackAllocs{0};
	std::atomic<int64> GReadbackPlacedBytes{0};   // bytes readers copied for copies that were a part of the destination (UE-413060)
	std::atomic<int32> GReadbackWarnings[3] = {};   // by EWebGPUReadbackWarning
	std::atomic<int32> GReadbackWarningCounts[3] = {};   // the number the last message of each kind reported
	std::atomic<int32> GHandOversRun{0};
	std::atomic<int32> GNestedLocks[2] = {};   // nested staging-buffer locks, nested staging-surface maps
#endif

	/** Each kind of nested lock warns once: a staging-buffer lock, a staging-surface map */
	std::atomic<bool> GWarnedNestedBufferLock{false};
	std::atomic<bool> GWarnedNestedSurfaceMap{false};

	/** A second lock or map before its unlock (a caller error): a check where checks are on, unless the test cvar allows it;
	 *  otherwise one warning per kind (Test builds log it; Shipping logs only where the target keeps logging) */
	void WebGPUNoteNestedLock(const TCHAR* What, std::atomic<bool>& bWarned)
	{
		checkf(WebGPUTestAllowsDoubleLock(), TEXT("A %s before its unlock (one unlock per lock)"), What);
#if !UE_BUILD_SHIPPING
		GNestedLocks[&bWarned == &GWarnedNestedSurfaceMap ? 1 : 0].fetch_add(1);
#endif
		if (!bWarned.exchange(true))
		{
			UE_LOGF(LogWebGPU, Warning, "WebGPU: a %ls before its unlock: it returns the first one's bytes (a larger staging lock: a copy of them, then zeros), and only the last unlock ends it", What);
		}
	}

	/** Copies a landed part's rows into Image (ImageBytes bytes, the contents' layout) at its place, never past either end (the
	 *  placement was clipped to the extent when the copy was made). Returns the bytes copied */
	uint64 WebGPUPlaceRows(uint8* Image, uint64 ImageBytes, const FWebGPUReadbackLanding::FLandedCopy& Part)
	{
		const FWebGPUReadbackPlacement& Place = Part.Placement;
		const uint64 LandedBytes = uint64(Part.Bytes.Num());
		uint64 Placed = 0;
		for (uint32 Row = 0; Row < Place.Rows; ++Row)
		{
			const uint64 To = Place.DestOffset + uint64(Row) * Place.DestPitch, From = uint64(Row) * Place.TightPitch;
			if (To + Place.RowBytes > ImageBytes || From + Place.RowBytes > LandedBytes)
			{
				break;
			}
			FMemory::Memcpy(Image + To, Part.Bytes.GetData() + From, Place.RowBytes);
			Placed += Place.RowBytes;
		}
		return Placed;
	}

	/**
	 * The reader side of a readback landing (RHILockStagingBuffer, RHIMapStagingSurface: the locking thread, never the executor,
	 * which delivers the callbacks this waits for). Waits until every copy issued so far (Wanted) has resolved, landed or failed;
	 * the 10 s deadline is a safety net, since WebGPU resolves every map. Then one snapshot under the landing's lock takes a
	 * whole copy that landed into Contents (its bytes move in; the bytes they replace become the spare, or are freed here when
	 * there is one; the parts that landed after it in order are already in it, and HandOver places the others into Contents,
	 * UE-413060), gives a CPU-readback texture's map its copy of Contents (CopyOut), and reads how far the copies resolved:
	 * HandOver changes both under that lock, so a generation resolved in the snapshot has its bytes in it. The message comes
	 * from that snapshot, against the Wanted the wait used, and each is logged once per destination:
	 * - "timed out": copies were still unresolved (counting neither those resolved in order nor those resolved early);
	 * - every copy resolved and none ever landed: "all failed", the reader gets zeros;
	 * - every copy resolved and the newest that landed is older than Wanted: copies ContentsGeneration+1 to Wanted all failed
	 *   (with every copy resolved, every copy that landed is in Contents or taken here, and a stale map is older than
	 *   ContentsGeneration), the reader gets copy ContentsGeneration.
	 * Contents then holds at least ReaderBytes bytes: zeros when nothing landed (never stale memory or a null pointer), and zeros
	 * past the end of a landed copy smaller than that
	 */
	void WebGPUWaitAndTakeNewest(FWebGPUCommandContext* Context, FWebGPUReadbackLanding& Landing, uint32 Wanted, uint64 ReaderBytes, const TCHAR* Kind, TArray<uint8>* CopyOut = nullptr)
	{
		uint32 TimeoutMs = 10000;
#if !UE_BUILD_SHIPPING
		if (const int32 TestMs = CVarWebGPUTestLockTimeoutMs.GetValueOnAnyThread(); TestMs > 0)
		{
			TimeoutMs = uint32(TestMs);
		}
#endif
		if (Landing.ResolvedThrough.load() < Wanted)
		{
			// The deadline is a safety net, not a protocol step: WebGPU resolves every map (an aborted one too, on destroy). A copy
			// whose map never resolved would hold ResolvedThrough below it, so every later lock or map of this destination would
			// wait the full deadline (accepted with the design: the per-generation count serves every reader, and no map is lost)
			check(!GWebGPUExecutor.IsExecutorThread());   // the executor delivers the callbacks this waits for: it would deadlock
			Context->Flush();
			FWebGPUScopedWait Timed(EWebGPUWait::StagingLock);
			const double Deadline = FPlatformTime::Seconds() + double(TimeoutMs) / 1000.0;
			while (Landing.ResolvedThrough.load() < Wanted && FPlatformTime::Seconds() < Deadline)
			{
				FPlatformProcess::SleepNoStats(0.0002f);
			}
		}
		uint32 Resolved = 0, ResolvedEarly = 0, ContentsGeneration = 0;
		// memory the snapshot gives up while the spare is full: freed here, on the reading thread, after the lock
		TArray<TArray<uint8>, TInlineAllocator<2>> Freed;
		{
			FScopeLock Lock(&Landing.Lock);
			Resolved = Landing.ResolvedThrough.load(std::memory_order_relaxed);
			for (const uint32 Early : Landing.ResolvedEarly)
			{
				ResolvedEarly += Early <= Wanted ? 1 : 0;
			}
			auto GiveBack = [&Landing, &Freed](TArray<uint8>& Memory)
			{
				if (Landing.KeepAsSpare(Memory))
				{
					Freed.Add(MoveTemp(Memory));   // the smaller of it and the spare
				}
			};
			// A whole copy that landed replaces the contents: its memory moves in, no copy (the common full-size path); the parts
			// that landed after it in order are already in it, and those in order with no whole copy before them already in
			// Contents (HandOver). Taken even while older copies are unresolved: it covers them (they are stale when they land)
			if (Landing.Landed.Num() > 0 && Landing.Landed[0].Placement.bWhole)
			{
				FWebGPUReadbackLanding::FLandedCopy& Whole = Landing.Landed[0];
				Swap(Landing.Contents, Whole.Bytes);
				GiveBack(Whole.Bytes);
				Landing.ContentsGeneration = Whole.Generation;
				Landing.Landed.RemoveAt(0, 1, EAllowShrinking::No);
			}
			ContentsGeneration = Landing.ContentsGeneration;   // HandOver also sets it: the messages below use this snapshot
			if (CopyOut)
			{
				// a CPU-readback texture's map: its copy of the contents, taken under the lock, since HandOver writes the parts
				// that land into Contents (zeros past the end of what landed)
				if (uint64(Landing.Contents.Num()) < ReaderBytes)
				{
					Landing.Contents.SetNumZeroed(int32(ReaderBytes));
				}
				*CopyOut = Landing.Contents;
			}
		}
		Freed.Empty();
#if !UE_BUILD_SHIPPING
		if (CVarWebGPUTestReleaseBetweenWaitAndRead.GetValueOnAnyThread() != 0)
		{
			// a copy that resolves after the snapshot: what is reported below must still be the snapshot's
			GWebGPUExecutor.EnqueueAndWait([]() { WebGPUTestReleaseHeldMaps(true); });
		}
#endif
		if (Resolved < Wanted)
		{
			if (!Landing.bWarnedTimeout)
			{
				Landing.bWarnedTimeout = true;
#if !UE_BUILD_SHIPPING
				GReadbackWarnings[uint8(EWebGPUReadbackWarning::Timeout)].fetch_add(1);
				GReadbackWarningCounts[uint8(EWebGPUReadbackWarning::Timeout)].store(int32(Wanted - Resolved - ResolvedEarly));
#endif
				UE_LOGF(LogWebGPU, Warning, "WebGPU: a %ls stopped waiting after %u ms with %u of %u copies unresolved: it returns the copies that landed before the first unresolved one, or a newer whole copy that landed (zeros if none)",
					Kind, TimeoutMs, Wanted - Resolved - ResolvedEarly, Wanted);
			}
		}
		else if (Wanted > 0 && ContentsGeneration == 0)
		{
			if (!Landing.bWarnedEmpty)
			{
				Landing.bWarnedEmpty = true;
#if !UE_BUILD_SHIPPING
				GReadbackWarnings[uint8(EWebGPUReadbackWarning::AllFailed)].fetch_add(1);
				GReadbackWarningCounts[uint8(EWebGPUReadbackWarning::AllFailed)].store(int32(Wanted));
#endif
				UE_LOGF(LogWebGPU, Warning, "WebGPU: a %ls found that the maps of all %u of its copies failed: it returns zeros", Kind, Wanted);
			}
		}
		else if (ContentsGeneration < Wanted)
		{
			if (!Landing.bWarnedNewestFailed)
			{
				Landing.bWarnedNewestFailed = true;
#if !UE_BUILD_SHIPPING
				GReadbackWarnings[uint8(EWebGPUReadbackWarning::NewestFailed)].fetch_add(1);
				GReadbackWarningCounts[uint8(EWebGPUReadbackWarning::NewestFailed)].store(int32(Wanted - ContentsGeneration));
#endif
				UE_LOGF(LogWebGPU, Warning, "WebGPU: a %ls found that the maps of the newest %u of its %u copies failed: it returns copy %u",
					Kind, Wanted - ContentsGeneration, Wanted, ContentsGeneration);
			}
		}
		if (!CopyOut && uint64(Landing.Contents.Num()) < ReaderBytes)
		{
			Landing.Contents.SetNumZeroed(int32(ReaderBytes));   // a staging buffer's: only the reader's thread writes its Contents
		}
	}
}

#if !UE_BUILD_SHIPPING
bool UE::WebGPU::WebGPUTestHoldsMap(uint32 Generation)
{
	const int32 Held = CVarWebGPUTestDelayMapCallback.GetValueOnAnyThread();
	return Held > 0 && uint32(Held) == Generation;
}

void UE::WebGPU::WebGPUTestHoldMap(TUniqueFunction<void()>&& HandOver)
{
	FScopeLock Lock(&GHeldMapsLock);
	GHeldMaps.Add(MoveTemp(HandOver));
	GHeldMapCount.store(GHeldMaps.Num());
}

void UE::WebGPU::WebGPUTestReleaseHeldMaps(bool bForce)
{
	check(GWebGPUExecutor.IsExecutorThread());   // a held hand-over releases references: executor only
	if (GHeldMapCount.load() == 0 || (!bForce && CVarWebGPUTestHoldMapUntilReleased.GetValueOnAnyThread() != 0))
	{
		return;
	}
	TArray<TUniqueFunction<void()>> Release;
	{
		FScopeLock Lock(&GHeldMapsLock);
		Release = MoveTemp(GHeldMaps);
		GHeldMaps.Reset();
		GHeldMapCount.store(0);
	}
	for (TUniqueFunction<void()>& Late : Release)
	{
		Late();
		GHeldMapsRun.fetch_add(1);
	}
}

int32 UE::WebGPU::WebGPUTestHeldMapsRun()
{
	return GHeldMapsRun.load();
}

int32 UE::WebGPU::WebGPUTestHeldMapsWaiting()
{
	return GHeldMapCount.load();
}

bool UE::WebGPU::WebGPUTestFailsMap(uint32 Generation)
{
	const int32 Failed = CVarWebGPUTestFailMap.GetValueOnAnyThread();
	return Failed > 0 && uint32(Failed) == Generation;
}

int32 UE::WebGPU::WebGPUTestReadbackFrees()
{
	return GReadbackFrees.load();
}

int32 UE::WebGPU::WebGPUTestReadbackAllocs()
{
	return GReadbackAllocs.load();
}

int32 UE::WebGPU::WebGPUTestReadbackWarnings(EWebGPUReadbackWarning Kind)
{
	return GReadbackWarnings[uint8(Kind)].load();
}

int32 UE::WebGPU::WebGPUTestReadbackWarningCount(EWebGPUReadbackWarning Kind)
{
	return GReadbackWarningCounts[uint8(Kind)].load();
}

bool UE::WebGPU::WebGPUTestFailsMapRead(uint32 Generation)
{
	const int32 Failed = CVarWebGPUTestFailMapRead.GetValueOnAnyThread();
	return Failed > 0 && uint32(Failed) == Generation;
}

void UE::WebGPU::WebGPUTestNoteHandOver()
{
	GHandOversRun.fetch_add(1);
}

int32 UE::WebGPU::WebGPUTestHandOversRun()
{
	return GHandOversRun.load();
}

int32 UE::WebGPU::WebGPUTestNestedLocks(bool bSurfaceMap)
{
	return GNestedLocks[bSurfaceMap ? 1 : 0].load();
}

void UE::WebGPU::WebGPUCountReadbackFree()
{
	GReadbackFrees.fetch_add(1, std::memory_order_relaxed);
}

void UE::WebGPU::WebGPUCountReadbackAlloc()
{
	GReadbackAllocs.fetch_add(1, std::memory_order_relaxed);
}

void UE::WebGPU::WebGPUCountReadbackPlaced(uint64 Bytes)
{
	GReadbackPlacedBytes.fetch_add(int64(Bytes), std::memory_order_relaxed);
}

int64 UE::WebGPU::WebGPUTestReadbackPlacedBytes()
{
	return GReadbackPlacedBytes.load();
}
#endif

bool UE::WebGPU::WebGPUTestAllowsDoubleLock()
{
#if !UE_BUILD_SHIPPING
	return CVarWebGPUTestAllowDoubleLock.GetValueOnAnyThread() != 0;
#else
	return false;
#endif
}

TArray<uint8> FWebGPUReadbackLanding::TakeLanding(uint32 Bytes)
{
	TArray<uint8> Out;
	{
		FScopeLock ScopeLock(&Lock);
		Out = MoveTemp(Spare);
	}
	if (uint32(Out.Max()) < Bytes)
	{
		WebGPUCountReadbackAlloc();
	}
	Out.SetNumUninitialized(int32(Bytes), EAllowShrinking::No);
	return Out;
}

void FWebGPUReadbackLanding::HandOver(uint32 Generation, bool bMapped, TArray<uint8>& Bytes, const FWebGPUReadbackPlacement& Placement)
{
	FScopeLock ScopeLock(&Lock);
	// the memory this hand-over gives up: the larger of it and the spare is kept as the spare, the other freed here, on the executor
	auto GiveUp = [this](TArray<uint8>& Memory)
	{
		if (KeepAsSpare(Memory))
		{
			Memory.Empty();
		}
	};
	// A successful map goes into Landed in generation order (maps can resolve out of order), unless it is covered: a reader
	// took a newer generation (only a whole copy can be newer than an unresolved one there), or a newer whole copy landed.
	// A whole copy covers every older one still in Landed. So Landed holds at most a whole copy first, then the parts that
	// landed while an older copy was still unresolved
	const bool bCovered = !bMapped || Generation <= ContentsGeneration
		|| (Landed.Num() > 0 && Landed[0].Placement.bWhole && Landed[0].Generation > Generation);
	if (!bCovered)
	{
		int32 At = Landed.Num();
		while (At > 0 && Landed[At - 1].Generation > Generation)
		{
			--At;
		}
		FLandedCopy& Copy = Landed.InsertDefaulted_GetRef(At);
		Copy.Generation = Generation;
		Copy.Placement = Placement;
		Swap(Copy.Bytes, Bytes);   // Bytes is now empty (the copy's request held the only memory)
		if (Placement.bWhole)
		{
			for (int32 Index = 0; Index < At; ++Index)
			{
				GiveUp(Landed[Index].Bytes);
			}
			Landed.RemoveAt(0, At, EAllowShrinking::No);
		}
	}
	// Resolved, landed or failed: ResolvedThrough advances only over generations that have all resolved
	uint32 Through = ResolvedThrough.load(std::memory_order_relaxed);
	if (Generation != Through + 1)
	{
		ResolvedEarly.Add(Generation);   // an older copy is still pending (allocates only when maps resolve out of order)
	}
	else
	{
		++Through;
		while (ResolvedEarly.Remove(Through + 1) > 0)
		{
			++Through;
		}
	}
	// The parts up to Through (no older copy can still land under them) are placed now, in order (UE-413060): into the whole
	// copy before them, else into Contents, the texture's persistent contents (its reader copies them under Lock:
	// RHIMapStagingSurface). Their memory is given up at once, so parts held here are only those behind an unresolved copy
	const int32 First = Landed.Num() > 0 && Landed[0].Placement.bWhole ? 1 : 0;
	int32 Placed = First;
	for (; Placed < Landed.Num() && Landed[Placed].Generation <= Through && Landed[Placed].Placement.ContentsBytes > 0; ++Placed)
	{
		FLandedCopy& Part = Landed[Placed];
		if (First == 1)
		{
			WebGPUCountReadbackPlaced(WebGPUPlaceRows(Landed[0].Bytes.GetData(), uint64(Landed[0].Bytes.Num()), Part));
			Landed[0].Generation = Part.Generation;
		}
		else
		{
			// Contents has the extent's size from the texture's creation (FWebGPUTexture), and every whole copy that replaces it
			// has that size too; WebGPUPlaceRows never writes past its end
			WebGPUCountReadbackPlaced(WebGPUPlaceRows(Contents.GetData(), uint64(Contents.Num()), Part));
			ContentsGeneration = Part.Generation;
		}
		GiveUp(Part.Bytes);
	}
	Landed.RemoveAt(First, Placed - First, EAllowShrinking::No);
	ResolvedThrough.store(Through, std::memory_order_release);
	// kept for the next copy (a failed or stale map's memory too) when it is larger than the spare; what is left in Bytes (the
	// spare got memory back since the last copy took it) is freed with its request, on the executor
	KeepAsSpare(Bytes);
}

bool FWebGPUReadbackLanding::KeepAsSpare(TArray<uint8>& Memory)
{
	if (Memory.Max() > Spare.Max())
	{
		Swap(Spare, Memory);
	}
	if (Memory.Max() == 0)
	{
		return false;
	}
	WebGPUCountReadbackFree();
	return true;
}

void FWebGPUCommandContext::RHICopyToStagingBuffer(FRHIBuffer* SourceBuffer, FRHIStagingBuffer* DestinationStagingBuffer, uint32 Offset, uint32 NumBytes)
{
	FWebGPUStagingBuffer* Target = static_cast<FWebGPUStagingBuffer*>(DestinationStagingBuffer);
	const uint32 Generation = Target->Landing.Issued.fetch_add(1) + 1;
	// the memory this copy's map reads into, taken and sized here on the issuing thread: the map callback allocates no readback
	// memory and never writes what a locking thread holds
	TArray<uint8> Landing = Target->Landing.TakeLanding(uint32(Align(uint64(NumBytes), uint64(4))));
	GWebGPUExecutor.Enqueue([this, Source = TRefCountPtr<FRHIBuffer>(SourceBuffer), Staging = TRefCountPtr<FRHIStagingBuffer>(DestinationStagingBuffer), Offset, NumBytes, Generation,
		Landing = MoveTemp(Landing)]() mutable
	{
		ON_SCOPE_EXIT { DeferRelease(Source); DeferRelease(Staging); };   // given back to the render side (WebGPUBindGroups.h)
		FWebGPUStagingBuffer* Dest = static_cast<FWebGPUStagingBuffer*>(Staging.GetReference());
		const uint64 Bytes = Align(uint64(NumBytes), uint64(4));
		if (!Dest->Buffer || Dest->Size < Bytes || Dest->bMapPending)
		{
#if !UE_BUILD_SHIPPING
			if (Dest->bMapPending)
			{
				GWebGPUWaitStats.StagingBuffersWhileMapping.fetch_add(1, std::memory_order_relaxed);
			}
#endif
			// A buffer still mapping cannot take a copy: a new one; the pending map's callback releases the old
			if (Dest->Buffer && !Dest->bMapPending)
			{
#if !UE_BUILD_SHIPPING
				GWebGPUWaitStats.NoteStagingBuffer(false, Dest->Size);
#endif
				WebGPUDeferDestroy(Dest->Buffer);
			}
			Dest->bMapPending = false;
			WGPUBufferDescriptor Desc = WGPU_BUFFER_DESCRIPTOR_INIT;
			Desc.size = Bytes;
			Desc.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
			Dest->Buffer = wgpuDeviceCreateBuffer(GWebGPU.Device, &Desc);
			Dest->Size = Bytes;
#if !UE_BUILD_SHIPPING
			GWebGPUWaitStats.NoteStagingBuffer(true, Bytes);
#endif
		}
		EndPassIfOpen();
		EnsureEncoder();
		// typed UAV writes of narrow formats not yet in the packed bytes (a pixel shader's) reach the readback
		if (WebGPUHasTwinWrites())
		{
			WebGPUPackTwinWrites(Exec().Encoder);
		}
		// Copies need 4-byte aligned offsets: UE's staging readbacks start at 0 or at element boundaries. A volatile buffer is a
		// range of the arena from ArenaOffset
		const FWebGPUBuffer* From = static_cast<FWebGPUBuffer*>(Source.GetReference());
		wgpuCommandEncoderCopyBufferToBuffer(Exec().Encoder, From->Buffer, (Offset & ~3u) + From->ArenaOffset, Dest->Buffer, 0, Bytes);
		FSubmitStats::Add(EStat::StagingCopies);   // Each one submits and maps at once
		// Submit now and map at once: by the time UE's fence for this copy reports ready its map has usually resolved; the lock
		// still waits until it has (landed or failed), then takes the newest copy that landed
		SubmitPending();
		struct FMapRequest
		{
			TRefCountPtr<FRHIStagingBuffer> Keep; WGPUBuffer Buffer; uint32 Generation; TArray<uint8> Bytes;
#if !UE_BUILD_SHIPPING
			double SubmittedAt = FPlatformTime::Seconds();   // the frame loop's pacing counters, read by a paired base-against-change comparison; nothing gates on them (submit to callback)
#endif
		};
		check(uint64(Landing.Num()) == Bytes);   // sized on the issuing thread
		FMapRequest* Request = new FMapRequest{ Staging, Dest->Buffer, Generation, MoveTemp(Landing) };
		Dest->bMapPending = true;
		GWebGPUExecutor.BeginAsync(); // native Dawn: the executor polls ProcessEvents while this map is pending
		WGPUBufferMapCallbackInfo Callback = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
		Callback.mode = WebGPUExecutorCallbackMode();   // runs on the executor (WebGPUPrivate.h)
		Callback.userdata1 = Request;
		Callback.callback = [](WGPUMapAsyncStatus Status, WGPUStringView, void* User1, void*)
		{
			FMapRequest* Map = static_cast<FMapRequest*>(User1);
			FWebGPUStagingBuffer* Owner = static_cast<FWebGPUStagingBuffer*>(Map->Keep.GetReference());
#if !UE_BUILD_SHIPPING
			GWebGPUWaitStats.AddMapLatency(Map->SubmittedAt);
			GWebGPUWaitStats.AddCallbackWait(GWebGPUExecutor.GetPreviousPumpStart());
#endif
			// ReadMappedRange copies the mapping straight into the request's own memory (the web bindings' GetConstMappedRange
			// would first copy it into a second heap block), never into what a lock holds. Only a successful map whose read
			// succeeded hands bytes over: a failed read counts as a failed map (the lock logs it), never zeros over a good copy
			const bool bWasMapped = Status == WGPUMapAsyncStatus_Success;
			bool bMapped = bWasMapped;
#if !UE_BUILD_SHIPPING
			if (WebGPUTestFailsMap(Map->Generation))
			{
				bMapped = false;
				FMemory::Memset(Map->Bytes.GetData(), 0xDB, Map->Bytes.Num());   // poison: a failed map must never be read
			}
#endif
			bool bReadFailed = bMapped && wgpuBufferReadMappedRange(Map->Buffer, 0, Map->Bytes.GetData(), size_t(Map->Bytes.Num())) != WGPUStatus_Success;
#if !UE_BUILD_SHIPPING
			if (bMapped && WebGPUTestFailsMapRead(Map->Generation))
			{
				bReadFailed = true;
				FMemory::Memset(Map->Bytes.GetData(), 0xDB, Map->Bytes.Num());   // poison: a failed read must never be published
			}
#endif
			if (bReadFailed)
			{
				bMapped = false;   // a read that fails is a failed map: it never publishes over an older good copy
			}
			if (bWasMapped)
			{
				wgpuBufferUnmap(Map->Buffer);
			}
			if (Owner->Buffer == Map->Buffer)
			{
				Owner->bMapPending = false;
			}
			else
			{
#if !UE_BUILD_SHIPPING
				GWebGPUWaitStats.NoteStagingBuffer(false, wgpuBufferGetSize(Map->Buffer));
#endif
				WebGPUDeferDestroy(Map->Buffer); // replaced while it mapped
			}
			WebGPUFinishMapHandOver(Map->Generation, [Map, Owner, bMapped]()
			{
				Owner->Landing.HandOver(Map->Generation, bMapped, Map->Bytes);
				DeferRelease(Map->Keep);   // given back to the render side (WebGPUBindGroups.h), never dropped here
				delete Map;   // frees any memory the hand-over left (the spare was full), on the executor
			});
			GWebGPUExecutor.EndAsync();
		};
		// the copy's bytes only, not the rest of a reused larger buffer
		wgpuBufferMapAsync(Dest->Buffer, WGPUMapMode_Read, 0, Bytes, Callback);
	});
}

void FWebGPUCommandContext::RHIWriteGPUFence(FRHIGPUFence* FenceRHI)
{
	// Signalled when the queue has finished everything submitted up to this point (the recorded commands are submitted here)
	FWebGPUGPUFence* Fence = static_cast<FWebGPUGPUFence*>(FenceRHI);
	const uint64 Serial = ++Fence->Issued;   // unsignalled until this write's own callback (an earlier write's cannot signal it)
	Fence->Written = Serial;
	GWebGPUExecutor.Enqueue([this, Keep = TRefCountPtr<FRHIGPUFence>(FenceRHI), Serial]() mutable
	{
		ON_SCOPE_EXIT { DeferRelease(Keep); };   // given back to the render side (WebGPUBindGroups.h)
		SubmitPending();
		// FWebGPUGPUFence::Wait polls for this callback: native Dawn delivers it only while the executor pumps events
		GWebGPUExecutor.BeginAsync();
		struct FFenceWrite { TRefCountPtr<FRHIGPUFence> Fence; uint64 Serial; };
		WGPUQueueWorkDoneCallbackInfo Callback = WGPU_QUEUE_WORK_DONE_CALLBACK_INFO_INIT;
		Callback.mode = WebGPUExecutorCallbackMode();   // runs on the executor (WebGPUPrivate.h)
		Callback.userdata1 = new FFenceWrite{ Keep, Serial };
		Callback.callback = [](WGPUQueueWorkDoneStatus, WGPUStringView, void* User1, void*)
		{
			FFenceWrite* Held = static_cast<FFenceWrite*>(User1);
			std::atomic<uint64>& Done = static_cast<FWebGPUGPUFence*>(Held->Fence.GetReference())->Done;
			uint64 Seen = Done.load();
			while (Seen < Held->Serial && !Done.compare_exchange_weak(Seen, Held->Serial)) {}
			DeferRelease(Held->Fence);   // given back to the render side (WebGPUBindGroups.h)
			delete Held;
			GWebGPUExecutor.EndAsync();
		};
		wgpuQueueOnSubmittedWorkDone(GWebGPU.Queue, Callback);
	});
}

FWebGPUStagingBuffer::~FWebGPUStagingBuffer()
{
	if (WGPUBuffer Handle = Buffer)
	{
#if !UE_BUILD_SHIPPING
		GWebGPUExecutor.Enqueue([Handle, Bytes = Size]() { GWebGPUWaitStats.NoteStagingBuffer(false, Bytes); WebGPUDeferDestroy(Handle); });
#else
		GWebGPUExecutor.Enqueue([Handle]() { WebGPUDeferDestroy(Handle); });
#endif
	}
}

void* FWebGPUStagingBuffer::Lock(uint32 Offset, uint32 NumBytes)
{
	return static_cast<FWebGPUDynamicRHI*>(GDynamicRHI)->RHILockStagingBuffer(this, nullptr, Offset, NumBytes);
}

bool FWebGPUStagingBuffer::BeginLock()
{
	bIsLocked = true;
	return LockDepth++ == 0;
}

void FWebGPUStagingBuffer::Unlock()
{
	checkf(LockDepth > 0, TEXT("A staging buffer was unlocked while not locked"));
	if (LockDepth > 0 && --LockDepth == 0)
	{
		bIsLocked = false;
		LockScratch.Empty();
	}
}

void* FWebGPUDynamicRHI::RHILockStagingBuffer(FRHIStagingBuffer* StagingBufferRHI, FRHIGPUFence* Fence, uint32 Offset, uint32 SizeRHI)
{
	FWebGPUStagingBuffer* Staging = static_cast<FWebGPUStagingBuffer*>(StagingBufferRHI);
	FWebGPUReadbackLanding& Landing = Staging->Landing;
	const uint64 End = uint64(Offset) + SizeRHI;
	if (!Staging->BeginLock())
	{
		// Locked already: the first lock's memory stays valid and unwritten until the last Unlock (no hand-over, no grow, no
		// spare move), as other RHIs return their one mapping. A larger lock gets a copy of its own (the same bytes, then zeros),
		// freed at the last Unlock
		WebGPUNoteNestedLock(TEXT("staging buffer was locked again"), GWarnedNestedBufferLock);
		if (uint64(Landing.Contents.Num()) >= End)
		{
			return Landing.Contents.GetData() + Offset;
		}
		TArray<uint8>& Scratch = Staging->LockScratch.AddDefaulted_GetRef();
		Scratch = Landing.Contents;   // the locked copy's bytes, zeros only past their end
		Scratch.SetNumZeroed(int32(End));
		return Scratch.GetData() + Offset;
	}
	// The copies' maps started when they were submitted (RHICopyToStagingBuffer): wait until every copy issued so far has
	// resolved, then take the newest one that landed (zeros when none did)
	WebGPUWaitAndTakeNewest(Context, Landing, Landing.Issued.load(), End, TEXT("staging buffer lock"));
	return Landing.Contents.GetData() + Offset;
}

// ----------------------------------------------------------------------------------------------------------------------
// Readback: copy to a MAP_READ buffer with 256-byte rows, map, copy out on the callback, wake the caller

uint32 UE::WebGPU::WebGPUStoredBlockBytes(EPixelFormat Format)
{
	const FWebGPUFormatInfo& Stored = WebGPUGetFormat(Format);
	const uint32 Bytes = GPixelFormats[Format].BlockBytes;
	return Stored.bA8AsRGBA ? 4u : (Stored.bUnorm16AsFloat || Stored.bSnorm16AsFloat) ? Bytes * 2u : Bytes;
}

void UE::WebGPU::WebGPUStoredToTexels(EPixelFormat Format, const uint8* Stored, uint8* Out, uint32 NumBlocks)
{
	const FWebGPUFormatInfo& Info = WebGPUGetFormat(Format);
	const uint32 Values = NumBlocks * GPixelFormats[Format].BlockBytes / 2;   // 16-bit components of the converted formats
	auto Put16 = [Out](uint32 Index, uint16 Value) { FMemory::Memcpy(Out + Index * 2, &Value, 2); };
	if (Info.bA8AsRGBA)
	{
		for (uint32 Index = 0; Index < NumBlocks; ++Index) { Out[Index] = Stored[Index * 4 + 3]; }
	}
	else if (Info.bUnorm16AsFloat || Info.bSnorm16AsFloat)
	{
		for (uint32 Index = 0; Index < Values; ++Index)
		{
			float Value;
			FMemory::Memcpy(&Value, Stored + Index * 4, 4);
			Put16(Index, Info.bSnorm16AsFloat ? uint16(int16(FMath::RoundToInt(FMath::Clamp(Value, -1.0f, 1.0f) * 32767.0f)))
				: uint16(FMath::RoundToInt(FMath::Clamp(Value, 0.0f, 1.0f) * 65535.0f)));
		}
	}
	else if (Info.bUnorm16AsHalf || Info.bSnorm16AsHalf)
	{
		for (uint32 Index = 0; Index < Values; ++Index)
		{
			FFloat16 Half;
			FMemory::Memcpy(&Half.Encoded, Stored + Index * 2, 2);
			Put16(Index, Info.bSnorm16AsHalf ? uint16(int16(FMath::RoundToInt(FMath::Clamp(Half.GetFloat(), -1.0f, 1.0f) * 32767.0f)))
				: uint16(FMath::RoundToInt(FMath::Clamp(Half.GetFloat(), 0.0f, 1.0f) * 65535.0f)));
		}
	}
	else
	{
		FMemory::Memcpy(Out, Stored, uint64(NumBlocks) * GPixelFormats[Format].BlockBytes);
	}
}

bool UE::WebGPU::WebGPUReadStoredRows(WGPUBuffer Mapped, EPixelFormat Format, uint32 Rows, uint32 Columns, uint32 Pitch, uint8* OutTight, uint32 TightPitch)
{
	// Reads stay inside the mapping and never overlap (WebGPU refuses a range that overlaps one it already returned): each
	// starts at a multiple of 8 (Pitch and the chunk size are multiples of 256) and is a multiple of 4 long, rounded up into
	// the row's padding
	const FWebGPUFormatInfo& Info = WebGPUGetFormat(Format);
	const bool bConvert = Info.bA8AsRGBA || Info.bUnorm16AsFloat || Info.bSnorm16AsFloat || Info.bUnorm16AsHalf || Info.bSnorm16AsHalf;
	const uint32 BlockBytes = GPixelFormats[Format].BlockBytes;
	if (!bConvert && TightPitch % 4 == 0)
	{
		if (TightPitch == Pitch)
		{
			return wgpuBufferReadMappedRange(Mapped, 0, OutTight, size_t(Pitch) * Rows) == WGPUStatus_Success;
		}
		for (uint32 Row = 0; Row < Rows; ++Row)
		{
			if (wgpuBufferReadMappedRange(Mapped, size_t(Row) * Pitch, OutTight + uint64(Row) * TightPitch, TightPitch) != WGPUStatus_Success)
			{
				return false;
			}
		}
		return true;
	}
	alignas(16) uint8 Chunk[4096];
	const uint32 StoredBytes = WebGPUStoredBlockBytes(Format);   // 1 to 16, so whole blocks fill a chunk
	const uint32 ChunkBlocks = uint32(sizeof(Chunk)) / StoredBytes;
	for (uint32 Row = 0; Row < Rows; ++Row)
	{
		for (uint32 First = 0; First < Columns; First += ChunkBlocks)
		{
			const uint32 Blocks = FMath::Min(ChunkBlocks, Columns - First);
			const size_t Offset = size_t(Row) * Pitch + size_t(First) * StoredBytes;
			if (wgpuBufferReadMappedRange(Mapped, Offset, Chunk, Align(size_t(Blocks) * StoredBytes, size_t(4))) != WGPUStatus_Success)
			{
				return false;
			}
			uint8* Out = OutTight + uint64(Row) * TightPitch + uint64(First) * BlockBytes;
			if (bConvert)
			{
				WebGPUStoredToTexels(Format, Chunk, Out, Blocks);
			}
			else
			{
				FMemory::Memcpy(Out, Chunk, size_t(Blocks) * BlockBytes);
			}
		}
	}
	return true;
}

void FWebGPUDynamicRHI::ReadTextureRegion(FWebGPUTexture* Texture, FIntRect Rect, uint32 MipIndex, uint32 ArraySlice, TArray<uint8>& OutBytes, uint32& OutBytesPerPixel, uint32 Depth)
{
	Context->Flush();
	const FPixelFormatInfo& Info = GPixelFormats[Texture->GetDesc().Format];
	OutBytesPerPixel = Info.BlockBytes;
	const uint32 Width = Rect.Width(), Height = Rect.Height();
	const uint32 Columns = FMath::DivideAndRoundUp<uint32>(Width, Info.BlockSizeX);
	// a 3D texture's depth slices one after another (a staging surface of a volume readback holds them all)
	const uint32 Rows = FMath::DivideAndRoundUp<uint32>(Height, Info.BlockSizeY), Images = FMath::Max(Depth, 1u);
	const uint32 TightPitch = Columns * Info.BlockBytes;
	// the copy's rows as the WebGPU texture stores them (A8 as RGBA8, unorm16 as 32-bit floats), converted back to UE's below
	const uint32 Pitch = Align(Columns * WebGPUStoredBlockBytes(Texture->GetDesc().Format), 256u);
	OutBytes.SetNumZeroed(int32(uint64(TightPitch) * Rows * Images));
	FEvent* Done = FPlatformProcess::GetSynchEventFromPool(true);
	uint8* Out = OutBytes.GetData();
	GWebGPUExecutor.BeginAsync();
	// Keep is dropped on the executor, as before (not through DeferRelease); it is built from the caller's raw pointer.
	// Natively the map callback runs between closures, after this closure is destroyed, so the caller blocked in Done->Wait()
	// is released only after Keep goes. On the web a map error reported synchronously inside this closure releases the
	// caller first. That order is older than this change.
	GWebGPUExecutor.Enqueue([Keep = TRefCountPtr<FWebGPUTexture>(Texture), Rect, MipIndex, ArraySlice, Width, Height, Rows, Images, Columns, TightPitch, Pitch, Out, Done]()
	{
		WGPUBufferDescriptor Desc = WGPU_BUFFER_DESCRIPTOR_INIT;
		Desc.size = uint64(Pitch) * Rows * Images;
		Desc.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
		WGPUBuffer Staging = wgpuDeviceCreateBuffer(GWebGPU.Device, &Desc);
		WGPUCommandEncoder Encoder = wgpuDeviceCreateCommandEncoder(GWebGPU.Device, nullptr);
		WGPUTexelCopyTextureInfo Source = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
		Source.texture = Keep->GetTexture();
		Source.mipLevel = MipIndex;
		Source.origin = { uint32(Rect.Min.X), uint32(Rect.Min.Y), ArraySlice };
		WGPUTexelCopyBufferInfo Destination = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
		Destination.buffer = Staging;
		Destination.layout.bytesPerRow = Pitch;
		Destination.layout.rowsPerImage = Rows;
		const FPixelFormatInfo& Format = GPixelFormats[Keep->GetDesc().Format];
		WGPUExtent3D Extent = { uint32(AlignArbitrary(Width, Format.BlockSizeX)), uint32(AlignArbitrary(Height, Format.BlockSizeY)), Images };
		wgpuCommandEncoderCopyTextureToBuffer(Encoder, &Source, &Destination, &Extent);
		WGPUCommandBuffer Commands = wgpuCommandEncoderFinish(Encoder, nullptr);
		wgpuQueueSubmit(GWebGPU.Queue, 1, &Commands);
		wgpuCommandBufferRelease(Commands);
		wgpuCommandEncoderRelease(Encoder);
		struct FMapRequest { WGPUBuffer Staging; uint8* Out; uint32 Rows; uint32 TightPitch; uint32 Pitch; FEvent* Done; uint32 Columns; EPixelFormat Format; };
		FMapRequest* Request = new FMapRequest{ Staging, Out, Rows * Images, TightPitch, Pitch, Done, Columns, Keep->GetDesc().Format };
		WGPUBufferMapCallbackInfo Callback = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
		Callback.mode = WebGPUExecutorCallbackMode();   // runs on the executor (WebGPUPrivate.h); this waiter holds the async count
		Callback.userdata1 = Request;
		Callback.callback = [](WGPUMapAsyncStatus Status, WGPUStringView Message, void* User1, void*)
		{
			FMapRequest* Map = static_cast<FMapRequest*>(User1);
			if (Status == WGPUMapAsyncStatus_Success)
			{
				// Read without the bindings' wasm-heap copy of the mapping; a failed read leaves the whole output zeroed (rows already
				// read included), no log line
				if (!WebGPUReadStoredRows(Map->Staging, Map->Format, Map->Rows, Map->Columns, Map->Pitch, Map->Out, Map->TightPitch))
				{
					FMemory::Memzero(Map->Out, uint64(Map->TightPitch) * Map->Rows);
				}
				wgpuBufferUnmap(Map->Staging);
			}
			else
			{
				UE_LOGF(LogWebGPU, Error, "Readback map failed (%d): %ls", int32(Status), *WebGPUToString(Message));
			}
			// destroyed, not only released: a released map-read buffer keeps its mapping memory until a garbage collection
			WebGPUDeferDestroy(Map->Staging);
			Map->Done->Trigger();
			delete Map;
		};
		wgpuBufferMapAsync(Staging, WGPUMapMode_Read, 0, uint64(Pitch) * Rows * Images, Callback);
	});
	{
		check(!GWebGPUExecutor.IsExecutorThread());   // the executor delivers the callback this waits for: it would deadlock
		FWebGPUScopedWait Timed(EWebGPUWait::ReadSurface);
		Done->Wait();
	}
	GWebGPUExecutor.EndAsync();
	FPlatformProcess::ReturnSynchEventToPool(Done);
}

namespace
{
	/** Block-compressed formats (BC1-BC7, ASTC): a readback holds blocks, not texels */
	bool IsBlockCompressed(EPixelFormat Format)
	{
		const FPixelFormatInfo& Info = GPixelFormats[Format];
		return WebGPUGetFormat(Format).bCompressed || Info.BlockSizeX > 1 || Info.BlockSizeY > 1 || Info.BlockSizeZ > 1;
	}

	/** UE-415364: the decode pass of a block-compressed readback. A full-target triangle; each fragment is one texel of the band,
	 *  decoded by the device (textureLoad) into an RGBA8 target in FColor's byte order (B, G, R, A; BC4 as grey, as an R8 read
	 *  here) or an RGBA16F one (an FFloat16Color, the texel as a shader sees it). In a fragment shader, not a compute one: SwiftShader (Chrome without a GPU) returns zeros for compressed
	 *  texels read in compute shaders and decodes them in fragment shaders, the stage every device samples them in. An sRGB
	 *  texture's texels are encoded back to sRGB: the read returns the stored values, as a read of an sRGB RGBA8 texture does.
	 *  Reads are clamped to the mip: a rect past its edge repeats the last texel, never reads outside the texture */
	const char* DecodeBlocksWGSL = R"WGSL(
struct Params { Origin : vec2u, Flags : u32, Pad : u32 };   // Flags: 1 sRGB, 2 FColor's byte order, 4 one channel as grey
@group(0) @binding(0) var Source : texture_2d<f32>;
@group(0) @binding(1) var<uniform> P : Params;
@vertex fn vs(@builtin(vertex_index) Vertex : u32) -> @builtin(position) vec4f {
	let Corner = vec2f(f32((Vertex << 1u) & 2u), f32(Vertex & 2u));
	return vec4f(Corner * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0), 0.0, 1.0);
}
fn ToSrgb(C : f32) -> f32 {
	let L = clamp(C, 0.0, 1.0);
	return select(1.055 * pow(L, 1.0 / 2.4) - 0.055, L * 12.92, L <= 0.0031308);
}
@fragment fn fs(@builtin(position) Position : vec4f) -> @location(0) vec4f {
	let Last = textureDimensions(Source, 0) - vec2u(1u, 1u);
	var V = textureLoad(Source, min(P.Origin + vec2u(Position.xy), Last), 0);
	if ((P.Flags & 1u) != 0u) { V = vec4f(ToSrgb(V.r), ToSrgb(V.g), ToSrgb(V.b), V.a); }
	if ((P.Flags & 4u) != 0u) { V = vec4f(V.r, V.r, V.r, 1.0); }
	if ((P.Flags & 2u) != 0u) { V = V.bgra; }
	return V;
}
)WGSL";

	struct FDecodePipeline
	{
		WGPURenderPipeline Pipeline = nullptr;
		WGPUBindGroupLayout Layout = nullptr;
	};

	/** The pipeline writing TargetFormat (RGBA8Unorm or RGBA16Float), made on first use; executor */
	FDecodePipeline& DecodePipeline(WGPUTextureFormat TargetFormat)
	{
		static FDecodePipeline Decode[2];
		FDecodePipeline& Entry = Decode[TargetFormat == WGPUTextureFormat_RGBA16Float ? 1 : 0];
		if (!Entry.Pipeline)
		{
			WGPUShaderSourceWGSL Code = WGPU_SHADER_SOURCE_WGSL_INIT;
			Code.code = WebGPUString(DecodeBlocksWGSL);
			WGPUShaderModuleDescriptor ModuleDesc = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
			ModuleDesc.nextInChain = &Code.chain;
			WGPUShaderModule Module = wgpuDeviceCreateShaderModule(GWebGPU.Device, &ModuleDesc);
			WGPUColorTargetState Target = WGPU_COLOR_TARGET_STATE_INIT;
			Target.format = TargetFormat;
			WGPUFragmentState Fragment = WGPU_FRAGMENT_STATE_INIT;
			Fragment.module = Module;
			Fragment.entryPoint = WebGPUString("fs");
			Fragment.targetCount = 1;
			Fragment.targets = &Target;
			WGPURenderPipelineDescriptor Desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
			Desc.label = WebGPUString("UE59ReadbackDecodeBlocks");
			Desc.vertex.module = Module;
			Desc.vertex.entryPoint = WebGPUString("vs");
			Desc.primitive.topology = WGPUPrimitiveTopology_TriangleList;
			Desc.fragment = &Fragment;
			Entry.Pipeline = wgpuDeviceCreateRenderPipeline(GWebGPU.Device, &Desc);
			Entry.Layout = wgpuRenderPipelineGetBindGroupLayout(Entry.Pipeline, 0);
			wgpuShaderModuleRelease(Module);
		}
		return Entry;
	}

	/** A refused block-compressed read: a warning naming the texture and why, for the first 16 (a caller may read every frame) */
	void LogRefusedCompressedRead(const TCHAR* Function, FWebGPUTexture* Texture, FIntRect Rect, uint32 MipIndex, uint32 ArraySlice, const TCHAR* Reason)
	{
		static std::atomic<int32> Logged { 0 };
		const int32 Count = Logged.fetch_add(1);
		if (Count < 16)
		{
			UE_LOGF(LogWebGPU, Warning, "%ls of block-compressed texture %ls (%ls %dx%d) rect %dx%d at (%d,%d) mip %u slice %u refused: %ls; it returns zeros%ls",
				Function, *Texture->GetName().ToString(), GPixelFormats[Texture->GetDesc().Format].Name, Texture->GetDesc().Extent.X, Texture->GetDesc().Extent.Y,
				Rect.Width(), Rect.Height(), Rect.Min.X, Rect.Min.Y, MipIndex, ArraySlice, Reason, Count == 15 ? TEXT(" (further refusals are not logged)") : TEXT(""));
		}
	}
}

bool FWebGPUDynamicRHI::ReadCompressedRegion(FWebGPUTexture* Texture, FIntRect Rect, uint32 MipIndex, uint32 ArraySlice, bool bHalf, uint8* Out, const TCHAR* Function)
{
	static_assert(PLATFORM_LITTLE_ENDIAN, "the decode writes FColor's bytes as B, G, R, A");
	const FRHITextureDesc& Desc = Texture->GetDesc();
	const uint32 Width = uint32(FMath::Max(Rect.Width(), 0)), Height = uint32(FMath::Max(Rect.Height(), 0));
	const uint32 TexelBytes = bHalf ? 8u : 4u;
	const uint64 TightBytes = uint64(Width) * Height * TexelBytes;
	if (TightBytes == 0)
	{
		return true;
	}
	// the device's limits (WebGPU's defaults where they were not read)
	const uint64 BufferLimit = GWebGPU.Limits.maxBufferSize ? GWebGPU.Limits.maxBufferSize : (256ull << 20);
	const uint32 TextureLimit = GWebGPU.Limits.maxTextureDimension2D ? GWebGPU.Limits.maxTextureDimension2D : 8192u;
	const uint32 Pitch = Align(Width * TexelBytes, 256u);
	const uint32 Layers = Desc.IsTextureCube() ? uint32(Desc.ArraySize) * 6u : uint32(Desc.ArraySize);
	const TCHAR* Refusal = nullptr;
	if (Desc.IsTexture3D())
	{
		Refusal = TEXT("3D textures are not decoded");
	}
	else if (Rect.Min.X < 0 || Rect.Min.Y < 0 || MipIndex >= uint32(Desc.NumMips) || ArraySlice >= FMath::Max(Layers, 1u))
	{
		Refusal = TEXT("the rect, mip or slice is outside the texture");
	}
	else if (Width > TextureLimit || TightBytes > uint64(MAX_int32) || uint64(Pitch) * Height > BufferLimit)
	{
		Refusal = TEXT("the decoded rect is larger than one readback buffer");
	}
	if (Refusal)
	{
		LogRefusedCompressedRead(Function, Texture, Rect, MipIndex, ArraySlice, Refusal);
		return false;
	}
	{
		static TSet<EPixelFormat> LoggedFormats;
		static FCriticalSection LoggedSection;
		FScopeLock Lock(&LoggedSection);
		if (!LoggedFormats.Contains(Desc.Format))
		{
			LoggedFormats.Add(Desc.Format);
			UE_LOGF(LogWebGPU, Display, "WEBGPU_READBACK_DECODE %ls: reads of block-compressed %ls textures are decoded on the GPU (first: %ls %dx%d)",
				Function, GPixelFormats[Desc.Format].Name, *Texture->GetName().ToString(), int32(Width), int32(Height));
		}
	}
	Context->Flush();
	// Bands of rows (the decode target within 64 MB and the device's 2D size), each rendered then copied into one map-read buffer
	const uint32 BandRows = uint32(FMath::Clamp<uint64>((64ull << 20) / Pitch, 1, FMath::Min(Height, TextureLimit)));
	std::atomic<bool> bRead { false };
	FEvent* Done = FPlatformProcess::GetSynchEventFromPool(true);
	const uint32 Flags = bHalf ? 0u : (2u | (Desc.Format == PF_BC4 ? 4u : 0u));
	GWebGPUExecutor.BeginAsync();
	GWebGPUExecutor.Enqueue([Keep = TRefCountPtr<FWebGPUTexture>(Texture), Rect, MipIndex, ArraySlice, Width, Height, TexelBytes, Pitch, BandRows, bHalf, Flags, Out, Done, &bRead]()
	{
		// Here, not on the caller's thread: the executor makes the texture object (and sets its format) on first use
		WGPUTexture Source = Keep->GetTexture();
		const FWebGPUFormatInfo& Info = WebGPUGetFormat(Keep->GetDesc().Format);
		const bool bSrgb = Keep->Format != Info.Format && Keep->Format == Info.SrgbFormat;
		const WGPUTextureFormat TargetFormat = bHalf ? WGPUTextureFormat_RGBA16Float : WGPUTextureFormat_RGBA8Unorm;
		FDecodePipeline& Decode = DecodePipeline(TargetFormat);
		WGPUTextureViewDescriptor ViewDesc = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
		ViewDesc.format = Keep->Format;
		ViewDesc.dimension = WGPUTextureViewDimension_2D;
		ViewDesc.baseMipLevel = MipIndex;
		ViewDesc.mipLevelCount = 1;
		ViewDesc.baseArrayLayer = ArraySlice;
		ViewDesc.arrayLayerCount = 1;
		WGPUTextureView View = wgpuTextureCreateView(Source, &ViewDesc);
		WGPUTextureDescriptor TargetDesc = WGPU_TEXTURE_DESCRIPTOR_INIT;
		TargetDesc.label = WebGPUString("UE59ReadbackDecodeTarget");
		TargetDesc.size = { Width, BandRows, 1 };
		TargetDesc.format = TargetFormat;
		TargetDesc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc;
		WGPUTexture Target = wgpuDeviceCreateTexture(GWebGPU.Device, &TargetDesc);
		WGPUTextureView TargetView = wgpuTextureCreateView(Target, nullptr);
		WGPUBufferDescriptor StagingDesc = WGPU_BUFFER_DESCRIPTOR_INIT;
		StagingDesc.size = uint64(Pitch) * Height;
		StagingDesc.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
		WGPUBuffer Staging = wgpuDeviceCreateBuffer(GWebGPU.Device, &StagingDesc);
		WGPUCommandEncoder Encoder = wgpuDeviceCreateCommandEncoder(GWebGPU.Device, nullptr);
		for (uint32 First = 0; First < Height; First += BandRows)
		{
			const uint32 Rows = FMath::Min(BandRows, Height - First);
			const uint32 Params[4] = { uint32(Rect.Min.X), uint32(Rect.Min.Y) + First, Flags | (bSrgb ? 1u : 0u), 0 };
			WGPUBuffer ParamsBuffer = WebGPUCreateBufferWithData(WGPUBufferUsage_Uniform, sizeof(Params), 0, Params, sizeof(Params));
			WGPUBindGroupEntry Entries[2] = { WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT };
			Entries[0].binding = 0; Entries[0].textureView = View;
			Entries[1].binding = 1; Entries[1].buffer = ParamsBuffer; Entries[1].offset = 0; Entries[1].size = sizeof(Params);
			WGPUBindGroupDescriptor GroupDesc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
			GroupDesc.layout = Decode.Layout;
			GroupDesc.entryCount = 2;
			GroupDesc.entries = Entries;
			WGPUBindGroup Group = wgpuDeviceCreateBindGroup(GWebGPU.Device, &GroupDesc);
			WGPURenderPassColorAttachment Attachment = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
			Attachment.view = TargetView;
			Attachment.loadOp = WGPULoadOp_Clear;
			Attachment.storeOp = WGPUStoreOp_Store;
			WGPURenderPassDescriptor PassDesc = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
			PassDesc.colorAttachmentCount = 1;
			PassDesc.colorAttachments = &Attachment;
			WGPURenderPassEncoder Pass = wgpuCommandEncoderBeginRenderPass(Encoder, &PassDesc);
			wgpuRenderPassEncoderSetPipeline(Pass, Decode.Pipeline);
			wgpuRenderPassEncoderSetBindGroup(Pass, 0, Group, 0, nullptr);
			wgpuRenderPassEncoderSetViewport(Pass, 0.0f, 0.0f, float(Width), float(Rows), 0.0f, 1.0f);
			wgpuRenderPassEncoderSetScissorRect(Pass, 0, 0, Width, Rows);
			wgpuRenderPassEncoderDraw(Pass, 3, 1, 0, 0);
			wgpuRenderPassEncoderEnd(Pass);
			wgpuRenderPassEncoderRelease(Pass);
			// the band's rows, in order after its pass (the next band's pass draws into the same target)
			WGPUTexelCopyTextureInfo Band = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
			Band.texture = Target;
			WGPUTexelCopyBufferInfo Destination = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
			Destination.buffer = Staging;
			Destination.layout.offset = uint64(First) * Pitch;
			Destination.layout.bytesPerRow = Pitch;
			Destination.layout.rowsPerImage = Rows;
			const WGPUExtent3D Extent = { Width, Rows, 1 };
			wgpuCommandEncoderCopyTextureToBuffer(Encoder, &Band, &Destination, &Extent);
			wgpuBindGroupRelease(Group);
			wgpuBufferRelease(ParamsBuffer);   // the encoder keeps it until the pass ran
		}
		WGPUCommandBuffer Commands = wgpuCommandEncoderFinish(Encoder, nullptr);
		wgpuQueueSubmit(GWebGPU.Queue, 1, &Commands);
		wgpuCommandBufferRelease(Commands);
		wgpuCommandEncoderRelease(Encoder);
		wgpuTextureViewRelease(TargetView);
		wgpuTextureViewRelease(View);
		WebGPUDeferDestroy(Target);
		struct FMapRequest { WGPUBuffer Staging; uint8* Out; uint32 Rows; uint32 Columns; uint32 Pitch; uint32 TightPitch; bool bHalf; FEvent* Done; std::atomic<bool>* bRead; };
		FMapRequest* Request = new FMapRequest{ Staging, Out, Height, Width, Pitch, Width * TexelBytes, bHalf, Done, &bRead };
		WGPUBufferMapCallbackInfo Callback = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
		Callback.mode = WebGPUExecutorCallbackMode();   // runs on the executor (WebGPUPrivate.h); this waiter holds the async count
		Callback.userdata1 = Request;
		Callback.callback = [](WGPUMapAsyncStatus Status, WGPUStringView Message, void* User1, void*)
		{
			FMapRequest* Map = static_cast<FMapRequest*>(User1);
			if (Status == WGPUMapAsyncStatus_Success)
			{
				// the rows without their padding, as an RGBA8 or RGBA16F readback (no conversion), without the bindings' wasm-heap copy
				if (WebGPUReadStoredRows(Map->Staging, Map->bHalf ? PF_FloatRGBA : PF_R8G8B8A8, Map->Rows, Map->Columns, Map->Pitch, Map->Out, Map->TightPitch))
				{
					Map->bRead->store(true);
				}
				else
				{
					FMemory::Memzero(Map->Out, uint64(Map->TightPitch) * Map->Rows);
				}
				wgpuBufferUnmap(Map->Staging);
			}
			else
			{
				UE_LOGF(LogWebGPU, Error, "Readback decode map failed (%d): %ls", int32(Status), *WebGPUToString(Message));
			}
			WebGPUDeferDestroy(Map->Staging);
			Map->Done->Trigger();
			delete Map;
		};
		wgpuBufferMapAsync(Staging, WGPUMapMode_Read, 0, uint64(Pitch) * Height, Callback);
	});
	{
		check(!GWebGPUExecutor.IsExecutorThread());   // the executor delivers the callback this waits for: it would deadlock
		FWebGPUScopedWait Timed(EWebGPUWait::ReadSurface);
		Done->Wait();
	}
	GWebGPUExecutor.EndAsync();
	FPlatformProcess::ReturnSynchEventToPool(Done);
	if (!bRead.load())
	{
		LogRefusedCompressedRead(Function, Texture, Rect, MipIndex, ArraySlice, TEXT("the decoded texels could not be read back"));
		return false;
	}
	return true;
}

/** The texture's array layer for a read: a cube's six faces per array index (a face past the last, the flags' default, reads face 0) */
static uint32 ReadLayer(const FWebGPUTexture* Texture, int32 ArrayIndex, ECubeFace CubeFace)
{
	return Texture->GetDesc().IsTextureCube() ? uint32(ArrayIndex * 6 + (CubeFace < CubeFace_MAX ? int32(CubeFace) : 0)) : uint32(ArrayIndex);
}

void FWebGPUDynamicRHI::RHIReadSurfaceData(FRHITexture* TextureRHI, FIntRect Rect, TArray<FColor>& OutData, FReadSurfaceDataFlags InFlags)
{
	FWebGPUTexture* Texture = static_cast<FWebGPUTexture*>(TextureRHI);
	const int32 Count = Rect.Width() * Rect.Height();
	const EPixelFormat Format = Texture->GetDesc().Format;
	const uint32 Layer = ReadLayer(Texture, InFlags.GetArrayIndex(), InFlags.GetCubeFace());
	if (IsBlockCompressed(Format))
	{
		// UE-415364: the readback of a block-compressed texture holds blocks (8 or 16 bytes per 4x4 or larger block), which the
		// convert loop below read as one pixel each, Width x Height of them: 16x past the array for 4x4 blocks. Decoded on the
		// GPU instead, straight into OutData, every texel of the rect (block-aligned or not): BC4 (one channel) grey and opaque as
		// an R8 read here, BC5 as R8G8 (blue 0), the others as RGBA. Zeros and a warning line when refused (OutData is cleared
		// first: a reused array keeps no earlier read's texels)
		OutData.SetNumUninitialized(FMath::Max(Count, 0));
		FMemory::Memzero(OutData.GetData(), OutData.Num() * sizeof(FColor));
		ReadCompressedRegion(Texture, Rect, InFlags.GetMip(), Layer, false, reinterpret_cast<uint8*>(OutData.GetData()), TEXT("ReadSurfaceData"));
		return;
	}
	TArray<uint8> Bytes;
	uint32 BytesPerPixel = 0;
	ReadTextureRegion(Texture, Rect, InFlags.GetMip(), Layer, Bytes, BytesPerPixel);
	OutData.SetNumUninitialized(Count);
	if (uint64(Bytes.Num()) < uint64(FMath::Max(Count, 0)) * BytesPerPixel)
	{
		// never read past the readback (its rows are whole blocks of the format; only 1x1 blocks get here)
		UE_LOGF(LogWebGPU, Error, "ReadSurfaceData of %ls (%ls): the readback holds %d bytes, %d texels of %u bytes need more; it returns zeros",
			*Texture->GetName().ToString(), GPixelFormats[Format].Name, Bytes.Num(), Count, BytesPerPixel);
		FMemory::Memzero(OutData.GetData(), OutData.Num() * sizeof(FColor));
		return;
	}
	const bool bBackBufferBGRA = Texture->bIsBackBuffer && Texture->Viewport && Texture->Viewport->SurfaceFormat == WGPUTextureFormat_BGRA8Unorm;
	// The back buffer is PF_B8G8R8A8 to UE whatever the surface's format; an rgba8unorm surface (the browser's
	// preferred format on Linux) reads back in RGBA order
	const bool bBackBufferRGBA = Texture->bIsBackBuffer && Texture->Viewport && Texture->Viewport->SurfaceFormat == WGPUTextureFormat_RGBA8Unorm;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const uint8* Pixel = Bytes.GetData() + uint64(Index) * BytesPerPixel;
		FColor& Color = OutData[Index];
		if ((Format == PF_B8G8R8A8 && !bBackBufferRGBA) || bBackBufferBGRA)
		{
			Color = FColor(Pixel[2], Pixel[1], Pixel[0], Pixel[3]);
		}
		else if (Format == PF_R8G8B8A8)
		{
			Color = FColor(Pixel[0], Pixel[1], Pixel[2], Pixel[3]);
		}
		else if (Format == PF_FloatRGBA)
		{
			const FFloat16Color* Half = reinterpret_cast<const FFloat16Color*>(Pixel);
			Color = FLinearColor(Half->R.GetFloat(), Half->G.GetFloat(), Half->B.GetFloat(), Half->A.GetFloat()).ToFColor(false);
		}
		else if (Format == PF_A2B10G10R10)
		{
			// the mobile tier's scene colour (rgb10a2unorm: R in the low 10 bits) was copied byte by byte,
			// so every mobile EngineTest screenshot showed contour rings (G = 4R mod 256)
			uint32 Packed;
			FMemory::Memcpy(&Packed, Pixel, sizeof(Packed));
			auto To8 = [](uint32 Value) { return uint8((Value * 255 + 511) / 1023); };
			Color = FColor(To8(Packed & 1023), To8((Packed >> 10) & 1023), To8((Packed >> 20) & 1023), uint8((Packed >> 30) * 85));
		}
		else if (Format == PF_FloatR11G11B10 || (Format == PF_FloatRGB && GWebGPU.bSM5))
		{
			// rg11b10ufloat (PF_FloatRGB is stored as it on the desktop tier, WebGPUFormats.cpp)
			FFloat3Packed Packed;
			FMemory::Memcpy(&Packed, Pixel, sizeof(uint32));
			Color = Packed.ToLinearColor().ToFColor(false);
		}
		else if (BytesPerPixel == 1)
		{
			Color = FColor(Pixel[0], Pixel[0], Pixel[0], 255);
		}
		else
		{
			Color = FColor(Pixel[0], BytesPerPixel > 1 ? Pixel[1] : 0, BytesPerPixel > 2 ? Pixel[2] : 0, BytesPerPixel > 3 ? Pixel[3] : 255);
		}
	}
}

void FWebGPUDynamicRHI::RHIReadSurfaceFloatData(FRHITexture* TextureRHI, FIntRect Rect, TArray<FFloat16Color>& OutData, ECubeFace CubeFace, int32 ArrayIndex, int32 MipIndex)
{
	FWebGPUTexture* Texture = static_cast<FWebGPUTexture*>(TextureRHI);
	const int32 Count = Rect.Width() * Rect.Height();
	// (cleared first: a reused array keeps no earlier read's texels when this read is refused or fails)
	OutData.SetNumUninitialized(FMath::Max(Count, 0));
	FMemory::Memzero(OutData.GetData(), OutData.Num() * sizeof(FFloat16Color));
	const uint32 Slice = ReadLayer(Texture, ArrayIndex, CubeFace);
	if (IsBlockCompressed(Texture->GetDesc().Format))
	{
		// UE-415364: a BC1 or BC4 block is 8 bytes, sizeof(FFloat16Color), so the copy below took Width x Height of them from an
		// array of blocks (16x past it). Decoded on the GPU into halves instead, the texels a shader sampling it sees (BC6H keeps
		// its range above 1; an sRGB texture's stored values, as ReadSurfaceData)
		ReadCompressedRegion(Texture, Rect, uint32(MipIndex), Slice, true, reinterpret_cast<uint8*>(OutData.GetData()), TEXT("ReadSurfaceFloatData"));
		return;
	}
	TArray<uint8> Bytes;
	uint32 BytesPerPixel = 0;
	ReadTextureRegion(Texture, Rect, uint32(MipIndex), Slice, Bytes, BytesPerPixel);
	if (BytesPerPixel == sizeof(FFloat16Color) && uint64(Bytes.Num()) >= uint64(FMath::Max(Count, 0)) * sizeof(FFloat16Color))
	{
		FMemory::Memcpy(OutData.GetData(), Bytes.GetData(), Count * sizeof(FFloat16Color));
	}
}

// ----------------------------------------------------------------------------------------------------------------------
// Fences and staging surfaces

void FWebGPUGPUFence::Wait(FRHICommandListImmediate& RHICmdList, FRHIGPUMask GPUMask) const
{
	// a write still recorded in the command list has no serial or work-done callback yet: execute it first
	if (NumPendingWriteCommands.GetValue() != 0)
	{
		RHICmdList.ImmediateFlush(EImmediateFlushType::DispatchToRHIThread);
	}
	// The write to wait for is the latest one when the wait starts (this RHI translates on the render thread, so after the flush
	// every recorded write has its serial); later Clears or writes do not move it. Below Issued, only Clears came since it and
	// nothing outstanding can signal the fence.
	const uint64 Target = Written.load();
	if (Target < Issued.load() || Done.load() >= Target)
	{
		return;
	}
	// both waits below (and the idle fallback) are for work-done callbacks the executor delivers: it would deadlock
	check(!GWebGPUExecutor.IsExecutorThread());
	if (CVarFenceWaitDrain.GetValueOnAnyThread() == 0)
	{
		// The fence's work-done callback covers the work submitted up to the fence (RHIWriteGPUFence submits it), so wait for that
		// alone; the executor runs the callback while this thread waits. A queue drain (RHIBlockUntilGPUIdle) also submitted and
		// waited for everything recorded since: the mobile renderer's occlusion feedback, reading a frame three back, then waited
		// for the frame being recorded too, about 90 ms every third frame.
		FWebGPUScopedWait Timed(EWebGPUWait::FenceWait);
		const double Deadline = FPlatformTime::Seconds() + 10.0;
		while (Done.load() < Target && FPlatformTime::Seconds() < Deadline)
		{
			FPlatformProcess::SleepNoStats(0.001f);   // 1 ms: shorter sleeps spin on some platforms
		}
	}
	while (Done.load() < Target)
	{
		GWebGPURHI->RHIBlockUntilGPUIdle();
	}
}

FGPUFenceRHIRef FWebGPUDynamicRHI::RHICreateGPUFence(const FName& Name)
{
	return new FWebGPUGPUFence(Name);
}

void FWebGPUDynamicRHI::RHIMapStagingSurface(FRHITexture* TextureRHI, FRHIGPUFence* Fence, void*& OutData, int32& OutWidth, int32& OutHeight, uint32 GPUIndex)
{
	FWebGPUTexture* Texture = static_cast<FWebGPUTexture*>(TextureRHI);
	const FRHITextureDesc& Desc = Texture->GetDesc();
	OutWidth = Desc.Extent.X;
	OutHeight = Desc.Extent.Y;
	{
		FScopeLock Lock(&LocksSection);
		if (FStagingMap* Mapped = StagingMaps.Find(TextureRHI))
		{
			// Mapped already: the first map's bytes stay valid and unchanged until the last unmap
			WebGPUNoteNestedLock(TEXT("staging surface was mapped again"), GWarnedNestedSurfaceMap);
			++Mapped->Depth;
			OutData = Mapped->Bytes.GetData();
			return;
		}
	}
	TArray<uint8> Bytes;
	uint32 BytesPerPixel = 0;
	if (Texture->Readback && Texture->Readback->Issued.load() > 0)
	{
		// Its copies were mapped when submitted (RHICopyTexture): wait until every copy issued so far has resolved, then take
		// the texture's contents with every copy that landed applied in order, each at its DestPosition (UE-413060): the
		// extent's size in UE's block layout at the extent's pitch, the texels no copy wrote zeros. Each map gets its own copy
		// of those bytes, freed at its last unmap
		FWebGPUReadbackLanding& Landing = *Texture->Readback;
		const FPixelFormatInfo& Info = GPixelFormats[Desc.Format];
		const uint64 ExtentBytes = uint64(FMath::DivideAndRoundUp<uint32>(uint32(Desc.Extent.X), Info.BlockSizeX)) * Info.BlockBytes
			* FMath::DivideAndRoundUp<uint32>(uint32(Desc.Extent.Y), Info.BlockSizeY);
		WebGPUWaitAndTakeNewest(Context, Landing, Landing.Issued.load(), ExtentBytes, TEXT("CPU-readback texture map"), &Bytes);
	}
	else
	{
		// a volume staging surface (FRHIGPUTextureReadback of a 3D texture) maps every depth slice, BufferHeight rows apart
		ReadTextureRegion(Texture, FIntRect(0, 0, Desc.Extent.X, Desc.Extent.Y), 0, 0, Bytes, BytesPerPixel,
			Desc.IsTexture3D() ? uint32(Desc.Depth) : 1u);
	}
	FScopeLock Lock(&LocksSection);
	FStagingMap& Stored = StagingMaps.Add(TextureRHI, FStagingMap{ MoveTemp(Bytes), 1 });
	OutData = Stored.Bytes.GetData();
}

void FWebGPUDynamicRHI::RHIUnmapStagingSurface(FRHITexture* TextureRHI, uint32 GPUIndex)
{
	// only the last of nested maps frees the bytes; an unmap while not mapped does nothing, as before
	FScopeLock Lock(&LocksSection);
	if (FStagingMap* Mapped = StagingMaps.Find(TextureRHI); Mapped && --Mapped->Depth <= 0)
	{
		StagingMaps.Remove(TextureRHI);
	}
}
