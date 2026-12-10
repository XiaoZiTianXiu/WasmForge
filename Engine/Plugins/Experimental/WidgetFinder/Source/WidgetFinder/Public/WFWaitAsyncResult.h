// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResultJson.h"
#include "Containers/Ticker.h"
#include "CoreTypes.h"
#include "Templates/SharedPointer.h"
#include "WFWaitAsyncResult.generated.h"

struct FWidgetFinderWaitResponse;

/**
 * Async result for UWidgetFinderSubsystem::WaitForQuery, completing once with a FWidgetFinderWaitResponse as JSON.
 * Schema and value both come from that struct's reflection, so they stay in lockstep.
 */
UCLASS(MinimalAPI)
class UWidgetFinderWaitAsyncResult : public UAsyncFunctionResultJson
{
	GENERATED_BODY()

public:
	/** Complete this result, serializing the response into the JSON value the schema describes. */
	void Complete(const FWidgetFinderWaitResponse& Response);

	/**
	 * Poll the tool call for cancellation, to unregister the observer instead of leaving it active all session.
	 * Polled because FCancellationToken is a bare flag, and a wait without timeout would never clear its observer.
	 */
	void WatchForCancellation(int32 InObserverId);

protected:
	virtual TSharedRef<FJsonObject> MakeJsonSchema() const override;

private:
	/** Unregisters the observer once cancelled, and stops as soon as the wait is settled either way. */
	bool TickCancellation(float DeltaTime);

	/** The query observer this result waits on, or INDEX_NONE once nothing is left to unregister. */
	int32 ObserverId = INDEX_NONE;

	FTSTicker::FDelegateHandle CancellationTickerHandle;
};
