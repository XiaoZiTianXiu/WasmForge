// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GenericPlatform/AsyncInputConsumer.h"

#include "Containers/Map.h"
#include "HAL/PlatformTLS.h"
#include "Misc/TVariant.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

FAsyncInputConsumer::FAsyncInputConsumer() = default;
FAsyncInputConsumer::~FAsyncInputConsumer() = default;

const TCHAR* FAsyncInputConsumer::GetConsumerName() const
{
	return TEXT("FAsyncInputConsumer");
}

void FAsyncInputConsumer::ClaimConsumerThread()
{
	// Enforce the MPSC consumer-thread invariant: only one thread may drain a given
	// handler. The first drain claims this thread; subsequent calls assert
	// they're on the same one. Without this guard, a future caller routing the drain
	// through a TaskGraph or a different worker thread would silently corrupt the queue
	// head (concurrent Dequeue from two threads on TQueue<...,Mpsc> is UB).
	const uint32 ThisThread = FPlatformTLS::GetCurrentThreadId();
	uint32 Expected = 0;
	if (!ConsumerThreadId.compare_exchange_strong(Expected, ThisThread, std::memory_order_acq_rel))
	{
		checkf(Expected == ThisThread,
			TEXT("FAsyncInputConsumer drained from thread %u after first being claimed by thread %u. ")
			TEXT("Each handler must be drained from exactly one thread."),
			ThisThread, Expected);
	}
}

void FAsyncInputConsumer::DiscardQueuedEvents()
{
	TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(*FString::Printf(TEXT("%s::DiscardQueuedEvents"), GetConsumerName()));

	ClaimConsumerThread();

	// Empty the queue without dispatching. Each dequeued event is destroyed here (releasing any window
	// TSharedPtrs it holds) on this consumer's thread.
	FGenericPlatformInputEvent Event;
	while (EventQueue.Dequeue(Event))
	{
	}
}

void FAsyncInputConsumer::ProcessQueuedEvents()
{
	TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(*FString::Printf(TEXT("%s::ProcessQueuedEvents"), GetConsumerName()));

	ClaimConsumerThread();

	// Producers (the game thread's device poll and the dedicated input thread) push events here
	// via the proxy's fan-out; this handler is a pure consumer and never polls devices itself.
	if (!bCoalesceAnalogAxisInput)
	{
		// Fast path: dispatch everything accumulated since the last call, in FIFO order.
		FGenericPlatformInputEvent Event;
		while (EventQueue.Dequeue(Event))
		{
			HandleInputEvent(Event);
		}
		return;
	}

	// Coalescing path: collapse oversampled controller analog-axis values to the latest sample per
	// (axis, device). See bCoalesceAnalogAxisInput for the rationale (absolute axes are positions,
	// and UPlayerInput sums per-frame samples). Everything else dispatches in original order.
	//
	// INVARIANT: every FInputEventControllerAnalog payload is an ABSOLUTE-position axis (gamepad
	// stick / trigger), so keeping only the freshest reading is correct. Coalescing-to-latest would
	// be WRONG for a delta/relative-encoded axis (where the per-frame sum is the intended value) —
	// such an axis must not be routed through this payload, or must opt out of coalescing.
	//
	// Scratch buffers are members reused across drains (single-consumer-thread, so no locking) to
	// avoid per-frame heap allocation on the game thread. Reset() keeps their capacity.
	TArray<FGenericPlatformInputEvent>& Events = CoalesceScratchEvents;
	Events.Reset();
	{
		FGenericPlatformInputEvent Event;
		while (EventQueue.Dequeue(Event))
		{
			Events.Add(MoveTemp(Event));
		}
	}

	// Record the index of the LAST analog sample for each (axis key, device). PlatformUser is
	// intentionally not part of the key — FInputDeviceId already uniquely identifies the source
	// device, and each dispatched event still carries its own (device, user) payload.
	TMap<TTuple<FName, FInputDeviceId>, int32>& LastAnalogIndex = CoalesceLastAnalogIndex;
	LastAnalogIndex.Reset();
	for (int32 Index = 0; Index < Events.Num(); ++Index)
	{
		if (Events[Index].Payload.IsType<FInputEventControllerAnalog>())
		{
			const FInputEventControllerAnalog& Analog = Events[Index].Payload.Get<FInputEventControllerAnalog>();
			LastAnalogIndex.Add(MakeTuple(Analog.KeyName, Analog.InputDevice), Index);
		}
	}

	// Dispatch in order, skipping any analog sample that a later sample for the same axis supersedes.
	for (int32 Index = 0; Index < Events.Num(); ++Index)
	{
		if (Events[Index].Payload.IsType<FInputEventControllerAnalog>())
		{
			const FInputEventControllerAnalog& Analog = Events[Index].Payload.Get<FInputEventControllerAnalog>();
			const int32* LastIndex = LastAnalogIndex.Find(MakeTuple(Analog.KeyName, Analog.InputDevice));
			if (LastIndex && *LastIndex != Index)
			{
				continue; // superseded by a later sample this drain
			}
		}
		HandleInputEvent(Events[Index]);
	}

	// Drop the dispatched events now (releasing any window TSharedPtrs they hold) rather than
	// keeping them alive until the next drain; capacity is retained for reuse.
	Events.Reset();
}

void FAsyncInputConsumer::EnqueueEvent(FGenericPlatformInputEvent&& InEvent)
{
	EventQueue.Enqueue(MoveTemp(InEvent));
}

void FAsyncInputConsumer::HandleInputEvent(const FGenericPlatformInputEvent& InEvent)
{
	const uint64 EventTimestamp = InEvent.EventTimestamp;

	::Visit([this, EventTimestamp](const auto& Payload)
	{
		using T = std::decay_t<decltype(Payload)>;

		if      constexpr (std::is_same_v<T, FInputEventKeyChar>)            { OnKeyChar           (EventTimestamp, Payload); }
		else if constexpr (std::is_same_v<T, FInputEventKeyDown>)            { OnKeyDown           (EventTimestamp, Payload); }
		else if constexpr (std::is_same_v<T, FInputEventKeyUp>)              { OnKeyUp             (EventTimestamp, Payload); }
		else if constexpr (std::is_same_v<T, FInputEventMouseDown>)          { OnMouseDown         (EventTimestamp, Payload); }
		else if constexpr (std::is_same_v<T, FInputEventMouseUp>)            { OnMouseUp           (EventTimestamp, Payload); }
		else if constexpr (std::is_same_v<T, FInputEventMouseDoubleClick>)   { OnMouseDoubleClick  (EventTimestamp, Payload); }
		else if constexpr (std::is_same_v<T, FInputEventMouseWheel>)         { OnMouseWheel        (EventTimestamp, Payload); }
		else if constexpr (std::is_same_v<T, FInputEventMouseMove>)          { OnMouseMove         (EventTimestamp, Payload); }
		else if constexpr (std::is_same_v<T, FInputEventRawMouseMove>)       { OnRawMouseMove      (EventTimestamp, Payload); }
		else if constexpr (std::is_same_v<T, FInputEventCursorSet>)          { OnCursorSet         (EventTimestamp, Payload); }
		else if constexpr (std::is_same_v<T, FInputEventControllerAnalog>)   { OnControllerAnalog  (EventTimestamp, Payload); }
		else if constexpr (std::is_same_v<T, FInputEventControllerButton>)   { OnControllerButton  (EventTimestamp, Payload); }
		else if constexpr (std::is_same_v<T, FInputEventBeginGesture>)       { OnBeginGesture      (EventTimestamp, Payload); }
		else if constexpr (std::is_same_v<T, FInputEventEndGesture>)         { OnEndGesture        (EventTimestamp, Payload); }
		else if constexpr (std::is_same_v<T, FInputEventTouchGesture>)       { OnTouchGesture      (EventTimestamp, Payload); }
		else if constexpr (std::is_same_v<T, FInputEventNativeGesture>)      { OnNativeGesture     (EventTimestamp, Payload); }
		else if constexpr (std::is_same_v<T, FInputEventTouch>)              { OnTouch             (EventTimestamp, Payload); }
		else if constexpr (std::is_same_v<T, FInputEventMotion>)             { OnMotion            (EventTimestamp, Payload); }
		else
		{
			static_assert(sizeof(T) == 0, "FAsyncInputConsumer::HandleInputEvent missing a variant case");
		}
	}, InEvent.Payload);
}
