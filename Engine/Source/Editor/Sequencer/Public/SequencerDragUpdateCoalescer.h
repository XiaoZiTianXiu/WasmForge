// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/TimerHandle.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

namespace UE::Sequencer
{

/** Non-template core of TDragUpdateCoalescer: the inline-first gate and the pre-paint flush timer. */
struct FDragUpdateFlushScheduler
{
	FDragUpdateFlushScheduler() = default;
	UE_NONCOPYABLE(FDragUpdateFlushScheduler)

	~FDragUpdateFlushScheduler();

	/** Returns true when this update is the drag's first in the current frame and should apply inline now.
	 * A true result consumes the frame's inline apply and cancels any scheduled flush. */
	bool ShouldApplyInline();

	/** Schedule the one-shot pre-paint flush. Nothing is scheduled without GEditor.
	 * An already-armed flush keeps its original function, so that function must read the newest
	 * state at fire time. The token only covers this scheduler, the caller keeps its captures alive. */
	void ScheduleFlush(TFunction<void()> InFlushFunction);

	void CancelFlush();

	/** True while the one-shot pre-paint flush is armed */
	bool IsFlushArmed() const;

	/** Cancel any scheduled flush and reopen the inline gate for a new drag. */
	void Reset();

	/** Token deferred callers watch to detect destruction during a callback. */
	TWeakPtr<const int32> GetLifetimeToken() const
	{
		return LifetimeToken;
	}

private:
	/** GFrameCounter of the last inline apply, bounding a drag to one inline apply per frame. Reset reopens the gate for the next drag. */
	TOptional<uint64> LastInlineApplyFrame;

	FTimerHandle FlushTimerHandle;

	/** Lifetime token the armed delegate watches, so a flush firing after this scheduler died runs nothing */
	TSharedRef<int32> LifetimeToken = MakeShared<int32>(0);
};

/**
 * Coalesces per-mouse-message drag work to a bounded per-frame cost. A drag's first update in each
 * frame applies inline, the rest collapse into the pending payload and apply in a one-shot flush that
 * fires before Slate paints. Without GEditor nothing schedules and the payload waits for the next
 * update or the release.
 */
template<typename PayloadType>
struct TDragUpdateCoalescer
{
	/** Set once per drag. Every inline, flushed, and release apply runs this function */
	void SetApplyFunction(TFunction<void(const PayloadType&)> InApplyFunction)
	{
		ApplyFunction = MoveTemp(InApplyFunction);
	}

	/** Replace the pending payload with the newest update, applying it inline if the gate is open.
	 * A re-entrant call applies the incoming update inline without touching the pending payload. */
	void Submit(PayloadType InPayload)
	{
		if (bApplying)
		{
			bHasApplied = true;
			ApplyUnderGuard(InPayload);
			return;
		}

		Pending = MoveTemp(InPayload);
		ApplyInlineOrScheduleFlush();
	}

	/** Accumulate the update into the pending payload instead of replacing it. The first delta
	 * folds into a default-constructed payload, which must be the additive identity.
	 * A re-entrant call applies the incoming delta inline without touching the pending payload. */
	void Accumulate(const PayloadType& InDelta)
	{
		if (bApplying)
		{
			bHasApplied = true;
			ApplyUnderGuard(InDelta);
			return;
		}

		Pending = Pending.Get(PayloadType()) + InDelta;
		ApplyInlineOrScheduleFlush();
	}

	/** Returns true when the caller should apply the update inline now. No payload is built or
	 * stored on this path, a coalescing caller stores one with CoalescePending after a false return. */
	bool ShouldApplyInline()
	{
		if (bApplying)
		{
			bHasApplied = true;
			return true;
		}

		if (Scheduler.ShouldApplyInline())
		{
			Pending.Reset();
			bHasApplied = true;
			return true;
		}

		return false;
	}

	/** Store the payload for the pre-paint flush. Replace semantics only, accumulated payloads
	 * go through Accumulate. Only meaningful after ShouldApplyInline returned false. */
	void CoalescePending(PayloadType InPayload)
	{
		Pending = MoveTemp(InPayload);
		ScheduleFlush();
	}

	/** Discard any pending update and reset for the next drag, then apply the payload under the re-entrancy guard. */
	void ApplyNow(const PayloadType& InPayload)
	{
		Reset();
		bHasApplied = true;

		ApplyUnderGuard(InPayload);
	}

	/** Apply any pending payload now and cancel the scheduled flush. */
	void Flush()
	{
		Scheduler.CancelFlush();
		ApplyPending();
	}

	/** True while a coalesced payload is still held. */
	bool HasPending() const
	{
		return Pending.IsSet();
	}

	/** True once an apply was granted or run since the last reset. */
	bool HasApplied() const
	{
		return bHasApplied;
	}

	/** Discard any pending payload, cancel the flush, and reopen the gate for a new drag.
	 * The apply function survives, SetApplyFunction rebinds it. */
	void Reset()
	{
		Scheduler.Reset();
		Pending.Reset();
		bHasApplied = false;
	}

private:
	/** Run the stored apply function on the payload under the re-entrancy guard.
	 * The apply may destroy this coalescer with its owner, so the restore goes through the token. */
	void ApplyUnderGuard(const PayloadType& InPayload)
	{
		// Copy so a re-entrant rebind or the owner's destruction cannot free the function mid-call
		const TFunction<void(const PayloadType&)> LocalApplyFunction = ApplyFunction;

		const TWeakPtr<const int32> LifetimeToken = Scheduler.GetLifetimeToken();
		const bool bWasApplying = bApplying;
		bApplying = true;
		LocalApplyFunction(InPayload);

		if (LifetimeToken.IsValid())
		{
			bApplying = bWasApplying;
		}
	}

	/** Apply the pending payload inline if the gate is open, otherwise schedule the flush. */
	void ApplyInlineOrScheduleFlush()
	{
		if (Scheduler.ShouldApplyInline())
		{
			ApplyPending();
			return;
		}

		ScheduleFlush();
	}

	void ApplyPending()
	{
		if (Pending.IsSet())
		{
			const PayloadType Payload = MoveTemp(Pending.GetValue());
			Pending.Reset();
			bHasApplied = true;

			ApplyUnderGuard(Payload);
		}
	}

	void ScheduleFlush()
	{
		// The armed timer already holds its callback, skip rebuilding the closure
		if (Scheduler.IsFlushArmed())
		{
			return;
		}

		Scheduler.ScheduleFlush([this]()
			{
				ApplyPending();
			});
	}

	/** Payload coalesced this frame, applied by the pre-paint flush. */
	TOptional<PayloadType> Pending;

	/** Apply function for every inline, flushed, and release apply. Bound once per drag */
	TFunction<void(const PayloadType&)> ApplyFunction;

	/** Inline-first gate and pre-paint flush timer. */
	FDragUpdateFlushScheduler Scheduler;

	/** True while the apply function runs, so a re-entrant submit applies inline. */
	bool bApplying = false;

	/** True once an apply was granted or run since the last reset. */
	bool bHasApplied = false;
};

} // namespace UE::Sequencer
