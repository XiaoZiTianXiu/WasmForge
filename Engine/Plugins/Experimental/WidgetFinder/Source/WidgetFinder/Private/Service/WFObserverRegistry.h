// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/Ticker.h"
#include "CoreTypes.h"
#include "Internationalization/Text.h"
#include "Misc/Optional.h"
#include "Query/WFQuery.h"
#include "Service/WFQueryService.h"
#include "WFTypes.h"

namespace UE::WidgetFinder::Private
{
	/**
	 * Resolves each registered query when its live match count first satisfies a comparison and threshold, or
	 * when its timeout elapses. Game thread only.
	 *
	 * Re-evaluated count-only after every store flush, through the owning service. A shared low-frequency
	 * ticker covers timeouts, since an idle store never flushes and so would never resolve one on its own.
	 */
	class FObserverRegistry
	{
	public:
		explicit FObserverRegistry(FQueryService& InService);
		~FObserverRegistry();

		FObserverRegistry(const FObserverRegistry&) = delete;
		FObserverRegistry& operator=(const FObserverRegistry&) = delete;

		/**
		 * Queue an observer for a pre-parsed query, evaluating it once immediately. Returns its id.
		 * The request's Limit/Offset page only the results returned on resolution, never the condition.
		 */
		int32 Register(FQueryNodePtr ParsedQuery, const FWidgetFinderWaitRequest& Request, FOnQueryObserverResolved OnResolved);

		/** Remove an observer by id. No-op if the id is unknown or already resolved. */
		void Unregister(int32 ObserverId);

		/** Re-evaluate every observer against the current store, after each store flush. */
		void EvaluateAll();

		/**
		 * Resolves every queued observer with Reason as an error and drops them, when the service stops.
		 * Reports through the same channel a failed registration uses, so a caller waiting on one, the async
		 * WaitForQuery tool in particular, fails promptly instead of hanging.
		 */
		void CancelAll(const FText& Reason);

	private:
		/** The caller's request and callback plus the parse and timeout state the registry owns. */
		struct FQueryObserverInternal
		{
			FWidgetFinderWaitRequest Request;
			FOnQueryObserverResolved OnResolved;
			FQueryNodePtr ParsedQuery;

			/** Absolute FPlatformTime::Seconds(). Unset means no timeout. */
			TOptional<double> DeadlineSeconds;

			int32 Id = INDEX_NONE;
		};

		/** Run the observer's query count-only and test it against its comparison and threshold. */
		bool EvaluateCondition(const FQueryObserverInternal& Observer);

		/**
		 * Runs the query paged, packages the outcome and fires the delegate. By value on purpose: that
		 * delegate may register or unregister observers, moving the Observers element, and the delegate
		 * itself mid-call, out from under a reference.
		 */
		void Resolve(FQueryObserverInternal Observer, bool bTimedOut);

		void EnsureTimeoutTicker();
		bool TickTimeouts(float DeltaTime);
		bool HasAnyDeadline() const;

		FQueryService& Service;
		TMap<int32, FQueryObserverInternal> Observers;
		int32 NextObserverId = 0;
		FTSTicker::FDelegateHandle TimeoutTickerHandle;
	};
}
