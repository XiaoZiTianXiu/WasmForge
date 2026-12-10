// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Queue.h"
#include "GenericPlatform/GenericPlatformInputEvent.h"

#include <atomic>

/**
 * Base class for any subsystem that wants to receive input events on its own thread.
 *
 * Threading:
 *   - EnqueueEvent will be called from either the game thread or the input thread.
 *   - ProcessQueuedEvents should be called from whatever thread you wish to consume these events on.
 */
class FAsyncInputConsumer
{
public:
	APPLICATIONCORE_API FAsyncInputConsumer();
	APPLICATIONCORE_API virtual ~FAsyncInputConsumer();

	/**
	 * Drain every queued event for this consumer, dispatching each via HandleInputEvent in
	 * FIFO order. Does not poll input devices — fresh input arrives via the pump's fan-out.
	 * Must be called from the single consumer thread this consumer is bound to.
	 *
	 * If bCoalesceAnalogAxisInput is set, controller analog-axis samples (gamepad sticks /
	 * triggers) are collapsed to the latest value per (axis, device) for this drain — see that
	 * flag for why. All other events still dispatch, in order.
	 */
	APPLICATIONCORE_API void ProcessQueuedEvents();

	/**
	 * Drain every queued event WITHOUT dispatching any of them, discarding the backlog. Must be called
	 * from the same single consumer thread as ProcessQueuedEvents.
	 */
	APPLICATIONCORE_API void DiscardQueuedEvents();

	/** Called by FMultiThreadedInputMessageHandler when fanning an event. Thread-safe. */
	APPLICATIONCORE_API void EnqueueEvent(FGenericPlatformInputEvent&& InEvent);

	/**
	 * Default visits the variant payload and dispatches to one of the per-event hooks
	 * below. Override to handle the wrapper directly (for consumers that want to keep
	 * the timestamp + variant together).
	 */
	APPLICATIONCORE_API virtual void HandleInputEvent(const FGenericPlatformInputEvent& InEvent);

	// -- Per-event hooks. Defaults are no-ops; override the ones you care about. --

	virtual void OnKeyChar              (uint64 EventTimestamp, const FInputEventKeyChar&            Event) {}
	virtual void OnKeyDown              (uint64 EventTimestamp, const FInputEventKeyDown&            Event) {}
	virtual void OnKeyUp                (uint64 EventTimestamp, const FInputEventKeyUp&              Event) {}
	virtual void OnMouseDown            (uint64 EventTimestamp, const FInputEventMouseDown&          Event) {}
	virtual void OnMouseUp              (uint64 EventTimestamp, const FInputEventMouseUp&            Event) {}
	virtual void OnMouseDoubleClick     (uint64 EventTimestamp, const FInputEventMouseDoubleClick&   Event) {}
	virtual void OnMouseWheel           (uint64 EventTimestamp, const FInputEventMouseWheel&         Event) {}
	virtual void OnMouseMove            (uint64 EventTimestamp, const FInputEventMouseMove&          Event) {}
	virtual void OnRawMouseMove         (uint64 EventTimestamp, const FInputEventRawMouseMove&       Event) {}
	virtual void OnCursorSet            (uint64 EventTimestamp, const FInputEventCursorSet&          Event) {}
	virtual void OnControllerAnalog     (uint64 EventTimestamp, const FInputEventControllerAnalog&   Event) {}
	virtual void OnControllerButton     (uint64 EventTimestamp, const FInputEventControllerButton&   Event) {}
	virtual void OnBeginGesture         (uint64 EventTimestamp, const FInputEventBeginGesture&       Event) {}
	virtual void OnEndGesture           (uint64 EventTimestamp, const FInputEventEndGesture&         Event) {}
	virtual void OnTouchGesture         (uint64 EventTimestamp, const FInputEventTouchGesture&       Event) {}
	virtual void OnNativeGesture        (uint64 EventTimestamp, const FInputEventNativeGesture&      Event) {}
	virtual void OnTouch                (uint64 EventTimestamp, const FInputEventTouch&              Event) {}
	virtual void OnMotion               (uint64 EventTimestamp, const FInputEventMotion&             Event) {}

protected:
	
	/**
	 * Return a human-readable name for this consumer for use with debug logs, traces, etc 
	 */
	APPLICATIONCORE_API virtual const TCHAR* GetConsumerName() const;

	/**
	 * When true, ProcessQueuedEvents coalesces controller analog-axis samples: for each
	 * (axis key, device) it dispatches only the LAST FInputEventControllerAnalog drained this
	 * call and drops the earlier ones. Everything else (buttons, mouse, touch, …) still dispatches
	 * in order.
	 *
	 * Why: an absolute analog axis reports a POSITION in [-1,1], not a delta. UPlayerInput sums the
	 * per-frame samples into RawValue (PlayerInput.cpp ProcessInputStack), which assumes one sample
	 * per frame. When the input thread oversamples (e.g. 120 Hz feeding a 30 fps consumer), replaying
	 * every sample inflates the value past 1.0 — sticks feel ~Nx too strong / sensitive. Keeping only
	 * the latest sample restores the single-sample-per-frame contract and is the freshest reading at
	 * consume time, so there is no behavioral loss for the common per-frame consumer.
	 *
	 * Default false (deliver every sample). Subclasses bound to a per-frame consumer — notably
	 * FGameThreadInputEventConsumer — set this true in their constructor. A consumer that genuinely
	 * wants every raw sample (gesture/path recognition, telemetry) should leave it false.
	 */
	bool bCoalesceAnalogAxisInput = false;

private:
	// Claim/verify the single drain thread for this consumer (shared by ProcessQueuedEvents and
	// DiscardQueuedEvents). See the implementation for why concurrent drain is UB.
	void ClaimConsumerThread();

	TQueue<FGenericPlatformInputEvent, EQueueMode::Mpsc> EventQueue;

	// First call to ProcessQueuedEvents CASes our thread id in. Subsequent calls check
	// against it — catching accidental multi-thread drain (which TQueue<...,Mpsc> cannot
	// handle: concurrent Dequeue from two threads is undefined behavior). 0 = "not yet claimed".
	std::atomic<uint32> ConsumerThreadId { 0 };

	// Scratch buffers reused by the ProcessQueuedEvents coalescing path so it allocates nothing in
	// steady state. Only ever touched on the single consumer thread (enforced by ConsumerThreadId),
	// so they need no synchronization; Reset() each drain to keep capacity. Unused (and empty) when
	// bCoalesceAnalogAxisInput is false.
	TArray<FGenericPlatformInputEvent>           CoalesceScratchEvents;
	TMap<TTuple<FName, FInputDeviceId>, int32> CoalesceLastAnalogIndex;
};
