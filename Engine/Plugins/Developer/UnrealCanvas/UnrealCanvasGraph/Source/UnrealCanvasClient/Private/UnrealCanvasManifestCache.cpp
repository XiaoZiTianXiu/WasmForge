// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasManifestCache.h"

#include "UnrealCanvasServerClient.h"

FUnrealCanvasManifestCache& FUnrealCanvasManifestCache::Get()
{
	static FUnrealCanvasManifestCache Instance;
	return Instance;
}

void FUnrealCanvasManifestCache::EnsureLoaded(TFunction<void(bool, const FText&)> OnDone)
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

	FUnrealCanvasServerClient::Get().FetchNodeKindManifest(
		[this, RequestGeneration](bool bSuccess, FUnrealCanvasNodeKindManifest&& InManifest, const FText& Error)
		{
			// `this` is a function-local static that outlives every caller, so no weak-pointer dance
			// is needed here -- unlike the widgets, which can and do die mid-request.
			bFetchInFlight = false;

			bool bAccepted = bSuccess;
			FText ReportedError = Error;

			if (RequestGeneration != Generation)
			{
				// Invalidated while this was in flight: it describes a server we are no longer
				// pointed at. Installing it would be worse than having no manifest, because the
				// wrongness would be invisible.
				bAccepted = false;
				ReportedError = NSLOCTEXT("UnrealCanvasClient", "ManifestSuperseded",
					"Node-kind manifest was superseded while loading; retry.");
			}
			else if (bSuccess)
			{
				Manifest = MoveTemp(InManifest);
				bLoaded = true;
			}

			// Move the queue aside before draining: a waiter is entitled to call EnsureLoaded again
			// (a retry, or a second panel opening in response to the first), and appending to the
			// array we are iterating would be a use-after-realloc.
			TArray<TFunction<void(bool, const FText&)>> Pending = MoveTemp(Waiters);
			Waiters.Reset();

			for (const TFunction<void(bool, const FText&)>& Waiter : Pending)
			{
				Waiter(bAccepted, ReportedError);
			}
		});
}

void FUnrealCanvasManifestCache::Invalidate()
{
	// An in-flight fetch is not cancelled -- it is disowned. Its completion still drains the waiters
	// so nobody hangs, but as a failure, and its payload is dropped on the generation check.
	++Generation;
	Manifest = FUnrealCanvasNodeKindManifest();
	bLoaded = false;
}
