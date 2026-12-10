// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CaptureCancellableAsyncResult.h"
#include "CaptureManagerIngestBlueprintLibrary.h"
#include "Containers/Ticker.h"
#include "UObject/SoftObjectPath.h"

#include "CaptureManagerIngestAsyncResult.generated.h"

#define UE_API CAPTUREMANAGERINGESTBLUEPRINT_API

namespace UE::CaptureManager::IngestAsyncResultTest
{
struct FAccess;
}

/** Result payload of a successful Capture Manager async ingest. */
USTRUCT(BlueprintType, MinimalAPI)
struct FCaptureManagerTakeIngestResult
{
	GENERATED_BODY()

	/** Soft object path of the created FootageCaptureData asset. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Ingest")
	FSoftObjectPath CaptureDataAssetPath = FSoftObjectPath();
};

//~ Cancellation (Cancel(), the toast, or the tool's cancellation token) only asks the dispatcher to stop; the result
//~ still settles with whatever the dispatcher reports, as an Error beginning [Canceled] if it stopped.
/** Pending result of one Start*Ingest call. */
UCLASS(MinimalAPI)
class UCaptureManagerIngestAsyncResult : public UCaptureCancellableAsyncResult
{
	GENERATED_BODY()

public:
	//~ The base class reflects the property literally named Value into the call's return on success.
	/** Success payload; unset on failure. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Ingest")
	FCaptureManagerTakeIngestResult Value;

	/** ID returned by the dispatcher, or INDEX_NONE until assigned or when the ingest was rejected immediately. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Ingest")
	int32 IngestId = INDEX_NONE;

	//~ Native lifecycle. Game thread only.

	/**
	 * Binds the ingest delegates to this object, roots it until the first completion, and opens the progress toast
	 * titled InToastTitle. Call once, immediately before the library's async ingest function, and pass the delegates
	 * to it. The library may complete synchronously before it returns; that is safe because the root is taken before
	 * the delegates are handed out.
	 */
	UE_API void Start(
		ECaptureManagerIngestType InIngestType,
		const FText& InToastTitle,
		FCaptureManagerIngestSuccess& OutSuccessDelegate,
		FCaptureManagerIngestFailed& OutFailureDelegate);

	/**
	 * After Start(). Returns the progress callback to pass to the module's internal ingest runner. Callable from any
	 * thread and never touches this object, so it is safe after the result is gone. A report that arrives after the
	 * result has settled is not shown on the toast, but can still raise GetProgress().
	 */
	UE_API FCaptureManagerIngestConversionProgress MakeConversionProgressCallback() const;

	/** Whether this result is between Start() and its first completion. */
	bool IsPending() const
	{
		return bPending;
	}

private:
	friend struct UE::CaptureManager::IngestAsyncResultTest::FAccess;

	bool SetValue(FCaptureManagerTakeIngestResult&& InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}

	UFUNCTION()
	void OnIngestSuccess(int32 InIngestId, ECaptureManagerIngestType InIngestType, UFootageCaptureData* InFootageCaptureData);

	UFUNCTION()
	void OnIngestFailure(int32 InIngestId, ECaptureManagerIngestType InIngestType, FText InErrorMessage);

	/** Sends a requested cancellation to the dispatcher once IngestId is known. Sends at most once. */
	void DispatchCancelIfReady();

	/** Game-thread ticker bridging ShouldCancel() to the dispatcher. Returns whether to keep ticking. */
	bool TickCancellation();

	/** Removes the cancellation ticker, if registered. Safe to call from inside the ticker. */
	void StopCancellationPolling();

	/** Stops polling, releases the root and returns true on the first call; false once already settled. */
	bool Settle();

	/** Callbacks for a different ingest type are ignored; with bPending this gives first-completion-wins. */
	ECaptureManagerIngestType ExpectedIngestType = ECaptureManagerIngestType::MonoVideo;

	bool bPending = false;
	bool bCancelDispatched = false;
	FTSTicker::FDelegateHandle TickerHandle;

	FText ToastTitle;
	TSharedPtr<FCaptureProgressNotifier> Toast;
};

#undef UE_API
