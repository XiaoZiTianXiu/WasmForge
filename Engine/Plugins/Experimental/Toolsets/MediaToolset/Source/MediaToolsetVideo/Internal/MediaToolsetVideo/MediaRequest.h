// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Ticker.h"
#include "CoreTypes.h"
#include "Templates/SharedPointer.h"

namespace UE::MediaToolsetVideo
{
	/**
	 * A unit of work the module owns until it finishes, so shutdown can reach it.
	 *
	 * Ticked from the module's own ticker rather than a queued callback, which lets
	 * an unload cancel and drain live work instead of depending on callbacks still
	 * being pumped while the module goes away.
	 */
	class FMediaRequest
	{
	public:
		virtual ~FMediaRequest() = default;

		/**
		 * Advances this request, returning false once it is finished and may be dropped.
		 *
		 * Game thread only, and may publish this request's result, so it can run arbitrary listener
		 * code before it returns.
		 */
		virtual bool Tick() = 0;

		/** Asks this request to stop as soon as it can. Game thread only, as FMediaRequestTracker calls it. */
		virtual void Cancel() = 0;

		/**
		 * Blocks until this request's work has stopped and its result is settled.
		 *
		 * A timed-out shutdown performs no other join, so this must leave nothing of this module's
		 * behind -- no live thread, no queued callable -- before the module unloads.
		 *
		 * Does not remove itself from the live request list; the caller owns that.
		 */
		virtual void Drain() = 0;
	};

	/**
	 * Whether a request's result object may still be touched.
	 *
	 * A result is a UObject that engine teardown may already have destroyed by the time a request
	 * reaches it, and reading one is no safer than writing one. Ask before any access, not only
	 * before a publish. Game thread only.
	 */
	MEDIATOOLSETVIDEO_API bool CanTouchResultObject();

	/**
	 * One module's live media requests. Each module that starts requests owns exactly one instance,
	 * initializes it in StartupModule and shuts it down in ShutdownModule, so that no DLL unloads with
	 * its own request code still listed or running.
	 */
	class FMediaRequestTracker
	{
	public:
		MEDIATOOLSETVIDEO_API explicit FMediaRequestTracker(const TCHAR* InOwnerName);
		MEDIATOOLSETVIDEO_API ~FMediaRequestTracker();

		MEDIATOOLSETVIDEO_API void Initialize();
		MEDIATOOLSETVIDEO_API bool IsAcceptingRequests() const;
		MEDIATOOLSETVIDEO_API void AddRequest(const TSharedRef<FMediaRequest>& Request);
		MEDIATOOLSETVIDEO_API void Shutdown();

		/**
		 * Tracks a request's worker thread for as long as it is unjoined.
		 *
		 * This is what lets the module answer whether any of its own code is still executing, which a
		 * settled result does not say. Game thread only, and each call must be paired with the other.
		 */
		MEDIATOOLSETVIDEO_API void NoteWorkerThreadStarted();
		MEDIATOOLSETVIDEO_API void NoteWorkerThreadJoined();

		/** Whether this module has nothing outstanding at all. Game thread only. */
		MEDIATOOLSETVIDEO_API bool AreRequestsIdle() const;

		/**
		 * Asks every live request to stop. Returns immediately, before any of them has stopped; work
		 * already under way settles once it notices. Game thread only.
		 */
		MEDIATOOLSETVIDEO_API void RequestCancellationOfAllRequests();

		/**
		 * Cancels every live request and ticks until all of them have settled, released their readers
		 * and joined their threads. The caller must already have stopped accepting requests, or work
		 * added mid-drain would never let it reach idle. A false return means work outlived
		 * TimeoutSeconds and is still live, and the caller must then join it itself through Drain().
		 * Game thread only.
		 */
		MEDIATOOLSETVIDEO_API bool DrainRequests(double TimeoutSeconds);
#if WITH_DEV_AUTOMATION_TESTS
		/**
		 * Drains like teardown does, then accepts work again before returning so later tests can
		 * still dispatch requests. False means the drain timed out, and work is then still live
		 * and the module stays closed to new requests.
		 */
		MEDIATOOLSETVIDEO_API bool DrainRequestsForTesting(double TimeoutSeconds);
#endif

	private:
		// Ticks only this tracker's requests, so a drain during module shutdown cannot re-enter
		// unrelated ticker delegates.
		void TickRequests();

		const TCHAR* OwnerName;
		bool bAcceptingRequests = false;
		TArray<TSharedRef<FMediaRequest>> ActiveRequests;
		FTSTicker::FDelegateHandle TickerHandle;

		// Threads this tracker's requests own and have not yet joined, counted apart from the request
		// list so that "nothing of ours is still running" can be answered without trusting a request
		// to still be in that list. A request that owns no thread has nothing to register here.
		int32 UnjoinedWorkerThreads = 0;
	};
}
