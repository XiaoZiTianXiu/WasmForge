// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureCancellableAsyncResult.h"

#include "CaptureAsyncCallTracker.h"
#include "CaptureUtilsEditorModule.h"

#include "Async/Async.h"
#include "CoreGlobals.h"
#include "Misc/App.h"
#include "Misc/CoreMisc.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CaptureCancellableAsyncResult)

#define LOCTEXT_NAMESPACE "CaptureCancellableAsyncResult"

void UCaptureCancellableAsyncResult::Cancel()
{
	bCancelRequested = true;
}

float UCaptureCancellableAsyncResult::GetProgress() const
{
	return Progress->Get();
}

bool UCaptureCancellableAsyncResult::ShouldCancel() const
{
	return bCancelRequested || IsCanceled();
}

void UCaptureCancellableAsyncResult::Start()
{
	check(IsInGameThread());

	if (!bRooted)
	{
		AddToRoot();
		bRooted = true;
	}

	if (!Tracker.IsValid())
	{
		FCaptureUtilsEditorModule* Module = FCaptureUtilsEditorModule::Get();
		if (ensureMsgf(Module, TEXT("CaptureUtilsEditor is not loaded, so %s is not canceled before the engine exits."), *GetClass()->GetName()))
		{
			Tracker = Module->GetAsyncCallTracker();

			// Removed by EndWork() before Finish() drops the root, which only happens on the game thread, where the
			// exit waits. So the raw capture stays valid for as long as the tracker can call it.
			if (!Tracker->Add(this, GetClass()->GetName(), [this]() { Cancel(); }))
			{
				Tracker.Reset();
				Cancel();
			}
		}
	}
}

void UCaptureCancellableAsyncResult::EndWork()
{
	if (Tracker.IsValid())
	{
		Tracker->Remove(this);
	}
}

bool UCaptureCancellableAsyncResult::IsTrackedForExit() const
{
	return Tracker.IsValid() && Tracker->Contains(this);
}

void UCaptureCancellableAsyncResult::Finish()
{
	// At once, on the worker: the exit waits for this on the game thread, so it must not wait for the game thread.
	EndWork();

	if (!IsInGameThread())
	{
		// Still rooted until this runs, so the raw capture is safe, unless the exit has destroyed every UObject by then;
		// nothing needs the root released once the exit has begun.
		AsyncTask(ENamedThreads::GameThread, [this]()
		{
			if (!GExitPurge && !IsEngineExitRequested())
			{
				Finish();
			}
		});
		return;
	}

	if (bRooted)
	{
		bRooted = false;
		RemoveFromRoot();
	}
}

TSharedPtr<FCaptureProgressNotifier> UCaptureCancellableAsyncResult::OpenProgressToast(
	const FText& InTitle,
	const FCaptureProgressNotifier::FFormatConfig& InFormatConfig)
{
	check(IsInGameThread());

	if (IsRunningCommandlet() || FApp::IsUnattended())
	{
		return nullptr;
	}

	FCaptureProgressNotifier::FButtonInfo CancelButton;
	CancelButton.Text = LOCTEXT("Cancel", "Cancel");
	CancelButton.Delegate = FSimpleDelegate::CreateWeakLambda(this, [this]()
	{
		Cancel();
	});

	return FCaptureProgressNotifier::Attach(InTitle, MoveTemp(CancelButton), InFormatConfig);
}

#undef LOCTEXT_NAMESPACE
