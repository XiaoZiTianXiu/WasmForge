// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureManagerIngestAsyncResult.h"
#include "CaptureManagerIngestUtils.h"

#include "CaptureData.h"
#include "UObject/StrongObjectPtr.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CaptureManagerIngestAsyncResult)

#define LOCTEXT_NAMESPACE "CaptureManagerIngestAsyncResult"

namespace UE::CaptureManager::Ingest::Private
{
	static const TCHAR* CanceledLabel = TEXT("Canceled");
	static const TCHAR* IngestFailedLabel = TEXT("IngestFailed");
}

void UCaptureManagerIngestAsyncResult::Start(
	ECaptureManagerIngestType InIngestType,
	const FText& InToastTitle,
	FCaptureManagerIngestSuccess& OutSuccessDelegate,
	FCaptureManagerIngestFailed& OutFailureDelegate)
{
	check(IsInGameThread());
	check(!bPending);

	ExpectedIngestType = InIngestType;
	ToastTitle = InToastTitle;

	OutSuccessDelegate.BindUFunction(this, GET_FUNCTION_NAME_CHECKED(UCaptureManagerIngestAsyncResult, OnIngestSuccess));
	OutFailureDelegate.BindUFunction(this, GET_FUNCTION_NAME_CHECKED(UCaptureManagerIngestAsyncResult, OnIngestFailure));

	// Dynamic delegates only reference this object weakly and the caller may drop the returned pointer, so
	// nothing else keeps it alive across the async gap.
	UCaptureCancellableAsyncResult::Start();

	// Not waited for at exit: the ingest dispatcher stops and waits for its worker then, and the worker never touches
	// this object. Waiting for this result would never end, as it settles through the core ticker, which the exit resets.
	EndWork();

	bPending = true;
	bCancelDispatched = false;

	// The dispatcher's CancelIngest is game-thread only and needs IngestId, which is assigned after the library
	// call returns, so requests from Cancel(), the toast or the tool's token are polled and forwarded from here.
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateWeakLambda(this, [this](float)
		{
			return TickCancellation();
		})
	);

	FCaptureProgressNotifier::FFormatConfig FormatConfig;
	FormatConfig.StartingSubText = LOCTEXT("IngestStarting", "Ingesting...");
	FormatConfig.ProgressFormat = LOCTEXT("IngestConversionProgress", "Converting media {0}%");
	FormatConfig.ElapsedFormat = LOCTEXT("IngestElapsed", "Finished in {1}s.");
	FormatConfig.AbandonedText = LOCTEXT("IngestAbandoned", "Ingest ended without reporting a result.");
	Toast = OpenProgressToast(ToastTitle, FormatConfig);
}

FCaptureManagerIngestConversionProgress UCaptureManagerIngestAsyncResult::MakeConversionProgressCallback() const
{
	// Converter workers report concurrently and out of order, and may outlive this object; the shared state and the
	// notifier both tolerate that, and the notifier ignores reports once settled.
	return FCaptureManagerIngestConversionProgress::CreateLambda(
		[Progress = GetProgressState(), Toast = Toast](double InProgress)
		{
			Progress->Raise(static_cast<float>(InProgress));
			if (Toast)
			{
				Toast->UpdateProgress(Progress->Get() * 100.0f);
			}
		});
}

void UCaptureManagerIngestAsyncResult::DispatchCancelIfReady()
{
	check(IsInGameThread());

	if (!bPending || bCancelDispatched || IngestId == INDEX_NONE || !ShouldCancel())
	{
		return;
	}

	// Latched before calling out: the dispatcher may settle this result synchronously. The return value is not
	// needed; false only means the outcome is already on its way, which settles this result regardless.
	bCancelDispatched = true;

	if (Toast)
	{
		Toast->SetTitle(FText::Format(LOCTEXT("IngestCanceling", "Canceling: {0}"), ToastTitle));
	}

	if (const TFunction<bool(int32)>& Override = UE::CaptureManager::Ingest::Private::GetCancelIngestOverride())
	{
		Override(IngestId);
	}
	else
	{
		UCaptureManagerIngestBlueprintLibrary::CancelIngest(IngestId);
	}
}

bool UCaptureManagerIngestAsyncResult::TickCancellation()
{
	check(IsInGameThread());

	// The dispatcher is external code that may settle this result and drop its root.
	TStrongObjectPtr<UCaptureManagerIngestAsyncResult> Guard(this);

	DispatchCancelIfReady();

	if (!bPending || bCancelDispatched)
	{
		StopCancellationPolling();
		return false;
	}

	return true;
}

void UCaptureManagerIngestAsyncResult::StopCancellationPolling()
{
	if (TickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
		TickerHandle.Reset();
	}
}

bool UCaptureManagerIngestAsyncResult::Settle()
{
	if (!bPending)
	{
		return false;
	}

	bPending = false;
	StopCancellationPolling();
	Finish();
	return true;
}

void UCaptureManagerIngestAsyncResult::OnIngestSuccess(
	int32 InIngestId, ECaptureManagerIngestType InIngestType, UFootageCaptureData* InFootageCaptureData)
{
	using namespace UE::CaptureManager;
	using namespace UE::CaptureManager::Ingest::Private;

	// Listeners of the completion run external code, and Settle() drops the root.
	TStrongObjectPtr<UCaptureManagerIngestAsyncResult> Guard(this);

	if (!bPending || InIngestType != ExpectedIngestType || !Settle())
	{
		return;
	}

	if (!InFootageCaptureData)
	{
		const FString FormattedError = FormatAsyncError(IngestFailedLabel, TEXT("The ingest reported success but produced no FootageCaptureData asset; escalate."));
		if (Toast)
		{
			Toast->FinishFailure(FText::Format(LOCTEXT("IngestFailedFmt", "{0} failed: {1}"), ToastTitle, FText::FromString(StripAsyncErrorLabel(FormattedError))));
		}
		SetError(FormattedError);
		return;
	}

	GetProgressState()->Set(1.0f);
	if (Toast)
	{
		Toast->FinishSuccess(FText::Format(LOCTEXT("IngestSucceeded", "Ingested {0}"), FText::FromString(InFootageCaptureData->GetName())));
	}

	FCaptureManagerTakeIngestResult Result;
	Result.CaptureDataAssetPath = FSoftObjectPath(InFootageCaptureData);
	SetValue(MoveTemp(Result));
}

void UCaptureManagerIngestAsyncResult::OnIngestFailure(
	int32 InIngestId, ECaptureManagerIngestType InIngestType, FText InErrorMessage)
{
	using namespace UE::CaptureManager;
	using namespace UE::CaptureManager::Ingest::Private;

	if (!bPending || InIngestType != ExpectedIngestType)
	{
		return;
	}

	// Listeners of the completion run external code, and Settle() drops the root.
	TStrongObjectPtr<UCaptureManagerIngestAsyncResult> Guard(this);

	// Only a cancel that reached the dispatcher can explain this failure; a request still waiting for IngestId, or one
	// that came too late to be sent, leaves the dispatcher's own reason standing.
	const bool bCanceled = bCancelDispatched;
	if (!Settle())
	{
		return;
	}

	const FString FormattedError = bCanceled
		? FormatAsyncError(CanceledLabel, FString::Printf(TEXT("The ingest was canceled before it finished (%s). Do not retry unless asked."), *InErrorMessage.ToString()))
		: FormatAsyncError(IngestFailedLabel, InErrorMessage.ToString());

	if (Toast)
	{
		Toast->FinishFailure(bCanceled
			? FText::Format(LOCTEXT("IngestCanceledFmt", "{0}: canceled"), ToastTitle)
			: FText::Format(LOCTEXT("IngestFailedFmt", "{0} failed: {1}"), ToastTitle, InErrorMessage));
	}

	SetError(FormattedError);
}

#undef LOCTEXT_NAMESPACE
