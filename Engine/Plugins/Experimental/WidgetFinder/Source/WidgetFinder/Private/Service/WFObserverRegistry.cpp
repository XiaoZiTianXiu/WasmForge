// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Service/WFObserverRegistry.h"
#include "HAL/PlatformTime.h"
#include "Internationalization/Internationalization.h"
#include "Service/WFQueryService.h"

namespace UE::WidgetFinder::Private
{
	namespace
	{
		// An idle store never flushes, so timeouts ride their own low-frequency ticker. This period keeps
		// their precision tight without busy-waking the editor.
		constexpr float TimeoutTickIntervalSeconds = 0.25f;

		bool CompareCount(int32 Count, EWidgetFinderQueryComparisonOperator Op, int32 Threshold)
		{
			switch (Op)
			{
			case EWidgetFinderQueryComparisonOperator::GreaterThan:    return Count >  Threshold;
			case EWidgetFinderQueryComparisonOperator::GreaterOrEqual: return Count >= Threshold;
			case EWidgetFinderQueryComparisonOperator::LessThan:       return Count <  Threshold;
			case EWidgetFinderQueryComparisonOperator::LessOrEqual:    return Count <= Threshold;
			case EWidgetFinderQueryComparisonOperator::Equal:          return Count == Threshold;
			case EWidgetFinderQueryComparisonOperator::NotEqual:       return Count != Threshold;
			}
			return false;
		}
	}

	FObserverRegistry::FObserverRegistry(FQueryService& InService)
		: Service(InService)
	{
	}

	FObserverRegistry::~FObserverRegistry()
	{
		// Normally a no-op, the service cancelling before it releases the registry. Still done here because a
		// silently dropped observer never resolves, and only resolving completes the async WaitForQuery tool's
		// promise: the caller would wait forever. CancelAll drops the timeout ticker too.
		CancelAll(NSLOCTEXT("WFObserverRegistry", "ObserverRegistryTornDown",
			"The Widget Finder query observers were released, so the wait was cancelled."));
	}

	int32 FObserverRegistry::Register(FQueryNodePtr ParsedQuery, const FWidgetFinderWaitRequest& Request, FOnQueryObserverResolved OnResolved)
	{
		FQueryObserverInternal Observer;
		Observer.Id = NextObserverId++;
		Observer.Request = Request;
		Observer.OnResolved = MoveTemp(OnResolved);
		Observer.ParsedQuery = MoveTemp(ParsedQuery);

		// Negative waits indefinitely, so leave the deadline unset.
		if (Request.TimeoutSeconds >= 0.0)
		{
			Observer.DeadlineSeconds = FPlatformTime::Seconds() + Request.TimeoutSeconds;
		}

		const int32 Id = Observer.Id;

		// Once against the store as it stands, so an already-true condition resolves without waiting for a flush.
		// Any backlog reaches it through the next flush broadcast. A met condition wins over an expired deadline.
		if (EvaluateCondition(Observer))
		{
			Resolve(MoveTemp(Observer), /*bTimedOut*/ false);
			return Id;
		}

		// A deadline already past means check once, then give up, without ever queuing.
		if (Observer.DeadlineSeconds.IsSet() && FPlatformTime::Seconds() >= Observer.DeadlineSeconds.GetValue())
		{
			Resolve(MoveTemp(Observer), /*bTimedOut*/ true);
			return Id;
		}

		const bool bHasDeadline = Observer.DeadlineSeconds.IsSet();
		Observers.Add(Id, MoveTemp(Observer));

		if (bHasDeadline)
		{
			EnsureTimeoutTicker();
		}
		return Id;
	}

	void FObserverRegistry::Unregister(int32 ObserverId)
	{
		Observers.Remove(ObserverId);
	}

	void FObserverRegistry::EvaluateAll()
	{
		if (Observers.IsEmpty())
		{
			return;
		}

		// Resolve fires a delegate that may register or unregister observers, so walk a snapshot of the ids
		// rather than the map, and re-Find each in case a handler removed it mid-iteration.
		TArray<int32> Ids;
		Observers.GenerateKeyArray(Ids);
		for (const int32 Id : Ids)
		{
			const FQueryObserverInternal* Observer = Observers.Find(Id);
			if (Observer == nullptr || !EvaluateCondition(*Observer))
			{
				continue;
			}

			FQueryObserverInternal Removed;
			Observers.RemoveAndCopyValue(Id, Removed);
			Resolve(MoveTemp(Removed), /*bTimedOut*/ false);
		}
	}

	void FObserverRegistry::CancelAll(const FText& Reason)
	{
		if (TimeoutTickerHandle.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(TimeoutTickerHandle);
			TimeoutTickerHandle.Reset();
		}

		// Moved out before firing anything, so a handler registering a new observer is not cancelled by this same call.
		const TMap<int32, FQueryObserverInternal> Cancelled = MoveTemp(Observers);

		for (const TPair<int32, FQueryObserverInternal>& Pair : Cancelled)
		{
			// Not through Resolve, which re-runs the query while the store is already closed.
			// An error response carries no results, matching a failed registration.
			FWidgetFinderWaitResponse Response;
			Response.bSuccess = false;
			Response.ErrorMessage = Reason;
			Pair.Value.OnResolved.ExecuteIfBound(Response);
		}
	}

	bool FObserverRegistry::EvaluateCondition(const FQueryObserverInternal& Observer)
	{
		FQueryExec Exec;
		Exec.Limit = 0; // no hits copied, TotalMatchCount still being the full pre-paging count

		FQueryResult Result;
		if (!Service.RunQuery(Observer.ParsedQuery, Exec, Result))
		{
			return false; // no store open, so not met. Any timeout still resolves it
		}
		return CompareCount(Result.TotalMatchCount, Observer.Request.Comparison, Observer.Request.Threshold);
	}

	void FObserverRegistry::Resolve(FQueryObserverInternal Observer, bool bTimedOut)
	{
		FWidgetFinderWaitResponse Response;
		Response.bTimedOut = bTimedOut;
		Response.bConditionMet = !bTimedOut;

		// Once more, paged, to return the matches as the store stands at resolution, with no re-query race.
		FQueryResult Result;
		if (Service.RunQuery(Observer.ParsedQuery, FQueryExec::FromRequest(Observer.Request), Result))
		{
			Service.BuildQueryResponse(Result, Response);
		}

		Observer.OnResolved.ExecuteIfBound(Response);
	}

	void FObserverRegistry::EnsureTimeoutTicker()
	{
		if (TimeoutTickerHandle.IsValid())
		{
			return;
		}
		TimeoutTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateRaw(this, &FObserverRegistry::TickTimeouts),
			TimeoutTickIntervalSeconds);
	}

	bool FObserverRegistry::TickTimeouts(float /*DeltaTime*/)
	{
		const double Now = FPlatformTime::Seconds();

		TArray<int32> Ids;
		Observers.GenerateKeyArray(Ids);
		for (const int32 Id : Ids)
		{
			const FQueryObserverInternal* Observer = Observers.Find(Id);
			if (Observer == nullptr || !Observer->DeadlineSeconds.IsSet())
			{
				continue;
			}
			if (Now >= Observer->DeadlineSeconds.GetValue())
			{
				FQueryObserverInternal Removed;
				Observers.RemoveAndCopyValue(Id, Removed);
				Resolve(MoveTemp(Removed), /*bTimedOut*/ true);
			}
		}

		// Stop once no finite deadline remains. EnsureTimeoutTicker re-adds it when one is registered.
		if (!HasAnyDeadline())
		{
			TimeoutTickerHandle.Reset();
			return false;
		}
		return true;
	}

	bool FObserverRegistry::HasAnyDeadline() const
	{
		for (const TPair<int32, FQueryObserverInternal>& Pair : Observers)
		{
			if (Pair.Value.DeadlineSeconds.IsSet())
			{
				return true;
			}
		}
		return false;
	}
}
