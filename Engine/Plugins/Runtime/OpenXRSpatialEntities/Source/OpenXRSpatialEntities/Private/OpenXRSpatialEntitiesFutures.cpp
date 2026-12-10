// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OpenXRSpatialEntitiesFutures.h"
#include "OpenXRCore.h"
#include "HAL/PlatformTime.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenXRSpatialFutures, Log, All);

namespace
{
	FORCEINLINE uint64 FuturePumpAtomOf(XrFutureEXT Future)
	{
		static_assert(sizeof(XrFutureEXT) == sizeof(uint64), "XrFutureEXT must be 64-bit for atom round-trip.");
		return reinterpret_cast<uint64>(Future);
	}
}

FOpenXRSpatialFuturePump::~FOpenXRSpatialFuturePump()
{
	CancelAll();
}

void FOpenXRSpatialFuturePump::Initialize(XrInstance InInstance, PFN_xrPollFutureEXT InPollPfn, PFN_xrCancelFutureEXT InCancelPfn)
{
	Instance = InInstance;
	PollPfn = InPollPfn;
	CancelPfn = InCancelPfn;
}

void FOpenXRSpatialFuturePump::Reset()
{
	// Drops bindings WITHOUT firing OnReady. Call CancelAll first if needed.
	Instance = XR_NULL_HANDLE;
	PollPfn = nullptr;
	CancelPfn = nullptr;
	Entries.Reset();
}

void FOpenXRSpatialFuturePump::Submit(XrFutureEXT Future, FOnReady OnReady, double TimeoutSeconds, FString OperationLabel)
{
	check(Future != XR_NULL_FUTURE_EXT);
	check(static_cast<bool>(OnReady));

	// Wall-clock deadline so a stalled game thread cannot indefinitely defer the watchdog.
	const double Deadline = TimeoutSeconds > 0.0 ? FPlatformTime::Seconds() + TimeoutSeconds : 0.0;

	Entries.Add(FEntry{ Future, MoveTemp(OnReady), Deadline, MoveTemp(OperationLabel) });
}

void FOpenXRSpatialFuturePump::Pump()
{
	if (PollPfn == nullptr || Instance == XR_NULL_HANDLE || Entries.Num() == 0)
	{
		return;
	}

	// One Seconds() read per pass so all entries see the same "now".
	const double Now = FPlatformTime::Seconds();

	// Snapshot the pre-pump count: a closure that Submits chains its new
	// entry to the next frame rather than recursing into this pass. Reverse
	// iteration over the original range allows RemoveAtSwap mid-loop.
	const int32 InitialCount = Entries.Num();
	for (int32 Index = InitialCount - 1; Index >= 0; --Index)
	{
		FEntry& Entry = Entries[Index];
		XrFuturePollInfoEXT PollInfo{ XR_TYPE_FUTURE_POLL_INFO_EXT, nullptr, Entry.Future };
		XrFuturePollResultEXT PollResult{ XR_TYPE_FUTURE_POLL_RESULT_EXT, nullptr, XR_FUTURE_STATE_PENDING_EXT };

		const XrResult Result = PollPfn(Instance, &PollInfo, &PollResult);
		if (XR_FAILED(Result))
		{
			UE_LOG(LogOpenXRSpatialFutures, Warning,
				TEXT("xrPollFutureEXT failed (XrResult=%d) for future %llu (%s); dropping the entry."),
				static_cast<int32>(Result), FuturePumpAtomOf(Entry.Future),
				Entry.OperationLabel.IsEmpty() ? TEXT("no label") : *Entry.OperationLabel);

			// Treat as cancellation so the caller's promise still resolves.
			FEntry Detached = MoveTemp(Entry);
			Entries.RemoveAtSwap(Index, EAllowShrinking::No);
			Detached.OnReady(Detached.Future, /*bWasCancelled=*/true);
			continue;
		}

		if (PollResult.state == XR_FUTURE_STATE_READY_EXT)
		{
			FEntry Detached = MoveTemp(Entry);
			Entries.RemoveAtSwap(Index, EAllowShrinking::No);
			Detached.OnReady(Detached.Future, /*bWasCancelled=*/false);
			continue;
		}

		// Watchdog: the runtime is in the "submitted but never Ready"
		// state we've observed with xrPersistSpatialEntityAsyncEXT on
		// Android XR. Best-effort cancel + fire OnReady so callers unhang.
		if (Entry.DeadlineSeconds > 0.0 && Now >= Entry.DeadlineSeconds)
		{
			UE_LOG(LogOpenXRSpatialFutures, Warning,
				TEXT("Watchdog: future %llu did not reach XR_FUTURE_STATE_READY_EXT within its budget; the runtime appears to have accepted the submission but never marked it complete. Operation: %s. Resolving the closure with bWasCancelled=true so the caller's promise unblocks."),
				FuturePumpAtomOf(Entry.Future),
				Entry.OperationLabel.IsEmpty() ? TEXT("(no label supplied)") : *Entry.OperationLabel);

			if (CancelPfn != nullptr)
			{
				XrFutureCancelInfoEXT CancelInfo{ XR_TYPE_FUTURE_CANCEL_INFO_EXT, nullptr, Entry.Future };
				const XrResult CancelResult = CancelPfn(Instance, &CancelInfo);
				if (XR_FAILED(CancelResult))
				{
					// Cancel may fail if the runtime considers it already complete; the OnReady still fires.
					UE_LOG(LogOpenXRSpatialFutures, Verbose,
						TEXT("Watchdog: xrCancelFutureEXT(future=%llu) returned XrResult=%d; treating as already-cancelled."),
						FuturePumpAtomOf(Entry.Future), static_cast<int32>(CancelResult));
				}
			}

			FEntry Detached = MoveTemp(Entry);
			Entries.RemoveAtSwap(Index, EAllowShrinking::No);
			Detached.OnReady(Detached.Future, /*bWasCancelled=*/true);
		}
	}
}

void FOpenXRSpatialFuturePump::CancelAll()
{
	// Snapshot so closures that Submit during cancel defer to the next pump.
	TArray<FEntry> Detached = MoveTemp(Entries);
	Entries.Reset();

	for (FEntry& Entry : Detached)
	{
		if (CancelPfn != nullptr && Instance != XR_NULL_HANDLE && Entry.Future != XR_NULL_FUTURE_EXT)
		{
			XrFutureCancelInfoEXT CancelInfo{ XR_TYPE_FUTURE_CANCEL_INFO_EXT, nullptr, Entry.Future };
			const XrResult Result = CancelPfn(Instance, &CancelInfo);
			if (XR_FAILED(Result))
			{
				UE_LOG(LogOpenXRSpatialFutures, Verbose,
					TEXT("xrCancelFutureEXT(future=%llu) returned XrResult=%d; treating as already-cancelled."),
					FuturePumpAtomOf(Entry.Future), static_cast<int32>(Result));
			}
		}

		Entry.OnReady(Entry.Future, /*bWasCancelled=*/true);
	}
}
