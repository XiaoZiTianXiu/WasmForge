// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFProgressNotification.h"

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreGlobals.h"
#include "Delegates/Delegate.h"
#include "HAL/PlatformTime.h"
#include "Internationalization/Internationalization.h"
#include "Misc/App.h"
#include "Misc/AsyncTaskNotification.h"
#include "Misc/CoreDelegates.h"
#include "Templates/Tuple.h"
#include "Templates/UnrealTemplate.h"
#include "Templates/UniquePtr.h"

#define LOCTEXT_NAMESPACE "MTFProgressNotification"

namespace UE::MTF::Private
{

namespace
{
	// Each FAsyncTaskNotification::SetProgressText queues its own game-thread ticker carrying a text snapshot, so pushing
	// one per update builds a backlog that keeps replaying stale lines long after the work ends. Cap the refresh instead.
	constexpr double ProgressRefreshSeconds = 0.25;

	bool GForceHeadlessProgressNotification = false;

	bool CanRenderProgressNotification()
	{
		// Without a Slate app FAsyncTaskNotification falls back to the logging impl, which prints every progress update; headless belongs to the log heartbeats.
		return !GForceHeadlessProgressNotification && FApp::CanEverRender() && !IsRunningCommandlet();
	}
}

class FMTFProgressNotification : public TSharedFromThis<FMTFProgressNotification>
{
public:
	~FMTFProgressNotification()
	{
		StopPolling();
	}

	void Initialize(const FText& ProgressText)
	{
		if (!CanRenderProgressNotification())
		{
			return;
		}

		// No LogCategory: the notification impl echoes every SetProgressText to the log, once per refresh.
		FAsyncTaskNotificationConfig NotificationConfig;
		NotificationConfig.TitleText = LOCTEXT("Title", "Modular Tests");
		NotificationConfig.ProgressText = ProgressText;
		NotificationConfig.bCanCancel = TAttribute<bool>::CreateSP(this, &FMTFProgressNotification::CanCancel);
		NotificationConfig.bKeepOpenOnFailure = true;
		Toast = MakeUnique<FAsyncTaskNotification>(NotificationConfig);

		LastPushedProgressText = FTextSnapshot(ProgressText);
		LastPushSeconds = FPlatformTime::Seconds();

		// End of frame rather than FTSTicker: cancel handlers tear down test runs, which pump FTSTicker by hand.
		EndFrameHandle = FCoreDelegates::OnEndFrame.AddSP(this, &FMTFProgressNotification::HandleEndFrame);
	}

	void SetProgressText(const FText& ProgressText)
	{
		// "Canceling..." stays up until the owner closes the toast, rather than being overwritten by the teardown it triggered.
		if (!Toast || bComplete || bCancelRequested)
		{
			return;
		}

		PendingProgressText = ProgressText;
		bHasPendingProgressText = true;
		FlushProgressText(FPlatformTime::Seconds());
	}

	void Complete(const FText& ProgressText, bool bSuccess)
	{
		if (bComplete)
		{
			return;
		}

		bComplete = true;
		bHasPendingProgressText = false;
		StopPolling();
		// A handler that completes the notification while a cancel is being dispatched must not drop the handlers still waiting to run
		if (!bDispatchingCancel)
		{
			CancelHandlers.Reset();
		}

		if (Toast)
		{
			Toast->SetComplete(LOCTEXT("Title", "Modular Tests"), ProgressText, bSuccess);
		}
	}

	bool IsComplete() const
	{
		return bComplete;
	}

	bool IsCancelRequested() const
	{
		return bCancelRequested;
	}

	void RequestCancel()
	{
		if (!LatchCancel())
		{
			return;
		}

		// A handler can release the last scope holding this.
		TSharedRef<FMTFProgressNotification> KeepAlive = AsShared();

		// Taken one at a time from the live list: a handler that releases another scope removes that scope's handler before
		// it runs, and the local keeps a handler alive while it releases its own scope.
		TGuardValue<bool> DispatchGuard(bDispatchingCancel, true);
		while (!CancelHandlers.IsEmpty())
		{
			TFunction<void()> Handler = MoveTemp(CancelHandlers[0].Value);
			CancelHandlers.RemoveAt(0);
			Handler();
		}
	}

	void MarkCanceled()
	{
		if (LatchCancel())
		{
			CancelHandlers.Reset();
		}
	}

	FDelegateHandle AddCancelHandler(TFunction<void()> Handler)
	{
		if (bComplete || bCancelRequested)
		{
			return FDelegateHandle();
		}

		const FDelegateHandle Handle(FDelegateHandle::GenerateNewHandle);
		CancelHandlers.Emplace(Handle, MoveTemp(Handler));
		return Handle;
	}

	void RemoveCancelHandler(FDelegateHandle Handle)
	{
		CancelHandlers.RemoveAll([Handle](const TPair<FDelegateHandle, TFunction<void()>>& Handler) { return Handler.Key == Handle; });
	}

private:
	bool LatchCancel()
	{
		if (bCancelRequested || bComplete)
		{
			return false;
		}

		bCancelRequested = true;

		if (Toast)
		{
			// Canceling is the user's own action, so its failed close needs no acknowledgment.
			Toast->SetKeepOpenOnFailure(false);
			Toast->SetProgressText(LOCTEXT("Canceling", "Canceling..."));
			bHasPendingProgressText = false;
		}

		return true;
	}

	bool CanCancel() const
	{
		// An ignored click leaves the prompt action stuck on Cancel, so a button shown after it could never register a click.
		return !bComplete && !bCancelRequested && !bCancelClickIgnored && !CancelHandlers.IsEmpty();
	}

	void HandleEndFrame()
	{
		// The prompt action only resets on a state change, so a click stays pending for the rest of the toast's life. One that
		// landed after the last handler was removed had nothing to cancel, and must not fire on a handler registered later.
		if (Toast && Toast->GetPromptAction() == EAsyncTaskNotificationPromptAction::Cancel && !bCancelClickIgnored)
		{
			if (CancelHandlers.IsEmpty())
			{
				bCancelClickIgnored = true;
			}
			else
			{
				RequestCancel();
				return;
			}
		}

		FlushProgressText(FPlatformTime::Seconds());
	}

	void FlushProgressText(double NowSeconds)
	{
		if (!bHasPendingProgressText || NowSeconds - LastPushSeconds < ProgressRefreshSeconds)
		{
			return;
		}

		bHasPendingProgressText = false;

		if (!LastPushedProgressText.IdenticalTo(PendingProgressText))
		{
			// The pointer used by the bound text has changed, however the text may still be the same - check that now
			if (!LastPushedProgressText.IsDisplayStringEqualTo(PendingProgressText))
			{
				// The source text has changed, so update the internal text
				Toast->SetProgressText(PendingProgressText);
			}

			// Update this even if the text is lexically identical, as it will update the pointer compared by IdenticalTo for the next Tick
			LastPushedProgressText = FTextSnapshot(PendingProgressText);
			LastPushSeconds = NowSeconds;
		}
	}

	void StopPolling()
	{
		if (EndFrameHandle.IsValid())
		{
			FCoreDelegates::OnEndFrame.Remove(EndFrameHandle);
			EndFrameHandle.Reset();
		}
	}

	TUniquePtr<FAsyncTaskNotification> Toast;
	TArray<TPair<FDelegateHandle, TFunction<void()>>> CancelHandlers;
	FDelegateHandle EndFrameHandle;
	FText PendingProgressText;
	FTextSnapshot LastPushedProgressText;
	double LastPushSeconds = 0.0;
	bool bHasPendingProgressText = false;
	bool bCancelClickIgnored = false;
	bool bDispatchingCancel = false;
	bool bCancelRequested = false;
	bool bComplete = false;
};

namespace
{
	TWeakPtr<FMTFProgressNotification> GActiveProgressNotification;
}

} // namespace UE::MTF::Private

namespace UE::MTF
{

FMTFProgressScope::~FMTFProgressScope()
{
	Reset();
}

FMTFProgressScope::FMTFProgressScope(FMTFProgressScope&& Other)
	: Notification(MoveTemp(Other.Notification))
	, CancelHandlerHandle(Other.CancelHandlerHandle)
	, bOwner(Other.bOwner)
{
	Other.CancelHandlerHandle.Reset();
	Other.bOwner = false;
}

FMTFProgressScope& FMTFProgressScope::operator=(FMTFProgressScope&& Other)
{
	if (this != &Other)
	{
		Reset();

		Notification = MoveTemp(Other.Notification);
		CancelHandlerHandle = Other.CancelHandlerHandle;
		bOwner = Other.bOwner;

		Other.CancelHandlerHandle.Reset();
		Other.bOwner = false;
	}

	return *this;
}

FMTFProgressScope FMTFProgressScope::Acquire(const FText& ProgressText)
{
	FMTFProgressScope Scope;

	// A toast already canceling drops text and refuses handlers until its owner closes it, so a new operation starts its own.
	TSharedPtr<Private::FMTFProgressNotification> ActiveNotification = Private::GActiveProgressNotification.Pin();
	if (ActiveNotification.IsValid() && !ActiveNotification->IsComplete() && !ActiveNotification->IsCancelRequested())
	{
		Scope.Notification = MoveTemp(ActiveNotification);
		Scope.Notification->SetProgressText(ProgressText);
		return Scope;
	}

	return AcquireNew(ProgressText);
}

FMTFProgressScope FMTFProgressScope::AcquireNew(const FText& ProgressText)
{
	TSharedRef<Private::FMTFProgressNotification> NewNotification = MakeShared<Private::FMTFProgressNotification>();
	NewNotification->Initialize(ProgressText);
	Private::GActiveProgressNotification = NewNotification;

	FMTFProgressScope Scope;
	Scope.Notification = NewNotification;
	Scope.bOwner = true;
	return Scope;
}

bool FMTFProgressScope::IsNotificationActive()
{
	TSharedPtr<Private::FMTFProgressNotification> ActiveNotification = Private::GActiveProgressNotification.Pin();
	return ActiveNotification.IsValid() && !ActiveNotification->IsComplete();
}

void FMTFProgressScope::SetProgressText(const FText& ProgressText)
{
	if (Notification.IsValid())
	{
		Notification->SetProgressText(ProgressText);
	}
}

void FMTFProgressScope::Complete(const FText& ProgressText, bool bSuccess)
{
	if (!Notification.IsValid())
	{
		return;
	}

	if (bOwner)
	{
		Notification->Complete(ProgressText, bSuccess);
	}
	else
	{
		Notification->SetProgressText(ProgressText);
	}
}

bool FMTFProgressScope::IsCancelRequested() const
{
	return Notification.IsValid() && Notification->IsCancelRequested();
}

void FMTFProgressScope::RequestCancel()
{
	if (Notification.IsValid())
	{
		Notification->RequestCancel();
	}
}

void FMTFProgressScope::MarkCanceled()
{
	if (Notification.IsValid())
	{
		Notification->MarkCanceled();
	}
}

void FMTFProgressScope::SetCancelHandler(TFunction<void()> Handler)
{
	if (!Notification.IsValid())
	{
		return;
	}

	Notification->RemoveCancelHandler(CancelHandlerHandle);
	CancelHandlerHandle = Notification->AddCancelHandler(MoveTemp(Handler));
}

void FMTFProgressScope::Reset()
{
	if (!Notification.IsValid())
	{
		return;
	}

	// Cleared before closing so a re-entrant call through the close sees an already-released scope.
	TSharedPtr<Private::FMTFProgressNotification> ReleasedNotification = MoveTemp(Notification);
	const bool bWasOwner = bOwner;
	bOwner = false;

	ReleasedNotification->RemoveCancelHandler(CancelHandlerHandle);
	CancelHandlerHandle.Reset();

	if (bWasOwner && !ReleasedNotification->IsComplete())
	{
		const FText CloseText = ReleasedNotification->IsCancelRequested()
			? LOCTEXT("Canceled", "Canceled")
			: LOCTEXT("Stopped", "Stopped");
		ReleasedNotification->Complete(CloseText, /*bSuccess*/ false);
	}
}

FMTFProgressNotificationTestScope::FMTFProgressNotificationTestScope()
	: HiddenNotification(Private::GActiveProgressNotification)
	, bPreviousForceHeadless(Private::GForceHeadlessProgressNotification)
{
	Private::GActiveProgressNotification.Reset();
	Private::GForceHeadlessProgressNotification = true;
}

FMTFProgressNotificationTestScope::~FMTFProgressNotificationTestScope()
{
	Private::GActiveProgressNotification = HiddenNotification;
	Private::GForceHeadlessProgressNotification = bPreviousForceHeadless;
}

} // namespace UE::MTF

#undef LOCTEXT_NAMESPACE
