// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasServiceRegistryCache.h"

#include "UnrealCanvasClientModule.h"
#include "UnrealCanvasServerClient.h"

FUnrealCanvasServiceRegistryCache& FUnrealCanvasServiceRegistryCache::Get()
{
	static FUnrealCanvasServiceRegistryCache Instance;
	return Instance;
}

void FUnrealCanvasServiceRegistryCache::EnsureLoaded(TFunction<void(bool, const FText&)> OnDone)
{
	if (bLoaded)
	{
		OnDone(true, FText::GetEmpty());
		return;
	}

	Waiters.Add(MoveTemp(OnDone));

	if (bFetchInFlight)
	{
		return;
	}

	bFetchInFlight = true;

	const uint32 RequestGeneration = Generation;

	FUnrealCanvasServerClient::Get().FetchServiceRegistry(
		[this, RequestGeneration](bool bSuccess, FUnrealCanvasServiceRegistry&& InRegistry, const FText& Error)
		{
			// `this` is a function-local static that outlives every caller, so no weak-pointer dance is
			// needed -- unlike the widgets, which can and do die mid-request.
			if (RequestGeneration != Generation)
			{
				FinishLoad(false, NSLOCTEXT("UnrealCanvasClient", "RegistrySuperseded",
					"Service registry was superseded while loading; retry."));
				return;
			}

			if (!bSuccess)
			{
				FinishLoad(false, Error);
				return;
			}

			Registry = MoveTemp(InRegistry);
			bLoaded = true;

			UE_LOGF(LogUnrealCanvasClient, Log, "[UnrealCanvasClient] Service registry: %d service(s).", Registry.Num());

			// Second, and deliberately non-fatal. The registry is already installed at this point, so a
			// project route that fails or answers `null` leaves a usable registry read permissively --
			// which is what a server with no project config actually means.
			FUnrealCanvasServerClient::Get().FetchStrictApproval(
				[this, RequestGeneration](bool bProjectSuccess, bool bStrict, const FText& ProjectError)
				{
					if (RequestGeneration != Generation)
					{
						FinishLoad(false, NSLOCTEXT("UnrealCanvasClient", "RegistrySupersededLate",
							"Service registry was superseded while loading; retry."));
						return;
					}

					if (bProjectSuccess)
					{
						bStrictApproval = bStrict;
					}
					else
					{
						UE_LOGF(LogUnrealCanvasClient, Warning,
							"[UnrealCanvasClient] Could not read project approval mode (%ls); treating models as permissively approved.",
							*ProjectError.ToString());
					}

					FinishLoad(true, FText::GetEmpty());
				});
		});
}

void FUnrealCanvasServiceRegistryCache::FinishLoad(bool bAccepted, const FText& Error)
{
	bFetchInFlight = false;

	// Move the queue aside before draining: a waiter is entitled to call EnsureLoaded again (a retry,
	// or a second panel opening in response to the first), and appending to the array being iterated
	// would be a use-after-realloc.
	TArray<TFunction<void(bool, const FText&)>> Pending = MoveTemp(Waiters);
	Waiters.Reset();

	for (const TFunction<void(bool, const FText&)>& Waiter : Pending)
	{
		Waiter(bAccepted, Error);
	}
}

void FUnrealCanvasServiceRegistryCache::Invalidate()
{
	// An in-flight fetch is not cancelled -- it is disowned. Its completion still drains the waiters so
	// nobody hangs, but as a failure, and its payload is dropped on the generation check.
	++Generation;
	Registry = FUnrealCanvasServiceRegistry();
	bLoaded = false;
	bStrictApproval = false;
}
