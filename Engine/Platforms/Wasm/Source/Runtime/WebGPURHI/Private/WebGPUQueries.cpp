// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Timestamp and occlusion queries.
// GPU time per pass from pass timestamp writes (-WebGPUTimestamps=N, WebGPUQueries.h).

#include "WebGPUQueries.h"
#include "WebGPUBindGroups.h"
#include "WebGPURenderBundles.h"
#include "Misc/CommandLine.h"
#include "HAL/PlatformProcess.h"
#include "HAL/IConsoleManager.h"
#include "Async/Async.h"
#include <atomic>

using namespace UE::WebGPU;

namespace
{
	constexpr uint32 MaxTimedPasses = 512;   // per submission; passes past it get no timestamps, and the frame publishes without them
	constexpr int32 NumSets = 64;            // submissions in flight with their readback pending (about 5 a frame; 16 ran out on
	                                         // a desktop whose readbacks lag a few frames, and the untimed submissions read as GPU idle)

	/**
	 * A timestamp query set's check (CreateCheckedTimestampQuerySet). WebKit backs timestamp query sets from a pool its GPU
	 * process shares across pages and never releases, and a set it cannot back comes without an error: only a pass that
	 * writes into it fails, and with it the whole command buffer (a black frame)
	 */
	enum class EQuerySetCheck : uint8 { None, Pending, Usable, Unusable };

	/**
	 * A submission's pass timing: its passes write the shared query set (FTimestamps::QuerySet) from slot 0 and are resolved
	 * into this set's readback buffers. WebGPU runs a later submission's writes after an earlier one's resolve, so the slots
	 * are free again once their resolve is encoded; only the readback buffers wait for the GPU
	 */
	struct FTimestampSet
	{
		WGPUBuffer Resolve = nullptr;   // QueryResolve | CopySrc
		WGPUBuffer Read = nullptr;      // MapRead | CopyDst
		TArray<FString> Names;          // per pass, in slot order
		uint32 Frame = 0;               // the render frame of its submission
		uint32 Epoch = 0;               // GTimingEpoch when it started recording
		bool bBusy = false;             // recording, or its map is pending
		bool bEndAnchored = false;      // slot pair 0 is an empty anchor pass; each pass is timed from the end before it (GBeginStuck)
	};

	constexpr int32 MaxFrameSpans = 16 * int32(MaxTimedPasses);   // pass spans kept per frame; a frame with more usable passes is untimed

	/** A pass's begin and end timestamps, in nanoseconds */
	struct FPassSpan
	{
		uint64 Begin = 0;
		uint64 End = 0;
	};

	/** What a frame's usable passes cover, in nanoseconds */
	struct FPassSpanUnion
	{
		uint64 BusyNs = 0;      // covered by at least one pass
		uint64 OverlapNs = 0;   // the part of BusyNs before the PrevFrameEnd given to UnionOfPassSpans
		uint64 LastEnd = 0;     // the latest pass end; 0 without a pass
	};

	/**
	 * The time covered by at least one of Spans (each has a begin other than 0 and an end after it). Sorted by begin and swept
	 * once, a span counts from the later of its begin and the latest end before it, so time that spans share counts once
	 */
	FPassSpanUnion UnionOfPassSpans(TArray<FPassSpan>& Spans, uint64 PrevFrameEnd)
	{
		Spans.Sort([](const FPassSpan& A, const FPassSpan& B) { return A.Begin < B.Begin; });
		FPassSpanUnion Union;
		for (const FPassSpan& Span : Spans)
		{
			const uint64 From = FMath::Max(Span.Begin, Union.LastEnd);
			if (Span.End > From)
			{
				Union.BusyNs += Span.End - From;
				const uint64 Before = FMath::Min(Span.End, PrevFrameEnd);
				Union.OverlapNs += Before > From ? Before - From : 0;
				Union.LastEnd = Span.End;
			}
		}
		return Union;
	}

	/** A render frame's GPU ms for the log lines */
	struct FFrameGpuMs
	{
		double BusyMs = 0.0;      // the time covered by its usable passes (gpu_ms); known once the frame is closed
		double SpanMs = 0.0;      // the sum of its passes' begin-to-end times, the value published before the union
		                          // (span_ms; as then, a pass whose begin was not written counts its end)
		double OverlapMs = 0.0;   // the part of BusyMs before PrevFrameEnd (overlap_ms)
	};

	struct FTimestamps
	{
		FTimestampSet Sets[NumSets];
		int32 Current = -1;   // the set this submission records into
		WGPUQuerySet QuerySet = nullptr;   // MaxTimedPasses * 2 slots, shared by every submission
		std::atomic<uint8> QuerySetCheck { uint8(EQuerySetCheck::None) };
		WGPUPassTimestampWrites Writes = WGPU_PASS_TIMESTAMP_WRITES_INIT;
		// Accumulated since the last line
		TMap<FString, double> PassMs;
		TMap<uint32, FFrameGpuMs> FrameMs;   // per render frame read back
		TSet<uint32> UntimedFrames;     // frames with a submission that found no free set or an unchecked query set, or with more
		                                // usable passes than MaxFrameSpans: not published, and left out of gpu_ms, span_ms, overlap_ms
		double TotalMs = 0.0;
		uint64 Timed = 0, Untimed = 0;
		bool bNoFreeSet = false;   // this submission had a pass and found every set busy, or the query set not checked yet
		uint32 LastReportFrame = 0;
		bool bStarted = false;
		// The frame being read back; a later frame's first readback closes it (which frames publish: LastGPUFrameMs, WebGPUQueries.h)
		uint32 SumFrame = 0;
		uint32 SumEpoch = 0;   // the epoch of SumFrame's sets
		TArray<FPassSpan> FrameSpans;   // SumFrame's usable passes read back so far (the first MaxFrameSpans of them)
		uint64 PrevFrameEnd = 0;        // the latest end among the kept passes of the last closed frame that had one, for overlap_ms
		// The stuck begin check (GBeginStuck): the earliest begin among SumFrame's usable passes, that of the last closed frame
		// that had one, whether a pass of SumFrame began no later than that, and the closed frames in a row that did
		uint64 SumFrameMinBegin = 0;
		uint64 PrevFrameMinBegin = 0;
		bool bSumFrameStaleBegin = false;
		int32 StaleBeginFrames = 0;
		uint64 LastStaleBegin = 0, LastStaleBeginBefore = 0;   // the last stale begin seen and the begin it was compared with, for the log
	};

	/**
	 * Closed frames in a row with a stale begin before pass timing stops using begin timestamps. A pass of a later frame always
	 * begins after the first pass of the frame before began (one queue runs them in submission order), so a begin that is not
	 * later is not the pass's own: an Intel Arc A770 in Chrome and Edge kept one begin value in every pass while the ends
	 * advanced (UE-411822, UE-413256). A frame with such a pass never publishes (the last value stays); after this many in a
	 * row the passes are timed from the end timestamp before them instead (GBeginStuck)
	 */
	constexpr int32 StaleBeginFramesForFallback = 3;
	/**
	 * The begin-of-pass timestamps did not advance (StaleBeginFramesForFallback): from then on each submission's first timed
	 * pass is preceded by an empty compute pass (the anchor), and a pass's time runs from the latest end timestamp before it in
	 * its submission (the anchor's or the previous pass's) to its own end. End timestamps are the ones that work on such an
	 * adapter; one submission's passes run back to back, so the time between two ends is the later pass's (plus any untimed
	 * work between them). Executor only; stays on for the run
	 */
	bool GBeginStuck = false;

	std::atomic<double> GLastGPUFrameMs { -1.0 };
	// The frame a timestamp set belongs to: the executor's, the frame of its next present (OnFramePresented). The render thread's
	// counter runs a frame ahead of the executor's submits when the frame rate is uncapped
	std::atomic<uint32> GExecutorFrame { 1 };
	// Counts the times GPU frame timing was turned off, so a frame read back before a stop is never published after a restart
	std::atomic<uint32> GTimingEpoch { 0 };
	std::atomic<bool> GTimingWasRequested { false };

	FTimestamps& TimestampState()
	{
		static FTimestamps Timestamps;
		return Timestamps;
	}


	/** What a check's callback needs: where the set's handle and state live (static storage), and the set it checked */
	struct FQuerySetCheck
	{
		WGPUQuerySet* Handle = nullptr;
		std::atomic<uint8>* State = nullptr;
		WGPUQuerySet Checked = nullptr;
		uint32 Count = 0;
		const TCHAR* What = nullptr;
		void (*OnUnusable)() = nullptr;
	};

	/**
	 * Executor: makes the timestamp query set *Handle of Count slots and checks it with one write in a command buffer that is
	 * never submitted, inside a validation error scope. *State goes from Pending to Usable or Unusable when the scope reports
	 * (about a frame); no pass writes into the set before Usable (EQuerySetCheck). A result applies only to the set it
	 * checked: a set released or made again meanwhile keeps its own state. One log line either way
	 */
	void CreateCheckedTimestampQuerySet(WGPUQuerySet& Handle, std::atomic<uint8>& State, uint32 Count, const TCHAR* What, void (*OnUnusable)())
	{
		State.store(uint8(EQuerySetCheck::Pending));
		wgpuDevicePushErrorScope(GWebGPU.Device, WGPUErrorFilter_Validation);
		WGPUQuerySetDescriptor Desc = WGPU_QUERY_SET_DESCRIPTOR_INIT;
		Desc.type = WGPUQueryType_Timestamp;
		Desc.count = Count;
		Handle = wgpuDeviceCreateQuerySet(GWebGPU.Device, &Desc);
		if (Handle)
		{
			WGPUPassTimestampWrites Writes = WGPU_PASS_TIMESTAMP_WRITES_INIT;
			Writes.querySet = Handle;
			Writes.beginningOfPassWriteIndex = 0;
			Writes.endOfPassWriteIndex = 1;
			WGPUComputePassDescriptor PassDesc = WGPU_COMPUTE_PASS_DESCRIPTOR_INIT;
			PassDesc.timestampWrites = &Writes;
			WGPUCommandEncoder Encoder = wgpuDeviceCreateCommandEncoder(GWebGPU.Device, nullptr);
			WGPUComputePassEncoder Pass = wgpuCommandEncoderBeginComputePass(Encoder, &PassDesc);
			wgpuComputePassEncoderEnd(Pass);
			wgpuComputePassEncoderRelease(Pass);
			WGPUCommandBuffer Commands = wgpuCommandEncoderFinish(Encoder, nullptr);   // validation reports here at the latest
			if (Commands)
			{
				wgpuCommandBufferRelease(Commands);
			}
			wgpuCommandEncoderRelease(Encoder);
		}
		GWebGPUExecutor.BeginAsync();   // native Dawn: the executor polls ProcessEvents while the pop is outstanding
		WGPUPopErrorScopeCallbackInfo Info = WGPU_POP_ERROR_SCOPE_CALLBACK_INFO_INIT;
		Info.mode = UE::WebGPU::WebGPUExecutorCallbackMode();   // runs on the executor (WebGPUPrivate.h)
		Info.userdata1 = new FQuerySetCheck{ &Handle, &State, Handle, Count, What, OnUnusable };
		Info.callback = [](WGPUPopErrorScopeStatus Status, WGPUErrorType Type, WGPUStringView Message, void* UserData1, void*)
		{
			GWebGPUExecutor.EndAsync();
			const FQuerySetCheck Check = *static_cast<FQuerySetCheck*>(UserData1);
			delete static_cast<FQuerySetCheck*>(UserData1);
			if (*Check.Handle != Check.Checked || !Check.Checked)
			{
				if (!Check.Checked)
				{
					Check.State->store(uint8(EQuerySetCheck::Unusable));
					UE_LOGF(LogWebGPU, Warning, "WebGPU timestamps: disabled for %ls (no query set could be made)", Check.What);
					if (Check.OnUnusable) { Check.OnUnusable(); }
				}
				return;   // released or made again meanwhile (RHI shutdown): that set has its own check
			}
			const bool bUsable = Status == WGPUPopErrorScopeStatus_Success && Type == WGPUErrorType_NoError;
			Check.State->store(uint8(bUsable ? EQuerySetCheck::Usable : EQuerySetCheck::Unusable));
			if (bUsable)
			{
				UE_LOGF(LogWebGPU, Display, "WebGPU timestamps: verified the query set for %ls (%u slots)", Check.What, Check.Count);
			}
			else
			{
				UE_LOGF(LogWebGPU, Warning, "WebGPU timestamps: disabled for %ls (query set invalid: %ls); no pass writes into it",
					Check.What, Status == WGPUPopErrorScopeStatus_Success ? *WebGPUToString(Message).Replace(TEXT("\n"), TEXT(" ")) : TEXT("no error scope result"));
				if (Check.OnUnusable) { Check.OnUnusable(); }
			}
		};
		wgpuDevicePopErrorScope(GWebGPU.Device, Info);
	}

#if !UE_BUILD_SHIPPING
	/**
	 * Test hook, -WebGPUTestStuckBeginTimestamp: every pass's begin timestamp reads the first begin ever read back, as on the
	 * adapters of UE-413256 (an end that advances, a begin that keeps one value). Applied to the values read back, so the
	 * check and the fallback see what such an adapter returns
	 */
	bool TestStuckBeginTimestamp()
	{
		static const bool bOn = FParse::Param(FCommandLine::Get(), TEXT("WebGPUTestStuckBeginTimestamp"));
		return bOn;
	}
#endif

	int32 TimestampInterval()
	{
		static const int32 N = []() { int32 Value = 0; FParse::Value(FCommandLine::Get(), TEXT("WebGPUTimestamps="), Value); return FMath::Max(Value, 0); }();
		return N;
	}

	void ReportTimestamps()
	{
		FTimestamps& T = TimestampState();
		if (TimestampInterval() <= 0)
		{
			return;   // -WebGPUGPUTime alone: no line
		}
		const uint32 Frame = GExecutorFrame.load(std::memory_order_relaxed);
		if (!T.bStarted)
		{
			T.bStarted = true;
			T.LastReportFrame = Frame;
			return;
		}
		if (Frame < T.LastReportFrame || Frame - T.LastReportFrame > 1000000)
		{
			T.LastReportFrame = Frame;   // The frame counter restarts (shutdown sets it to ~0)
			return;
		}
		const uint32 Frames = Frame - T.LastReportFrame;
		if (Frames < uint32(TimestampInterval()))
		{
			return;
		}
		T.LastReportFrame = Frame;
		T.PassMs.ValueSort([](double A, double B) { return A > B; });
		FString Top;
		int32 Count = 0;
		for (const TPair<FString, double>& Pair : T.PassMs)
		{
			if (Count++ == 16) { break; }
			Top += FString::Printf(TEXT(" %s=%.2f"), *Pair.Key.Replace(TEXT(" "), TEXT("_")), Pair.Value / Frames);
		}
		// Gpu_ms over the frames whose submissions were all timed and that stayed within MaxFrameSpans, not over every frame of
		// the interval
		double TimedMs = 0.0, SpanMs = 0.0, OverlapMs = 0.0;
		int32 TimedFrames = 0;
		for (auto It = T.FrameMs.CreateIterator(); It; ++It)
		{
			if (It.Key() >= T.SumFrame)
			{
				continue;   // still being read back: the next line counts it whole
			}
			if (!T.UntimedFrames.Contains(It.Key()))
			{
				TimedMs += It.Value().BusyMs;
				SpanMs += It.Value().SpanMs;
				OverlapMs += It.Value().OverlapMs;
				++TimedFrames;
			}
			It.RemoveCurrent();
		}
		UE_LOGF(LogWebGPU, Display, "WEBGPU_GPU frame=%u frames=%u gpu_ms=%.2f timed_frames=%d passes=%d timed_submits=%llu untimed_submits=%llu top (per frame of the interval):%ls",
			Frame, Frames, TimedFrames ? TimedMs / TimedFrames : 0.0, TimedFrames, T.PassMs.Num(), (unsigned long long)T.Timed, (unsigned long long)T.Untimed, *Top);
		// The same frames by the sum of their passes' begin-to-end times (span_ms is above gpu_ms where spans overlap or a begin
		// was not written), and the part of gpu_ms before the latest end kept for the last closed frame that had a usable pass
		UE_LOGF(LogWebGPU, Display, "WEBGPU_SPANS frame=%u frames=%u span_ms=%.2f overlap_ms=%.2f",
			Frame, Frames, TimedFrames ? SpanMs / TimedFrames : 0.0, TimedFrames ? OverlapMs / TimedFrames : 0.0);
		T.PassMs.Reset();
		T.TotalMs = 0.0;
		T.Timed = T.Untimed = 0;
	}
}

// ----------------------------------------------------------------------------------------------------------------------
// The engine's timestamp queries (RQT_AbsoluteTime, WebGPUQueries.h)

namespace
{
	// Timestamp points per submission (queries past them have no result). Each point's empty compute pass writes two slots,
	// its beginning and its end: the browsers' bindings pass an unset write index on as a number, which validation rejects
	constexpr uint32 MaxEngineTimestamps = 256;
	constexpr uint32 SlotsPerTimestamp = 2;
	// Submissions in flight with their readback pending. The engine ends all of a measurement's queries before it reads any
	// (the GPU benchmark: about 500, and this RHI submits at every command list), so the pool is large; a set's GPU objects
	// are made on its first use (4 KB each)
	constexpr int32 NumEngineTimestampSets = 1024;

	struct FEngineTimestampSlot
	{
		TRefCountPtr<FWebGPURenderQuery> Query;
		uint32 Generation = 0;
		uint32 Index = 0;   // the timestamp it reads (queries ended in the same render pass share one)
	};

	struct FEngineTimestampSet
	{
		WGPUQuerySet QuerySet = nullptr;
		WGPUBuffer Resolve = nullptr;   // QueryResolve | CopySrc
		WGPUBuffer Read = nullptr;      // MapRead | CopyDst
		TArray<FEngineTimestampSlot> Slots;
		uint32 Written = 0;             // query slots written into the set (two per timestamp point)
		bool bBusy = false;             // recording, or its map is pending
		std::atomic<bool> bMapped{false};
	};

	struct FEngineTimestamps
	{
		FEngineTimestampSet Sets[NumEngineTimestampSets];
		int32 Current = -1;
		TArray<FEngineTimestampSlot> Pending;   // ended inside the open render pass: written right after it
	};

	FEngineTimestamps& EngineTimestampState()
	{
		static FEngineTimestamps State;
		return State;
	}

	/** The result store and the generation check happen together (the map callback runs on the executor while the render thread
	 *  reads and re-begins queries) */
	FCriticalSection GEngineTimestampLock;

	/** The latest point read back, in microseconds (map callbacks, which run one at a time in submission order) */
	uint64 GLastTimestampMicros = 0;

	/** A waiting read timed out: later reads do not wait until a readback arrives (each would wait its full time) */
	std::atomic<bool> GTimestampReadbackStalled{false};

	/** Sets whose readback is pending */
	std::atomic<int32> GEngineTimestampMapsPending{0};

	/** The last timestamp result RHIGetRenderQueryResult returned, in microseconds (its value when a query has none) */
	std::atomic<uint64> GLastTimestampReadMicros{0};

	/**
	 * The engine's measurement: timestamp queries ended and not read yet, with when they were ended (render thread; the
	 * executor reads them). A measured interval runs from its first query's end to the engine's read, across any number of
	 * submissions. A query the engine never reads (released unread) leaves the set after UnreadExpirySeconds.
	 */
	constexpr double UnreadExpirySeconds = 10.0;
	FCriticalSection GUnreadLock;
	TMap<const FWebGPURenderQuery*, double> GUnreadQueries;
	std::atomic<int32> GUnreadCount{0};

	void NoteTimestampEnded(const FWebGPURenderQuery* Query)
	{
		FScopeLock Scope(&GUnreadLock);
		GUnreadQueries.Add(Query, FPlatformTime::Seconds());
		GUnreadCount.store(GUnreadQueries.Num());
	}

	void NoteTimestampRead(const FWebGPURenderQuery* Query)
	{
		if (GUnreadCount.load() == 0)
		{
			return;
		}
		FScopeLock Scope(&GUnreadLock);
		GUnreadQueries.Remove(Query);
		GUnreadCount.store(GUnreadQueries.Num());
	}

	bool AnyTimestampUnread()
	{
		if (GUnreadCount.load() == 0)
		{
			return false;
		}
		FScopeLock Scope(&GUnreadLock);
		const double Now = FPlatformTime::Seconds();
		for (auto It = GUnreadQueries.CreateIterator(); It; ++It)
		{
			if (Now - It.Value() > UnreadExpirySeconds)
			{
				It.RemoveCurrent();
			}
		}
		GUnreadCount.store(GUnreadQueries.Num());
		return GUnreadQueries.Num() > 0;
	}

	/** A query whose timestamp could not be written: ready, with no result (RHIGetRenderQueryResult returns false) */
	void SetNoTimestamp(FEngineTimestampSlot& Slot)
	{
		{
			FScopeLock Scope(&GEngineTimestampLock);
			if (Slot.Query->Generation.load() == Slot.Generation)
			{
				Slot.Query->Result.store(0);
				Slot.Query->bReady.store(true);
			}
		}
		DeferRelease(Slot.Query);
	}

	/** Executor: a set whose readback finished drops its query references here, not in the map callback */
	void RecycleEngineTimestampSet(FEngineTimestampSet& Set)
	{
		for (FEngineTimestampSlot& Slot : Set.Slots) { DeferRelease(Slot.Query); }
		Set.Slots.Reset();
		Set.Written = 0;
		Set.bMapped.store(false);
		Set.bBusy = false;
	}

	/** Executor: this submission's set, or nullptr when every set still waits on its readback or one cannot be made */
	FEngineTimestampSet* CurrentEngineTimestampSet()
	{
		FEngineTimestamps& E = EngineTimestampState();
		if (E.Current >= 0)
		{
			return &E.Sets[E.Current];
		}
		for (int32 Index = 0; Index < NumEngineTimestampSets; ++Index)
		{
			FEngineTimestampSet& Set = E.Sets[Index];
			if (Set.bBusy && Set.bMapped.load())
			{
				RecycleEngineTimestampSet(Set);
			}
			if (Set.bBusy)
			{
				continue;
			}
			if (!Set.QuerySet)
			{
				WGPUQuerySetDescriptor Desc = WGPU_QUERY_SET_DESCRIPTOR_INIT;
				Desc.type = WGPUQueryType_Timestamp;
				Desc.count = MaxEngineTimestamps * SlotsPerTimestamp;
				Set.QuerySet = wgpuDeviceCreateQuerySet(GWebGPU.Device, &Desc);
				WGPUBufferDescriptor BufferDesc = WGPU_BUFFER_DESCRIPTOR_INIT;
				BufferDesc.size = MaxEngineTimestamps * SlotsPerTimestamp * sizeof(uint64);
				BufferDesc.usage = WGPUBufferUsage_QueryResolve | WGPUBufferUsage_CopySrc;
				Set.Resolve = wgpuDeviceCreateBuffer(GWebGPU.Device, &BufferDesc);
				BufferDesc.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
				Set.Read = wgpuDeviceCreateBuffer(GWebGPU.Device, &BufferDesc);
				if (!Set.QuerySet || !Set.Resolve || !Set.Read)
				{
					if (Set.QuerySet) { wgpuQuerySetRelease(Set.QuerySet); Set.QuerySet = nullptr; }
					if (Set.Resolve) { wgpuBufferRelease(Set.Resolve); Set.Resolve = nullptr; }
					if (Set.Read) { wgpuBufferRelease(Set.Read); Set.Read = nullptr; }
					static bool bLogged = false;
					if (!bLogged) { bLogged = true; UE_LOGF(LogWebGPU, Warning, "WebGPU timestamp queries: could not create a query set; those queries have no result"); }
					return nullptr;
				}
			}
			Set.bBusy = true;
			E.Current = Index;
			return &Set;
		}
		return nullptr;
	}

	/** Executor, outside any pass: one empty compute pass writes the timestamp the queries read */
	void WriteEngineTimestamp(WGPUCommandEncoder Encoder, TArray<FEngineTimestampSlot>& Queries)
	{
		if (Queries.Num() == 0)
		{
			return;
		}
		FEngineTimestampSet* Set = Encoder ? CurrentEngineTimestampSet() : nullptr;
		if (!Set || Set->Written + SlotsPerTimestamp > MaxEngineTimestamps * SlotsPerTimestamp)
		{
			static bool bLogged = false;
			if (!bLogged && Encoder)
			{
				bLogged = true;
				UE_LOGF(LogWebGPU, Warning, "WebGPU timestamp queries: %ls; those queries have no result (logged once)",
					Set ? TEXT("a submission ended more queries than a set holds") : TEXT("every set still waits on its readback"));
			}
			for (FEngineTimestampSlot& Slot : Queries) { SetNoTimestamp(Slot); }
			Queries.Reset();
			return;
		}
		WGPUPassTimestampWrites Writes = WGPU_PASS_TIMESTAMP_WRITES_INIT;
		Writes.querySet = Set->QuerySet;
		Writes.beginningOfPassWriteIndex = Set->Written;       // the queries read this one
		Writes.endOfPassWriteIndex = Set->Written + 1;
		WGPUComputePassDescriptor Desc = WGPU_COMPUTE_PASS_DESCRIPTOR_INIT;
		Desc.timestampWrites = &Writes;
		WGPUComputePassEncoder Pass = wgpuCommandEncoderBeginComputePass(Encoder, &Desc);
		wgpuComputePassEncoderEnd(Pass);
		wgpuComputePassEncoderRelease(Pass);
		for (FEngineTimestampSlot& Slot : Queries)
		{
			Slot.Index = Set->Written;
			Set->Slots.Add(MoveTemp(Slot));
		}
		Set->Written += SlotsPerTimestamp;
		Queries.Reset();
	}

	/** Executor, before the context's encoder finishes (no pass is open): resolves this submission's timestamps */
	void ResolveEngineTimestamps(WGPUCommandEncoder Encoder)
	{
		FEngineTimestamps& E = EngineTimestampState();
		WriteEngineTimestamp(Encoder, E.Pending);   // ended in a render pass the submit closed
		if (E.Current < 0 || !Encoder)
		{
			return;
		}
		FEngineTimestampSet& Set = E.Sets[E.Current];
		if (Set.Written)
		{
			wgpuCommandEncoderResolveQuerySet(Encoder, Set.QuerySet, 0, Set.Written, Set.Resolve, 0);
			wgpuCommandEncoderCopyBufferToBuffer(Encoder, Set.Resolve, 0, Set.Read, 0, uint64(Set.Written) * sizeof(uint64));
		}
	}

	/** Executor, after the context's submit: maps the set; its callback stores the queries' results */
	void OnEngineTimestampsSubmitted()
	{
		FEngineTimestamps& E = EngineTimestampState();
		if (E.Current < 0)
		{
			return;
		}
		const int32 Index = E.Current;
		E.Current = -1;
		FEngineTimestampSet& Set = E.Sets[Index];
		if (Set.Written == 0)
		{
			RecycleEngineTimestampSet(Set);
			return;
		}
		GWebGPUExecutor.BeginAsync();   // native Dawn: the executor polls ProcessEvents while the map is pending
		WGPUBufferMapCallbackInfo Callback = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
		Callback.mode = WebGPUExecutorCallbackMode();   // runs on the executor (WebGPUPrivate.h)
		Callback.userdata1 = reinterpret_cast<void*>(intptr_t(Index));
		Callback.callback = [](WGPUMapAsyncStatus Status, WGPUStringView, void* User1, void*)
		{
			FEngineTimestampSet& Set = EngineTimestampState().Sets[int32(intptr_t(User1))];
			const uint64* Ticks = Status == WGPUMapAsyncStatus_Success
				? static_cast<const uint64*>(wgpuBufferGetConstMappedRange(Set.Read, 0, size_t(Set.Written) * sizeof(uint64))) : nullptr;
			// Each point's time in the engine's microseconds (WebGPU timestamps are nanoseconds), or 0, "no result". Readbacks
			// arrive in submission order, so a point must be later than every point before it: a browser that quantizes or
			// clamps its timestamps can return 0 or a value that does not advance, and a difference that is not positive is
			// no measurement (the engine divides by it)
			TArray<uint64, TInlineAllocator<64>> PointMicros;
			PointMicros.SetNumZeroed(Set.Written / SlotsPerTimestamp);
			for (int32 Point = 0; Ticks && Point < PointMicros.Num(); ++Point)
			{
				const uint64 Micros = Ticks[Point * SlotsPerTimestamp] / 1000;
				if (Micros > GLastTimestampMicros)
				{
					PointMicros[Point] = Micros;
					GLastTimestampMicros = Micros;
				}
			}
			{
				FScopeLock Scope(&GEngineTimestampLock);
				for (FEngineTimestampSlot& Slot : Set.Slots)
				{
					if (Slot.Query->Generation.load() == Slot.Generation)   // a later end of the same query wins
					{
						Slot.Query->Result.store(PointMicros[Slot.Index / SlotsPerTimestamp]);
						Slot.Query->bReady.store(true);
					}
				}
			}
			GTimestampReadbackStalled.store(false);
			if (Status == WGPUMapAsyncStatus_Success)
			{
				wgpuBufferUnmap(Set.Read);
			}
			Set.bMapped.store(true);   // the executor recycles it (its references are released there)
			GEngineTimestampMapsPending.fetch_sub(1);
			GWebGPUExecutor.EndAsync();
		};
		GEngineTimestampMapsPending.fetch_add(1);
		wgpuBufferMapAsync(Set.Read, WGPUMapMode_Read, 0, size_t(Set.Written) * sizeof(uint64), Callback);
	}
}

bool UE::WebGPU::EngineTimestampsSupported()
{
	return GSupportsTimestampRenderQueries;   // the device has the timestamp-query feature (WebGPUDevice.cpp)
}

void UE::WebGPU::EndTimestampQuery(FWebGPURenderQuery* Query, uint32 Generation)
{
	FEngineTimestamps& E = EngineTimestampState();
	E.Pending.Add({ Query, Generation, 0 });
	if (InsideRenderPass())
	{
		return;   // WebGPU has no timestamp inside a pass: OnRenderPassClosed writes it right after the pass
	}
	EndPassIfOpen();   // an ended pass held open for merging, the pending clears and an open compute pass come before it
	EnsureEncoder();
	WriteEngineTimestamp(Exec().Encoder, E.Pending);
}

void UE::WebGPU::OnRenderPassClosed(WGPUCommandEncoder Encoder)
{
	WriteEngineTimestamp(Encoder, EngineTimestampState().Pending);
}

bool UE::WebGPU::TimestampsPendingInPass()
{
	return EngineTimestampState().Pending.Num() > 0;
}

bool UE::WebGPU::TimestampMeasurementOpen()
{
	// from a query's end until the engine reads it, across submissions; also queries ended in this submission and readbacks
	// still pending
	const FEngineTimestamps& E = EngineTimestampState();
	return E.Pending.Num() > 0 || (E.Current >= 0 && E.Sets[E.Current].Written > 0) || GEngineTimestampMapsPending.load() > 0
		|| AnyTimestampUnread();
}

void UE::WebGPU::ReleaseTimestampQueries()
{
	FEngineTimestamps& E = EngineTimestampState();
	E.Pending.Reset();
	for (FEngineTimestampSet& Set : E.Sets)
	{
		Set.Slots.Reset();
		if (Set.QuerySet) { wgpuQuerySetRelease(Set.QuerySet); Set.QuerySet = nullptr; }
		if (Set.Resolve) { wgpuBufferRelease(Set.Resolve); Set.Resolve = nullptr; }
		if (Set.Read) { wgpuBufferRelease(Set.Read); Set.Read = nullptr; }
		Set.Written = 0;
		Set.bBusy = false;
		Set.bMapped.store(false);
	}
	E.Current = -1;
	GEngineTimestampMapsPending.store(0);
	FTimestamps& T = TimestampState();
	if (T.QuerySet) { wgpuQuerySetRelease(T.QuerySet); T.QuerySet = nullptr; }
	T.QuerySetCheck.store(uint8(EQuerySetCheck::None));
}

// The GPU frame time (stat unit's GPU Time and the GPU profiler's frame time, given to the profiler at RHIEndFrame) is the
// RHI's pass timing, on every tier: it does not depend on GSupportsTimestampRenderQueries, which only says whether the engine's
// RQT_AbsoluteTime queries are GPU timestamps and stays off on the mobile tiers so the GPU benchmark (SM5-only shaders) does
// not draw there (WebGPUDevice.cpp). Without the device's timestamp-query feature no pass is timed and no frame time publishes.
// Off by default in Shipping, which has no stat unit or GPU profiler to read it (dynamic resolution and -WebGPUGPUTime still
// turn the timing on there)
static TAutoConsoleVariable<int32> CVarWebGPUGPUFrameTime(
	TEXT("r.WebGPU.GPUFrameTime"),
	UE_BUILD_SHIPPING ? 0 : 1,
	TEXT("1 (default outside Shipping): measure the GPU frame time (stat unit's GPU Time, the GPU profiler's frame time) from ")
	TEXT("pass timestamps on every tier where the device has the timestamp-query feature. 0 (default in Shipping): only with ")
	TEXT("-WebGPUGPUTime or while dynamic resolution runs (r.DynamicRes.OperationMode > 0); stat unit's GPU Time is then blank."),
	ECVF_Default);

bool UE::WebGPU::GPUFrameTimeRequested()
{
	static const bool bRequested = FParse::Param(FCommandLine::Get(), TEXT("WebGPUGPUTime"));
	// Also with r.WebGPU.GPUFrameTime (on by default) and whenever dynamic resolution runs (r.DynamicRes.OperationMode > 0):
	// this GPU time is its only input on this RHI. Read each call, as either can change after start-up; with both off (and no
	// -WebGPUGPUTime or -WebGPUTimestamps) no pass timestamps are written
	static IConsoleVariable* const DynamicResMode = IConsoleManager::Get().FindConsoleVariable(TEXT("r.DynamicRes.OperationMode"));
	const bool bNow = bRequested || CVarWebGPUGPUFrameTime.GetValueOnAnyThread() > 0 || (DynamicResMode && DynamicResMode->GetInt() > 0);
	if (!bNow)
	{
		// Timing is off (or was just turned off): no frame time, so no reader keeps acting on the last one measured, and
		// readbacks still in flight belong to an ended epoch
		if (GTimingWasRequested.exchange(false))
		{
			GTimingEpoch.fetch_add(1);
		}
		GLastGPUFrameMs.store(-1.0, std::memory_order_relaxed);
	}
	else
	{
		GTimingWasRequested.store(true);
	}
	return bNow;
}

void UE::WebGPU::OnFramePresented(uint64 Frame)
{
	// The executor, after the present's submit: submissions from here on belong to the next frame
	GExecutorFrame.store(uint32(Frame) + 1, std::memory_order_relaxed);
}

double UE::WebGPU::LastGPUFrameMs()
{
	return GPUFrameTimeRequested() ? GLastGPUFrameMs.load(std::memory_order_relaxed) : -1.0;
}

bool UE::WebGPU::TimestampLogRequested()
{
	return TimestampInterval() > 0;
}

bool UE::WebGPU::TimestampsRequested()
{
	return TimestampInterval() > 0 || GPUFrameTimeRequested();
}

bool UE::WebGPU::TimestampsEnabled()
{
	// The device's feature once; the request each call (dynamic resolution can turn GPU timing on after start-up)
	static const bool bFeature = []()
	{
		const bool bHas = wgpuDeviceHasFeature(GWebGPU.Device, WGPUFeatureName_TimestampQuery) != 0;
		UE_LOGF(LogWebGPU, Display, "WebGPU timestamps: %ls", bHas ? TEXT("available") : TEXT("unavailable (the device has no timestamp-query feature)"));
		return bHas;
	}();
	return bFeature && TimestampsRequested() && TimestampState().QuerySetCheck.load() != uint8(EQuerySetCheck::Unusable);
}

const WGPUPassTimestampWrites* UE::WebGPU::NextPassTimestamps(const TCHAR* Name)
{
	if (!TimestampsEnabled())
	{
		return nullptr;
	}
	FTimestamps& T = TimestampState();
	if (!T.QuerySet && T.QuerySetCheck.load() == uint8(EQuerySetCheck::None))
	{
		// Pass timing is dynamic resolution's only GPU time on this RHI: if its query set cannot be used, dynamic resolution
		// stops (the engine reads GRHISupportsDynamicResolution every frame) and the view keeps its static screen percentage,
		// instead of reading a stale or empty GPU time
		CreateCheckedTimestampQuerySet(T.QuerySet, T.QuerySetCheck, MaxTimedPasses * 2, TEXT("pass timing"), []()
		{
			GLastGPUFrameMs.store(-1.0, std::memory_order_relaxed);
			// the game thread reads the flag; the check's callback runs on the executor, which is not the game thread
			AsyncTask(ENamedThreads::GameThread, []() { GRHISupportsDynamicResolution = false; });
		});
	}
	if (T.Current < 0 && (T.bNoFreeSet || T.QuerySetCheck.load() != uint8(EQuerySetCheck::Usable)))
	{
		// the query set's check is not back (about a frame), or an earlier pass of this submission went untimed: the whole
		// submission stays untimed and its frame is marked untimed, so that frame does not publish (LastGPUFrameMs, WebGPUQueries.h)
		T.bNoFreeSet = true;
		return nullptr;
	}
	if (T.Current < 0)
	{
		for (int32 Index = 0; Index < NumSets; ++Index)
		{
			FTimestampSet& Set = T.Sets[Index];
			if (Set.bBusy)
			{
				continue;
			}
			if (!Set.Resolve)
			{
				WGPUBufferDescriptor BufferDesc = WGPU_BUFFER_DESCRIPTOR_INIT;
				BufferDesc.size = MaxTimedPasses * 2 * sizeof(uint64);
				BufferDesc.usage = WGPUBufferUsage_QueryResolve | WGPUBufferUsage_CopySrc;
				Set.Resolve = wgpuDeviceCreateBuffer(GWebGPU.Device, &BufferDesc);
				BufferDesc.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
				Set.Read = wgpuDeviceCreateBuffer(GWebGPU.Device, &BufferDesc);
			}
			Set.bBusy = true;
			Set.Names.Reset();
			Set.Epoch = GTimingEpoch.load();
			Set.bEndAnchored = GBeginStuck;
			T.Current = Index;
			if (Set.bEndAnchored)
			{
				// The anchor: an empty compute pass whose end timestamp the submission's first timed pass is timed from. No pass
				// is open here (both callers end the open pass and ensure the encoder before they ask for timestamp writes)
				Set.Names.Add(FString());
				WGPUPassTimestampWrites Anchor = WGPU_PASS_TIMESTAMP_WRITES_INIT;
				Anchor.querySet = T.QuerySet;
				Anchor.beginningOfPassWriteIndex = 0;   // both indices: the browsers' bindings reject an unset one
				Anchor.endOfPassWriteIndex = 1;
				WGPUComputePassDescriptor AnchorDesc = WGPU_COMPUTE_PASS_DESCRIPTOR_INIT;
				AnchorDesc.timestampWrites = &Anchor;
				WGPUComputePassEncoder AnchorPass = wgpuCommandEncoderBeginComputePass(Exec().Encoder, &AnchorDesc);
				wgpuComputePassEncoderEnd(AnchorPass);
				wgpuComputePassEncoderRelease(AnchorPass);
			}
			break;
		}
		if (T.Current < 0)
		{
			T.bNoFreeSet = true;
			return nullptr;   // every set still waits on its readback
		}
	}
	FTimestampSet& Set = T.Sets[T.Current];
	if (uint32(Set.Names.Num()) >= MaxTimedPasses)
	{
		return nullptr;
	}
	const uint32 Slot = uint32(Set.Names.Num());
	Set.Names.Add(TimestampInterval() <= 0 ? FString() : Name && *Name ? FString(Name) : FString(TEXT("unnamed")));   // Unnamed for -WebGPUGPUTime alone
	T.Writes = WGPU_PASS_TIMESTAMP_WRITES_INIT;
	T.Writes.querySet = T.QuerySet;
	T.Writes.beginningOfPassWriteIndex = Slot * 2;
	T.Writes.endOfPassWriteIndex = Slot * 2 + 1;
	return &T.Writes;
}

void UE::WebGPU::ResolveTimestamps(WGPUCommandEncoder Encoder)
{
	ResolveEngineTimestamps(Encoder);   // the engine's timestamp queries
	FTimestamps& T = TimestampState();
	if (T.Current < 0 || !Encoder)
	{
		return;
	}
	FTimestampSet& Set = T.Sets[T.Current];
	const uint32 Queries = uint32(Set.Names.Num()) * 2;
	if (Queries)
	{
		wgpuCommandEncoderResolveQuerySet(Encoder, T.QuerySet, 0, Queries, Set.Resolve, 0);
		wgpuCommandEncoderCopyBufferToBuffer(Encoder, Set.Resolve, 0, Set.Read, 0, uint64(Queries) * sizeof(uint64));
	}
}

void UE::WebGPU::OnTimestampsSubmitted()
{
	OnEngineTimestampsSubmitted();   // the engine's timestamp queries
	FTimestamps& T = TimestampState();
	// A set this submission started recording is finished (mapped and released) even if timing was turned off meanwhile
	if (T.Current < 0 && !TimestampsEnabled())
	{
		T.bNoFreeSet = false;
		return;
	}
	if (T.Current < 0)
	{
		T.Untimed += T.bNoFreeSet ? 1 : 0;
		if (T.bNoFreeSet)
		{
			T.UntimedFrames.Add(GExecutorFrame.load(std::memory_order_relaxed));
		}
		T.bNoFreeSet = false;
		ReportTimestamps();
		return;
	}
	const int32 Index = T.Current;
	T.Current = -1;
	FTimestampSet& Set = T.Sets[Index];
	if (Set.Names.Num() == 0)
	{
		Set.bBusy = false;
		ReportTimestamps();
		return;
	}
	++T.Timed;
	Set.Frame = GExecutorFrame.load(std::memory_order_relaxed);
	GWebGPUExecutor.BeginAsync();   // native Dawn: the executor polls ProcessEvents while the map is pending
	WGPUBufferMapCallbackInfo Callback = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
	Callback.mode = WebGPUExecutorCallbackMode();   // runs on the executor (WebGPUPrivate.h)
	Callback.userdata1 = reinterpret_cast<void*>(intptr_t(Index));
	Callback.callback = [](WGPUMapAsyncStatus Status, WGPUStringView, void* User1, void*)
	{
		FTimestamps& T = TimestampState();
		FTimestampSet& Set = T.Sets[int32(intptr_t(User1))];
		const int32 Passes = Set.Names.Num();
		const uint64* Ticks = Status == WGPUMapAsyncStatus_Success
			? static_cast<const uint64*>(wgpuBufferGetConstMappedRange(Set.Read, 0, size_t(Passes) * 2 * sizeof(uint64))) : nullptr;
#if !UE_BUILD_SHIPPING
		TArray<uint64> StuckTicks;
		if (Ticks && TestStuckBeginTimestamp())
		{
			static uint64 StuckBegin = 0;
			StuckTicks = TArray<uint64>(Ticks, Passes * 2);
			for (int32 Pass = 0; Pass < Passes; ++Pass)
			{
				StuckBegin = StuckBegin ? StuckBegin : StuckTicks[Pass * 2];
				StuckTicks[Pass * 2] = StuckBegin;
			}
			Ticks = StuckTicks.GetData();
		}
#endif
		// Each pass's span: its begin to its end, or for an end-anchored set the latest end before it in the submission to its
		// end. Unusable (0, 0): an unwritten begin or an end not after it. A begin no later than the first begin of the frame
		// before is stale (StaleBeginFramesForFallback)
		TArray<FPassSpan, TInlineAllocator<64>> Spans;
		TArray<double, TInlineAllocator<64>> SpanMs;   // the log's per-pass figure (span_ms, the pass list): as before, by begin
		Spans.SetNumZeroed(Ticks ? Passes : 0);       // timestamps a pass whose begin was not written counts its end
		SpanMs.SetNumZeroed(Ticks ? Passes : 0);
		bool bStaleBegin = false;
		const bool bClosesFrame = Set.Frame != T.SumFrame;
		const uint64 FrameBeforeBegin = bClosesFrame && T.SumFrameMinBegin ? T.SumFrameMinBegin : T.PrevFrameMinBegin;
		uint64 PrevEnd = 0;
		for (int32 Pass = 0; Ticks && Pass < Passes; ++Pass)
		{
			const uint64 Begin = Set.bEndAnchored ? PrevEnd : Ticks[Pass * 2], End = Ticks[Pass * 2 + 1];
			PrevEnd = FMath::Max(PrevEnd, End);
			SpanMs[Pass] = End > Begin ? double(End - Begin) / 1.0e6 : 0.0;   // nanoseconds
			if (Begin != 0 && End > Begin && !(Set.bEndAnchored && Pass == 0))
			{
				Spans[Pass] = FPassSpan{ Begin, End };
				if (!Set.bEndAnchored && FrameBeforeBegin != 0 && Begin <= FrameBeforeBegin)
				{
					bStaleBegin = true;
					T.LastStaleBegin = Begin;
					T.LastStaleBeginBefore = FrameBeforeBegin;
				}
			}
		}
		if (bStaleBegin)
		{
			// Not this frame's begins; when this set closes the frame before, that frame read the same begin (its first pass
			// was compared with nothing): neither publishes, and both are left out of the log's figures
			T.UntimedFrames.Add(Set.Frame);
			if (bClosesFrame && T.SumFrame != 0)
			{
				// it does not publish, but it does not count towards StaleBeginFramesForFallback: its own begins were not seen stale
				T.UntimedFrames.Add(T.SumFrame);
			}
		}
		if (bClosesFrame)
		{
			// Readbacks arrive in submission order, so a later frame's first one closes the frame being read back. Its GPU time
			// is the time covered by its usable passes, not the sum of the passes' spans, which overlap on some GPUs
			const FPassSpanUnion Union = UnionOfPassSpans(T.FrameSpans, T.PrevFrameEnd);
			T.FrameSpans.Reset();
			if (Union.LastEnd != 0)
			{
				T.PrevFrameEnd = Union.LastEnd;
			}
			if (FFrameGpuMs* Logged = T.FrameMs.Find(T.SumFrame))
			{
				Logged->BusyMs += double(Union.BusyNs) / 1.0e6;
				Logged->OverlapMs += double(Union.OverlapNs) / 1.0e6;
			}
			if (T.SumFrame != 0 && Set.Frame > T.SumFrame && !T.UntimedFrames.Contains(T.SumFrame)
				&& T.SumEpoch == GTimingEpoch.load() && UE::WebGPU::GPUFrameTimeRequested())
			{
				GLastGPUFrameMs.store(double(Union.BusyNs) / 1.0e6, std::memory_order_relaxed);
			}
			// The stuck begin check: a run of closed frames whose begins do not advance switches pass timing to end timestamps
			if (T.bSumFrameStaleBegin)
			{
				if (++T.StaleBeginFrames >= StaleBeginFramesForFallback && !GBeginStuck)
				{
					GBeginStuck = true;
					UE_LOGF(LogWebGPU, Warning, "WebGPU timestamps: the begin-of-pass timestamp does not advance (a pass began at %llu, no later than %llu, the first begin of the frame before; %d frames in a row up to frame %u): from here on pass times run from the end timestamp before each pass (an empty anchor pass opens each timed submission), and frames timed by begin timestamps do not publish",
						(unsigned long long)T.LastStaleBegin, (unsigned long long)T.LastStaleBeginBefore, T.StaleBeginFrames, T.SumFrame);
				}
			}
			else if (T.SumFrameMinBegin != 0)
			{
				T.StaleBeginFrames = 0;
			}
			if (T.SumFrameMinBegin != 0)
			{
				T.PrevFrameMinBegin = T.SumFrameMinBegin;
			}
			T.SumFrameMinBegin = 0;
			T.bSumFrameStaleBegin = bStaleBegin;
			T.SumFrame = Set.Frame;
			T.SumEpoch = Set.Epoch;
			for (auto It = T.UntimedFrames.CreateIterator(); It; ++It)
			{
				if (*It < T.SumFrame && !T.FrameMs.Contains(*It))
				{
					It.RemoveCurrent();   // closed and reported (or never logged)
				}
			}
		}
		else
		{
			T.bSumFrameStaleBegin |= bStaleBegin;
		}
		if (Ticks)
		{
			for (int32 Pass = Set.bEndAnchored ? 1 : 0; Pass < Passes; ++Pass)
			{
				const FPassSpan& Span = Spans[Pass];
				const double Ms = SpanMs[Pass];
				if (TimestampInterval() > 0)
				{
					T.PassMs.FindOrAdd(Set.Names[Pass]) += Ms;
				}
				T.TotalMs += Ms;
				// An unwritten begin or an end not after it covers no time. The list is bounded because a frame closes only at a
				// present (offscreen there is none); a frame with more usable passes than the bound has incomplete timing and is
				// marked untimed
				if (Span.End != 0)
				{
					if (!Set.bEndAnchored)
					{
						T.SumFrameMinBegin = T.SumFrameMinBegin ? FMath::Min(T.SumFrameMinBegin, Span.Begin) : Span.Begin;
					}
					if (T.FrameSpans.Num() < MaxFrameSpans)
					{
						T.FrameSpans.Add(Span);
					}
					else
					{
						T.UntimedFrames.Add(Set.Frame);
					}
				}
				if (TimestampInterval() > 0)
				{
					T.FrameMs.FindOrAdd(Set.Frame).SpanMs += Ms;
				}
			}
		}
		if (Status == WGPUMapAsyncStatus_Success)
		{
			wgpuBufferUnmap(Set.Read);
		}
		Set.bBusy = false;
		GWebGPUExecutor.EndAsync();
	};
	wgpuBufferMapAsync(Set.Read, WGPUMapMode_Read, 0, size_t(Set.Names.Num()) * 2 * sizeof(uint64), Callback);
	ReportTimestamps();
}

// ----------------------------------------------------------------------------------------------------------------------
// Occlusion queries (WebGPUQueries.h)

namespace
{
	constexpr uint32 MaxOcclusionQueries = 4096;   // per submission; queries past it read as visible
	constexpr int32 NumOcclusionSets = 16;         // submissions in flight with their readback pending

	struct FOcclusionSet
	{
		WGPUQuerySet QuerySet = nullptr;
		WGPUBuffer Resolve = nullptr;   // QueryResolve | CopySrc
		WGPUBuffer Read = nullptr;      // MapRead | CopyDst
		struct FSlot { TRefCountPtr<FWebGPURenderQuery> Query; uint32 Generation; };
		TArray<FSlot> Slots;            // by query index
		bool bBusy = false;             // recording, or its map is pending
		std::atomic<bool> bMapped{false};
		double SubmitSeconds = 0.0;     // when its readback was asked for (the stats line)
	};

	struct FOcclusion
	{
		FOcclusionSet Sets[NumOcclusionSets];
		int32 Current = -1;
		bool bPassHasSet = false;                // the open render pass has the current set
		FWebGPURenderQuery* Open = nullptr;      // the query begun in the open pass
		uint64 Queries = 0, Unslotted = 0;       // since start
	};

	FOcclusion& OcclusionState()
	{
		static FOcclusion Occlusion;
		return Occlusion;
	}

	std::atomic<bool> GOcclusionUsed{false};   // the engine made an occlusion query
	/** The generation check and the result store happen together, and a re-begin on the
	 *  render thread cannot fall between them (the map callback runs on the executor while the render thread reads) */
	FCriticalSection GOcclusionResultLock;

	/** The WEBGPU_OCCLUSION line's counters (-WebGPUStats=N); atomic, as the executor's callbacks and the render thread both add to them */
	enum class EOcclusionStat : uint8
	{
		Begun, Measured, NoPass, NoSet, Nested, Full,   // the executor's begins, and why a begin was not measured
		Resolved, ResolvedZero, Stale, MapFailed,       // readbacks: results stored, of which zero samples; superseded; failed
		Read, ReadZero, NotReady,                       // the renderer's reads
		Maps, MapMicros,                                // readbacks and their submit-to-callback time
		Num
	};
	std::atomic<uint64> GOcclusionStats[uint8(EOcclusionStat::Num)];
	void AddOcclusionStat(EOcclusionStat Stat, uint64 Value = 1) { GOcclusionStats[uint8(Stat)].fetch_add(Value, std::memory_order_relaxed); }

	/** Executor: a set whose readback finished drops its query references here, not in the map callback */
	void RecycleOcclusionSet(FOcclusionSet& Set)
	{
		for (FOcclusionSet::FSlot& Slot : Set.Slots) { DeferRelease(Slot.Query); }
		Set.Slots.Reset();
		Set.bMapped.store(false);
		Set.bBusy = false;
	}
}

WGPUQuerySet UE::WebGPU::NextPassOcclusionSet()
{
	FOcclusion& O = OcclusionState();
	O.bPassHasSet = false;
	if (!GOcclusionUsed.load(std::memory_order_relaxed))
	{
		return nullptr;
	}
	if (O.Current < 0)
	{
		for (int32 Index = 0; Index < NumOcclusionSets; ++Index)
		{
			FOcclusionSet& Set = O.Sets[Index];
			if (Set.bBusy && Set.bMapped.load())
			{
				RecycleOcclusionSet(Set);
			}
			if (Set.bBusy)
			{
				continue;
			}
			if (!Set.QuerySet)
			{
				WGPUQuerySetDescriptor Desc = WGPU_QUERY_SET_DESCRIPTOR_INIT;
				Desc.type = WGPUQueryType_Occlusion;
				Desc.count = MaxOcclusionQueries;
				Set.QuerySet = wgpuDeviceCreateQuerySet(GWebGPU.Device, &Desc);
				WGPUBufferDescriptor BufferDesc = WGPU_BUFFER_DESCRIPTOR_INIT;
				BufferDesc.size = MaxOcclusionQueries * sizeof(uint64);
				BufferDesc.usage = WGPUBufferUsage_QueryResolve | WGPUBufferUsage_CopySrc;
				Set.Resolve = wgpuDeviceCreateBuffer(GWebGPU.Device, &BufferDesc);
				BufferDesc.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
				Set.Read = wgpuDeviceCreateBuffer(GWebGPU.Device, &BufferDesc);
				// A set that could not be made (out of memory, a lost device) is never used: a
				// begin on a missing query set would invalidate the whole encoder
				if (!Set.QuerySet || !Set.Resolve || !Set.Read)
				{
					if (Set.QuerySet) { wgpuQuerySetRelease(Set.QuerySet); Set.QuerySet = nullptr; }
					if (Set.Resolve) { wgpuBufferRelease(Set.Resolve); Set.Resolve = nullptr; }
					if (Set.Read) { wgpuBufferRelease(Set.Read); Set.Read = nullptr; }
					static bool bLogged = false;
					if (!bLogged) { bLogged = true; UE_LOGF(LogWebGPU, Warning, "WebGPU occlusion: could not create a query set; queries read as visible"); }
					return nullptr;
				}
			}
			Set.bBusy = true;
			O.Current = Index;
			break;
		}
		if (O.Current < 0)
		{
			return nullptr;   // every set still waits on its readback: this pass's queries read as visible
		}
	}
	O.bPassHasSet = true;
	return O.Sets[O.Current].QuerySet;
}

void UE::WebGPU::ReleaseOcclusionQueries()
{
	// At RHI shutdown, before the device goes: the sets' GPU objects and the query references
	FOcclusion& O = OcclusionState();
	for (FOcclusionSet& Set : O.Sets)
	{
		Set.Slots.Reset();
		if (Set.QuerySet) { wgpuQuerySetRelease(Set.QuerySet); Set.QuerySet = nullptr; }
		if (Set.Resolve) { wgpuBufferRelease(Set.Resolve); Set.Resolve = nullptr; }
		if (Set.Read) { wgpuBufferRelease(Set.Read); Set.Read = nullptr; }
		Set.bBusy = false;
		Set.bMapped.store(false);
	}
	O.Current = -1;
	O.bPassHasSet = false;
	O.Open = nullptr;
}

void UE::WebGPU::OnRenderPassEnded()
{
	FOcclusion& O = OcclusionState();
	if (O.Open)
	{
		EndOcclusionQuery(O.Open);   // the engine ends its queries inside the pass; this keeps the encoder valid if not
	}
	O.bPassHasSet = false;
}

void UE::WebGPU::BeginOcclusionQuery(FWebGPURenderQuery* Query, uint32 Generation)
{
	BeginPendingLazyPass();   // 5.9: a lazy pass begins here, with its occlusion query set
	FOcclusion& O = OcclusionState();
	FExecState& S = Exec();
	++O.Queries;
	AddOcclusionStat(EOcclusionStat::Begun);
	FOcclusionSet* Set = O.bPassHasSet && O.Current >= 0 ? &O.Sets[O.Current] : nullptr;
	if (!S.Pass || !Set || O.Open || uint32(Set->Slots.Num()) >= MaxOcclusionQueries)
	{
		++O.Unslotted;
		AddOcclusionStat(!S.Pass ? EOcclusionStat::NoPass : !Set ? EOcclusionStat::NoSet : O.Open ? EOcclusionStat::Nested : EOcclusionStat::Full);
		FScopeLock Scope(&GOcclusionResultLock);
		if (Query->Generation.load() == Generation)
		{
			Query->Result.store(1);   // not measured: visible, as before
			Query->bReady.store(true);
		}
		return;
	}
	const uint32 Index = uint32(Set->Slots.Num());
	Set->Slots.Add({ Query, Generation });
	O.Open = Query;
	AddOcclusionStat(EOcclusionStat::Measured);
	BundleBreak();   // a query is pass-level: the draws before it are encoded first
	wgpuRenderPassEncoderBeginOcclusionQuery(S.Pass, Index);
}

void UE::WebGPU::EndOcclusionQuery(FWebGPURenderQuery* Query)
{
	FOcclusion& O = OcclusionState();
	if (O.Open != Query || !Exec().Pass)
	{
		return;   // not begun in a pass (BeginOcclusionQuery already made it visible)
	}
	O.Open = nullptr;
	BundleBreak();   // the query's draws are encoded inside it
	wgpuRenderPassEncoderEndOcclusionQuery(Exec().Pass);
}

void UE::WebGPU::ResolveOcclusion(WGPUCommandEncoder Encoder)
{
	FOcclusion& O = OcclusionState();
	if (O.Current < 0 || !Encoder)
	{
		return;
	}
	FOcclusionSet& Set = O.Sets[O.Current];
	const uint32 Count = uint32(Set.Slots.Num());
	if (Count)
	{
		wgpuCommandEncoderResolveQuerySet(Encoder, Set.QuerySet, 0, Count, Set.Resolve, 0);
		wgpuCommandEncoderCopyBufferToBuffer(Encoder, Set.Resolve, 0, Set.Read, 0, uint64(Count) * sizeof(uint64));
	}
}

void UE::WebGPU::OnOcclusionSubmitted()
{
	FOcclusion& O = OcclusionState();
	if (O.Current < 0)
	{
		return;
	}
	const int32 Index = O.Current;
	O.Current = -1;
	O.bPassHasSet = false;
	FOcclusionSet& Set = O.Sets[Index];
	if (Set.Slots.Num() == 0)
	{
		Set.bBusy = false;
		return;
	}
	GWebGPUExecutor.BeginAsync();   // native Dawn: the executor polls ProcessEvents while the map is pending
	WGPUBufferMapCallbackInfo Callback = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
	Callback.mode = WebGPUExecutorCallbackMode();   // runs on the executor (WebGPUPrivate.h)
	Callback.userdata1 = reinterpret_cast<void*>(intptr_t(Index));
	Callback.callback = [](WGPUMapAsyncStatus Status, WGPUStringView, void* User1, void*)
	{
		FOcclusionSet& Set = OcclusionState().Sets[int32(intptr_t(User1))];
		const int32 Count = Set.Slots.Num();
		const uint64* Samples = Status == WGPUMapAsyncStatus_Success
			? static_cast<const uint64*>(wgpuBufferGetConstMappedRange(Set.Read, 0, size_t(Count) * sizeof(uint64))) : nullptr;
		AddOcclusionStat(EOcclusionStat::Maps);
		AddOcclusionStat(EOcclusionStat::MapMicros, uint64(FMath::Max(0.0, FPlatformTime::Seconds() - Set.SubmitSeconds) * 1.0e6));
		if (!Samples)
		{
			AddOcclusionStat(EOcclusionStat::MapFailed);
		}
		FScopeLock Scope(&GOcclusionResultLock);
		for (int32 Slot = 0; Slot < Count; ++Slot)
		{
			FWebGPURenderQuery* Query = Set.Slots[Slot].Query.GetReference();
			if (Query->Generation.load() == Set.Slots[Slot].Generation)   // a later begin of the same query wins
			{
				Query->Result.store(Samples ? Samples[Slot] : 1);
				Query->bReady.store(true);
				AddOcclusionStat(EOcclusionStat::Resolved);
				AddOcclusionStat(EOcclusionStat::ResolvedZero, Samples && Samples[Slot] == 0 ? 1 : 0);
			}
			else
			{
				AddOcclusionStat(EOcclusionStat::Stale);
			}
		}
		if (Status == WGPUMapAsyncStatus_Success)
		{
			wgpuBufferUnmap(Set.Read);
		}
		Set.bMapped.store(true);   // the executor recycles it (its references are released there)
		GWebGPUExecutor.EndAsync();
	};
	Set.SubmitSeconds = FPlatformTime::Seconds();
	wgpuBufferMapAsync(Set.Read, WGPUMapMode_Read, 0, size_t(Set.Slots.Num()) * sizeof(uint64), Callback);
}

void FWebGPUCommandContext::RHIBeginRenderQuery(FRHIRenderQuery* RenderQuery)
{
	FWebGPURenderQuery* Query = static_cast<FWebGPURenderQuery*>(RenderQuery);
	if (Query->Type != RQT_Occlusion)
	{
		return;
	}
	// Render side: the result of an earlier begin is no longer this query's
	uint32 Generation = 0;
	{
		FScopeLock Scope(&GOcclusionResultLock);
		Generation = Query->Generation.fetch_add(1) + 1;
		Query->bReady.store(false);
	}
	GWebGPUExecutor.Enqueue([Keep = TRefCountPtr<FWebGPURenderQuery>(Query), Generation]() mutable
	{
		BeginOcclusionQuery(Keep.GetReference(), Generation);
		DeferRelease(Keep);
	});
}

void FWebGPUCommandContext::RHIEndRenderQuery(FRHIRenderQuery* RenderQuery)
{
	FWebGPURenderQuery* Query = static_cast<FWebGPURenderQuery*>(RenderQuery);
	if (Query->Type == RQT_AbsoluteTime && EngineTimestampsSupported())
	{
		// Render side: each end is a new timestamp; the result of an earlier one is no longer this query's
		uint32 Generation = 0;
		{
			FScopeLock Scope(&GEngineTimestampLock);
			Generation = Query->Generation.fetch_add(1) + 1;
			Query->bReady.store(false);
		}
		NoteTimestampEnded(Query);   // the passes after it draw everything until the engine reads it
		GWebGPUExecutor.Enqueue([Keep = TRefCountPtr<FWebGPURenderQuery>(Query), Generation]() mutable
		{
			EndTimestampQuery(Keep.GetReference(), Generation);
			DeferRelease(Keep);
		});
		return;
	}
	if (Query->Type != RQT_Occlusion)
	{
		return;
	}
	GWebGPUExecutor.Enqueue([Keep = TRefCountPtr<FWebGPURenderQuery>(Query)]() mutable
	{
		EndOcclusionQuery(Keep.GetReference());
		DeferRelease(Keep);
	});
}

FRenderQueryRHIRef FWebGPUDynamicRHI::RHICreateRenderQuery(ERenderQueryType QueryType)
{
	FWebGPURenderQuery* Query = new FWebGPURenderQuery();
	Query->Type = QueryType;
	if (QueryType == RQT_Occlusion)
	{
		GOcclusionUsed.store(true, std::memory_order_relaxed);
	}
	return Query;
}

bool FWebGPUDynamicRHI::RHIGetRenderQueryResult(FRHIRenderQuery* RenderQueryRHI, uint64& OutResult, bool bWait, uint32 GPUIndex)
{
	FWebGPURenderQuery* Query = static_cast<FWebGPURenderQuery*>(RenderQueryRHI);
	if (Query->Type == RQT_AbsoluteTime && EngineTimestampsSupported())
	{
		// Without a result OutResult is still defined: the last result read, so a caller that ignores the return value and
		// subtracts the previous result (the GPU benchmark) sees no time pass rather than an indeterminate or wrapped value
		if (Query->Generation.load() == 0)
		{
			OutResult = GLastTimestampReadMicros.load();
			return false;   // never ended
		}
		// With bWait, off the executor (the browser main thread there): submit what was recorded and wait for the readback,
		// which the executor delivers while this thread waits (the engine waits like this for its benchmarks)
		// After one wait timed out, later ones do not wait until a readback arrives: a caller reading many queries would
		// otherwise wait the full time for each
		if (!Query->bReady.load() && bWait && !GWebGPUExecutor.IsExecutorThread() && !GTimestampReadbackStalled.load())
		{
			if (Context)
			{
				Context->Flush();
			}
			const double Deadline = FPlatformTime::Seconds() + 2.0;
			while (!Query->bReady.load() && FPlatformTime::Seconds() < Deadline)
			{
				FPlatformProcess::SleepNoStats(0.0001f);
			}
			if (!Query->bReady.load())
			{
				GTimestampReadbackStalled.store(true);
				UE_LOGF(LogWebGPU, Warning, "WebGPU timestamp queries: no readback within 2 s; reads do not wait until one arrives");
			}
		}
		const uint64 Result = Query->bReady.load() ? Query->Result.load() : 0;
		if (Query->bReady.load())
		{
			NoteTimestampRead(Query);   // read, with or without a result: this query's measurement is over
		}
		if (Result == 0)   // not back yet, or no result (the timestamp could not be written, or did not advance)
		{
			OutResult = GLastTimestampReadMicros.load();
			return false;
		}
		GLastTimestampReadMicros.store(Result);
		OutResult = Result;
		return true;
	}
	if (Query->Type != RQT_Occlusion)
	{
		// Without the device's timestamp-query feature (GSupportsTimestampRenderQueries is false): CPU time, in the
		// microseconds of the engine's timestamp queries
		OutResult = uint64(FPlatformTime::Seconds() * 1.0e6);
		return true;
	}
	// Never blocks, even with bWait (the browser main thread is the executor; the renderer asks for results its buffered frames
	// after their begin, 8 on this platform, so most are back): not back yet is "no result", read as visible
	if (!Query->bReady.load())
	{
		AddOcclusionStat(EOcclusionStat::NotReady);
		OutResult = 1;
		return false;
	}
	OutResult = Query->Result.load();
	AddOcclusionStat(EOcclusionStat::Read);
	AddOcclusionStat(EOcclusionStat::ReadZero, OutResult == 0 ? 1 : 0);
	return true;
}

void UE::WebGPU::ReportOcclusion(uint32 Frame, uint32 Frames)
{
	uint64 V[uint8(EOcclusionStat::Num)];
	for (int32 Index = 0; Index < int32(EOcclusionStat::Num); ++Index)
	{
		V[Index] = GOcclusionStats[Index].exchange(0, std::memory_order_relaxed);
	}
	if (Frames == 0 || !GOcclusionUsed.load(std::memory_order_relaxed))
	{
		return;
	}
	auto PerFrame = [&](EOcclusionStat Stat) { return double(V[uint8(Stat)]) / Frames; };
	const uint64 Maps = V[uint8(EOcclusionStat::Maps)];
	// The share of the renderer's reads that found no result yet (read as visible): above 0, raise r.NumBufferedOcclusionQueries
	const uint64 Reads = V[uint8(EOcclusionStat::Read)] + V[uint8(EOcclusionStat::NotReady)];
	UE_LOGF(LogWebGPU, Display,
		"WEBGPU_OCCLUSION frame=%u frames=%u begun=%.1f measured=%.1f no_pass=%.1f no_set=%.1f nested=%.1f full=%.1f"
		" resolved=%.1f resolved_zero=%.1f stale=%.1f map_failed=%.1f read=%.1f read_zero=%.1f not_ready=%.1f not_ready_pct=%.1f maps=%.1f map_mean_ms=%.2f",
		Frame, Frames, PerFrame(EOcclusionStat::Begun), PerFrame(EOcclusionStat::Measured), PerFrame(EOcclusionStat::NoPass), PerFrame(EOcclusionStat::NoSet),
		PerFrame(EOcclusionStat::Nested), PerFrame(EOcclusionStat::Full), PerFrame(EOcclusionStat::Resolved), PerFrame(EOcclusionStat::ResolvedZero),
		PerFrame(EOcclusionStat::Stale), PerFrame(EOcclusionStat::MapFailed), PerFrame(EOcclusionStat::Read), PerFrame(EOcclusionStat::ReadZero),
		PerFrame(EOcclusionStat::NotReady), Reads ? 100.0 * double(V[uint8(EOcclusionStat::NotReady)]) / double(Reads) : 0.0,
		PerFrame(EOcclusionStat::Maps), Maps ? double(V[uint8(EOcclusionStat::MapMicros)]) / 1000.0 / Maps : 0.0);
}
