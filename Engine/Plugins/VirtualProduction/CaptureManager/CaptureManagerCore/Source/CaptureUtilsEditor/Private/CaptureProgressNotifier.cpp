// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureProgressNotifier.h"

#include "Async/Async.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/PlatformTime.h"
#include "Internationalization/Text.h"
#include "OutputLogModule.h"
#include "Widgets/Notifications/SNotificationList.h"

#include <atomic>

#define LOCTEXT_NAMESPACE "CaptureProgressNotifier"

namespace UE::CaptureProgressNotifier::Private
{
	FText OrDefault(const FText& InText, const FText& InDefault)
	{
		return InText.IsEmpty() ? InDefault : InText;
	}

	FCaptureProgressNotifier::FFormatConfig ResolveFormatConfig(const FCaptureProgressNotifier::FFormatConfig& InConfig)
	{
		FCaptureProgressNotifier::FFormatConfig Resolved = InConfig;
		Resolved.StartingSubText = OrDefault(InConfig.StartingSubText, LOCTEXT("Starting", "Starting..."));
		Resolved.ProgressRatioFormat = OrDefault(InConfig.ProgressRatioFormat, LOCTEXT("ProgressRatioFmt", "{0} / {1}"));
		Resolved.ProgressFormat = OrDefault(InConfig.ProgressFormat, LOCTEXT("ProgressFmt", "{0}"));
		Resolved.ElapsedFormat = OrDefault(InConfig.ElapsedFormat, LOCTEXT("ElapsedFmt", "Finished in {1}s."));
		Resolved.AbandonedText = OrDefault(InConfig.AbandonedText, LOCTEXT("Abandoned", "The operation ended without reporting a result."));
		return Resolved;
	}
}

class FCaptureProgressNotifier::FImpl
{
public:

	FImpl(const FText& InTitle, const FFormatConfig& InFormatConfig);
	~FImpl();

	FImpl(const FImpl&) = delete;
	FImpl& operator=(const FImpl&) = delete;

	/** Game thread. Opens the pending toast, or does nothing when Slate is unavailable. */
	void StartShowing();

	/** Attaches a hyperlink button to the notification. */
	void AttachButton(const FText& InButtonText, FSimpleDelegate InButtonDelegate);

	/**
	 * Records the latest completed value from any thread.
	 *
	 * @return true when the caller should schedule a game-thread flush. False is the common answer on a
	 *         busy producer - the throttle window is still open, a flush is already pending, or the run
	 *         has finished - and costs only a couple of atomic loads, so a per-frame caller does not pay
	 *         to schedule work that would be discarded.
	 */
	bool StoreProgress(float InCompleted);

	/**
	 * Records the total from any thread. Returns whether a flush should be scheduled.
	 *
	 * Deliberately ignores the throttle window: this arrives once, before the first progress report, and
	 * turns a bare value into a ratio, so it is worth showing immediately.
	 */
	bool StoreTotal(float InTotal);

	/**
	 * Claims the single completion from any thread. Returns false when one already happened.
	 *
	 * On success, OutFinalCompleted receives the completed value as of the claim, so a progress report racing in
	 * after Finish cannot change the count shown in the settled toast.
	 */
	bool ClaimFinish(float& OutFinalCompleted);

	/** Any thread. True once a Finish has been claimed. */
	bool IsFinished() const;

	/** Game thread. Writes the pending values into the toast. Already rate-limited by its scheduler. */
	void FlushProgress();

	/** Game thread. Replaces the title and redraws progress, unless the toast has settled. */
	void ApplyTitle(const FText& InTitle);

	/** Game thread. Writes the final message and lets the toast fade. */
	void Finish(const FText& InMessage, bool bInSucceeded, float InFinalCompleted);

private:

	FText BuildProgressText() const;

	/** Game thread only. False once Slate has shut down, when touching a notification is no longer safe. */
	bool CanTouchSlate() const;

	/** Game thread only. */
	FText Title;

	/** Resolved once at construction; immutable afterwards, so readable from any thread. */
	const FFormatConfig FormatConfig;

	/** Game thread only. Null when Slate is unavailable or the toast has already settled. */
	TSharedPtr<SNotificationItem> ActiveItem;

	std::atomic<float> Completed{ 0.0f };
	std::atomic<float> Total{ 0.0f };

	/**
	 * Earliest time another progress flush may be scheduled.
	 *
	 * The throttle lives here, on the producer side, rather than in FlushProgress: the game thread drains
	 * its queue fast enough that bUpdateQueued is usually clear again by the next frame, so a throttle
	 * applied after the hop would still allocate and post a task per frame only to discard it.
	 */
	std::atomic<double> NextUpdateTime{ 0.0 };

	/**
	 * Set while a game-thread flush is already scheduled.
	 *
	 * Backstop for the case the throttle cannot cover: a game thread stalled for longer than the window,
	 * where waiting flushes would otherwise pile up behind it.
	 */
	std::atomic<bool> bUpdateQueued{ false };

	/** Set by the first Finish, after which progress and title updates are ignored. */
	std::atomic<bool> bFinished{ false };

	double StartTime = 0.0;

	/** Throttle on-screen text updates; per-frame churn is wasted Slate work. */
	static constexpr double UpdateThrottleSeconds = 0.25;
};

TSharedRef<FCaptureProgressNotifier> FCaptureProgressNotifier::Attach(
	const FText& InTitle,
	TOptional<FButtonInfo> InButtonInfo,
	const FFormatConfig& InFormatConfig)
{
	check(IsInGameThread());

	TSharedRef<FCaptureProgressNotifier> Notifier = MakeShared<FCaptureProgressNotifier>(InTitle, InFormatConfig, FPrivateToken());
	Notifier->Impl->StartShowing();

	if (InButtonInfo.IsSet())
	{
		FButtonInfo ButtonInfo = MoveTemp(InButtonInfo.GetValue());
		Notifier->Impl->AttachButton(ButtonInfo.Text, MoveTemp(ButtonInfo.Delegate));
	}

	return Notifier;
}

FCaptureProgressNotifier::FCaptureProgressNotifier(const FText& InTitle, const FFormatConfig& InFormatConfig, FPrivateToken)
	: Impl(MakePimpl<FImpl>(InTitle, InFormatConfig))
{
}

FCaptureProgressNotifier::~FCaptureProgressNotifier() = default;

void FCaptureProgressNotifier::RunOnGameThread(TUniqueFunction<void(FImpl&)> InWork)
{
	if (IsInGameThread())
	{
		InWork(*Impl);
		return;
	}

	AsyncTask(ENamedThreads::GameThread, [Self = AsShared(), Work = MoveTemp(InWork)]() mutable
	{
		Work(*Self->Impl);
	});
}

void FCaptureProgressNotifier::SetTotal(float InTotal)
{
	if (!Impl->StoreTotal(InTotal))
	{
		return;
	}

	RunOnGameThread([](FImpl& InImpl)
	{
		InImpl.FlushProgress();
	});
}

void FCaptureProgressNotifier::UpdateProgress(float InCompleted)
{
	if (!Impl->StoreProgress(InCompleted))
	{
		return;
	}

	RunOnGameThread([](FImpl& InImpl)
	{
		InImpl.FlushProgress();
	});
}

void FCaptureProgressNotifier::SetTitle(const FText& InTitle)
{
	if (Impl->IsFinished())
	{
		return;
	}

	RunOnGameThread([Title = InTitle](FImpl& InImpl)
	{
		InImpl.ApplyTitle(Title);
	});
}

void FCaptureProgressNotifier::FinishSuccess(const FText& InMessage)
{
	float FinalCompleted = 0.0f;
	if (!Impl->ClaimFinish(FinalCompleted))
	{
		return;
	}

	RunOnGameThread([Message = InMessage, FinalCompleted](FImpl& InImpl)
	{
		InImpl.Finish(Message, true, FinalCompleted);
	});
}

void FCaptureProgressNotifier::FinishFailure(const FText& InMessage)
{
	float FinalCompleted = 0.0f;
	if (!Impl->ClaimFinish(FinalCompleted))
	{
		return;
	}

	RunOnGameThread([Message = InMessage, FinalCompleted](FImpl& InImpl)
	{
		InImpl.Finish(Message, false, FinalCompleted);
	});
}

FCaptureProgressNotifier::FImpl::FImpl(const FText& InTitle, const FFormatConfig& InFormatConfig)
	: Title(InTitle)
	, FormatConfig(UE::CaptureProgressNotifier::Private::ResolveFormatConfig(InFormatConfig))
	, StartTime(FPlatformTime::Seconds())
{
}

FCaptureProgressNotifier::FImpl::~FImpl()
{
	if (!ActiveItem.IsValid())
	{
		return;
	}

	// The last reference to the notifier can be released on a worker, so the toast cannot simply be
	// expired here. Hand it to the game thread and let the final release happen there; if that never
	// runs because the engine is shutting down, the toast dies with the notification manager anyway.
	auto ExpireAbandonedToast = [AbandonedText = FormatConfig.AbandonedText](TSharedPtr<SNotificationItem> InItem)
	{
		if (!FSlateApplication::IsInitialized())
		{
			return;
		}

		if (InItem->GetCompletionState() == SNotificationItem::CS_Pending)
		{
			InItem->SetText(AbandonedText);
			InItem->SetHyperlink(nullptr);
			InItem->SetSubText(FText::GetEmpty());
			InItem->SetCompletionState(SNotificationItem::CS_Fail);
		}

		InItem->ExpireAndFadeout();
	};

	if (IsInGameThread())
	{
		ExpireAbandonedToast(MoveTemp(ActiveItem));
		return;
	}

	AsyncTask(ENamedThreads::GameThread, [Item = MoveTemp(ActiveItem), ExpireAbandonedToast]() mutable
	{
		ExpireAbandonedToast(MoveTemp(Item));
	});
}

void FCaptureProgressNotifier::FImpl::StartShowing()
{
	check(IsInGameThread());

	// A commandlet or a cooked run has no notification manager to talk to. Leaving ActiveItem null makes
	// every later call a no-op, which is why none of them need their own headless guard.
	if (!FSlateApplication::IsInitialized())
	{
		return;
	}

	FNotificationInfo Info(Title);
	Info.bFireAndForget = false;
	Info.bUseSuccessFailIcons = true;
	Info.bUseThrobber = true;
	Info.bUseLargeFont = false;
	Info.FadeOutDuration = 1.0f;
	Info.ExpireDuration = 4.0f;

	ActiveItem = FSlateNotificationManager::Get().AddNotification(Info);

	if (ActiveItem.IsValid())
	{
		ActiveItem->SetCompletionState(SNotificationItem::CS_Pending);
		ActiveItem->SetSubText(FormatConfig.StartingSubText);
	}
}

void FCaptureProgressNotifier::FImpl::AttachButton(const FText& InButtonText, FSimpleDelegate InButtonDelegate)
{
	check(IsInGameThread());

	if (!ActiveItem.IsValid())
	{
		return;
	}

	SNotificationItem::ECompletionState CompletionState = ActiveItem->GetCompletionState();
	if (CompletionState != SNotificationItem::CS_Pending)
	{
		return;
	}

	ActiveItem->SetHyperlink(InButtonDelegate, InButtonText);
}

bool FCaptureProgressNotifier::FImpl::StoreProgress(float InCompleted)
{
	// Stored unconditionally even when the update is throttled away, so whichever flush does run reports
	// the newest value rather than the one that happened to win a window.
	Completed.store(InCompleted, std::memory_order_relaxed);

	if (bFinished.load(std::memory_order_acquire))
	{
		return false;
	}

	const double Now = FPlatformTime::Seconds();
	double AllowedFrom = NextUpdateTime.load(std::memory_order_acquire);

	if (Now < AllowedFrom)
	{
		return false;
	}

	// Claims the window, so concurrent reporters cannot both schedule from the same one. Losing the
	// exchange means another thread just took it, which is exactly the flush this call wanted.
	if (!NextUpdateTime.compare_exchange_strong(AllowedFrom, Now + UpdateThrottleSeconds, std::memory_order_acq_rel))
	{
		return false;
	}

	return !bUpdateQueued.exchange(true, std::memory_order_acq_rel);
}

bool FCaptureProgressNotifier::FImpl::StoreTotal(float InTotal)
{
	Total.store(InTotal, std::memory_order_relaxed);

	if (bFinished.load(std::memory_order_acquire))
	{
		return false;
	}

	return !bUpdateQueued.exchange(true, std::memory_order_acq_rel);
}

bool FCaptureProgressNotifier::FImpl::ClaimFinish(float& OutFinalCompleted)
{
	if (bFinished.exchange(true, std::memory_order_acq_rel))
	{
		return false;
	}

	OutFinalCompleted = Completed.load(std::memory_order_relaxed);
	return true;
}

bool FCaptureProgressNotifier::FImpl::IsFinished() const
{
	return bFinished.load(std::memory_order_acquire);
}

bool FCaptureProgressNotifier::FImpl::CanTouchSlate() const
{
	return ActiveItem.IsValid() && FSlateApplication::IsInitialized();
}

FText FCaptureProgressNotifier::FImpl::BuildProgressText() const
{
	const float CompletedValue = Completed.load(std::memory_order_relaxed);
	const float TotalValue = Total.load(std::memory_order_relaxed);

	if (TotalValue > 0.0f)
	{
		return FText::Format(
			FormatConfig.ProgressRatioFormat,
			FText::AsNumber(CompletedValue, &FormatConfig.NumberFormat),
			FText::AsNumber(TotalValue, &FormatConfig.NumberFormat));
	}

	return FText::Format(FormatConfig.ProgressFormat, FText::AsNumber(CompletedValue, &FormatConfig.NumberFormat));
}

void FCaptureProgressNotifier::FImpl::FlushProgress()
{
	check(IsInGameThread());

	// Cleared before the early returns below so that a report arriving during this flush can still queue
	// the next one; dropping the flag late would strand the most recent value.
	bUpdateQueued.store(false, std::memory_order_release);

	if (!CanTouchSlate() || bFinished.load(std::memory_order_acquire))
	{
		return;
	}

	ActiveItem->SetSubText(BuildProgressText());
}

void FCaptureProgressNotifier::FImpl::ApplyTitle(const FText& InTitle)
{
	check(IsInGameThread());

	Title = InTitle;

	if (!CanTouchSlate() || bFinished.load(std::memory_order_acquire))
	{
		return;
	}

	ActiveItem->SetText(Title);
	ActiveItem->SetSubText(BuildProgressText());
}

void FCaptureProgressNotifier::FImpl::Finish(const FText& InMessage, bool bInSucceeded, float InFinalCompleted)
{
	check(IsInGameThread());

	if (!CanTouchSlate())
	{
		ActiveItem.Reset();
		return;
	}

	const double ElapsedSeconds = FPlatformTime::Seconds() - StartTime;

	ActiveItem->SetCompletionState(bInSucceeded ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
	ActiveItem->SetText(InMessage);
	ActiveItem->SetSubText(FText::Format(
		FormatConfig.ElapsedFormat,
		FText::AsNumber(InFinalCompleted, &FormatConfig.NumberFormat),
		FText::AsNumber(FMath::RoundToInt(ElapsedSeconds))));

	if (!bInSucceeded)
	{
		// TryGet rather than a checked load: the link is clicked long after this runs, and a missing
		// output log should do nothing rather than take the editor down over a diagnostic convenience.
		ActiveItem->SetHyperlink(FSimpleDelegate::CreateLambda([]()
		{
			if (FOutputLogModule* OutputLogModule = FOutputLogModule::TryGet())
			{
				OutputLogModule->FocusOutputLog();
			}
		}), LOCTEXT("OpenOutputLog", "Open Output Log"));
	}
	else
	{
		ActiveItem->SetHyperlink(nullptr);
	}

	ActiveItem->ExpireAndFadeout();
	ActiveItem.Reset();
}

#undef LOCTEXT_NAMESPACE
