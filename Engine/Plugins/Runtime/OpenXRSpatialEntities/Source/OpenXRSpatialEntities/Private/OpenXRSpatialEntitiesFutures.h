// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "Templates/UniqueObj.h"
#include "Templates/UniquePtr.h"
#include "OpenXRSpatialEntitiesExt.h"

/**
 * Game-thread pump for XrFutureEXT async operations.
 *
 * All public methods MUST be called from the game thread; closures fire on
 * the game thread the frame they become ready. Closures are type-erased
 * because each xr*CompleteEXT entry point has a different context handle
 * and completion struct.
 */
class FOpenXRSpatialFuturePump
{
public:
	/**
	 * Fired by Pump() or CancelAll() exactly once per submitted future.
	 * bWasCancelled = false on natural readiness, true on cancel/timeout.
	 */
	using FOnReady = TUniqueFunction<void(XrFutureEXT Future, bool bWasCancelled)>;

	FOpenXRSpatialFuturePump() = default;

	/** Cancels every pending entry so callers don't hang waiting on dropped futures. */
	~FOpenXRSpatialFuturePump();

	FOpenXRSpatialFuturePump(const FOpenXRSpatialFuturePump&) = delete;
	FOpenXRSpatialFuturePump& operator=(const FOpenXRSpatialFuturePump&) = delete;

	void Initialize(XrInstance InInstance, PFN_xrPollFutureEXT InPollPfn, PFN_xrCancelFutureEXT InCancelPfn);
	void Reset();

	/**
	 * Track Future and fire OnReady when XR_FUTURE_STATE_READY_EXT lands.
	 *
	 * TimeoutSeconds is a per-future wall-clock watchdog (0 disables) for
	 * runtimes that accept a submission then never mark it Ready - on
	 * Android XR we've observed xrPersistSpatialEntityAsyncEXT do this.
	 * OperationLabel is included verbatim in the timeout warning log.
	 *
	 * Safe to call before Initialize - the entry queues and a later Reset
	 * will fire OnReady with bWasCancelled=true.
	 */
	void Submit(XrFutureEXT Future, FOnReady OnReady, double TimeoutSeconds = 0.0, FString OperationLabel = FString());

	/** Polls every pending entry once. Called per-frame from UpdateDeviceLocations. */
	void Pump();

	/** Best-effort xrCancelFutureEXT for every entry, then fires OnReady with bWasCancelled=true. Idempotent. */
	void CancelAll();

	int32 NumPending() const { return Entries.Num(); }

private:
	struct FEntry
	{
		XrFutureEXT Future = XR_NULL_FUTURE_EXT;
		FOnReady OnReady;

		/** FPlatformTime::Seconds() basis. 0 disables the watchdog. */
		double DeadlineSeconds = 0.0;

		/** Surfaced verbatim in the watchdog warning. */
		FString OperationLabel;
	};

	XrInstance Instance = XR_NULL_HANDLE;
	PFN_xrPollFutureEXT PollPfn = nullptr;
	PFN_xrCancelFutureEXT CancelPfn = nullptr;

	TArray<FEntry> Entries;
};
