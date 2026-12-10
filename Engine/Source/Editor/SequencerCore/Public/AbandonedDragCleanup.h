// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/TimerHandle.h"
#include "Templates/Function.h"

#define UE_API SEQUENCERCORE_API

namespace UE::Sequencer
{

/**
 * Next-tick cleanup for drag state abandoned by mouse capture loss or focus loss.
 *
 * Both events can fire from within the owner's own mouse handlers, which still use the drag
 * state, so the cleanup runs deferred on the next editor tick. The pending cleanup is cancelled
 * when the owner is destroyed and skipped when BeginDrag() was called after it was scheduled,
 * so it can never run on a freed owner or tear down a newer interaction's state.
 *
 * Hold by value next to the drag state. Call BeginDrag() when a new interaction takes ownership
 * of that state (typically mouse down). Call Schedule() from capture-loss and focus-loss
 * handlers. Scheduling replaces any pending cleanup.
 */
class FAbandonedDragCleanup
{
public:
	FAbandonedDragCleanup() = default;
	UE_API ~FAbandonedDragCleanup();

	/** Non-copyable. Copies would share Handle, letting one instance cancel another's pending cleanup. */
	FAbandonedDragCleanup(const FAbandonedDragCleanup&) = delete;
	FAbandonedDragCleanup& operator=(const FAbandonedDragCleanup&) = delete;

	/** Makes any pending cleanup skip its callback. Call when a new interaction takes ownership of the drag state. */
	UE_API void BeginDrag();

	/** Schedules InCleanup for the next editor tick, replacing any pending cleanup */
	UE_API void Schedule(TFunction<void()> InCleanup);

	/** Cancels any pending cleanup */
	UE_API void Cancel();

	/** @return True while a scheduled cleanup has not run yet, marking the owner's drag state abandoned */
	UE_API bool HasPendingCleanup() const;

	/** @return True while a mouse button is held, so a focus loss belongs to a live interaction. A
	 * genuine abandon releases or steals the capture and arrives through OnMouseCaptureLost instead. */
	UE_API static bool IsMouseButtonHeld();

private:
	/** Pending cleanup, cancelled at destruction because the scheduled lambda captures this raw */
	FTimerHandle Handle;

	/** Incremented per interaction so a pending cleanup cannot tear down a newer interaction's state */
	uint64 Serial = 0;
};

} // namespace UE::Sequencer

#undef UE_API
