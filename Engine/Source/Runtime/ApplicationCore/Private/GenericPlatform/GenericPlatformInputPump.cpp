// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GenericPlatform/GenericPlatformInputPump.h"

#include "GenericPlatform/AsyncInputConsumer.h"
#include "GenericPlatform/GenericApplication.h"
#include "GenericPlatform/GenericPlatformInputEvent.h"
#include "HAL/InputThread.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "IInputDevice.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

FGenericPlatformInputPump& FGenericPlatformInputPump::Get()
{
	// Meyers singleton: zero-initialized on first call, destroyed at process exit.
	// Thread-safe init since C++11. No explicit lifecycle needed; consumers hold
	// weak refs and the pump compacts expired slots opportunistically.
	static FGenericPlatformInputPump Instance;
	return Instance;
}

void FGenericPlatformInputPump::SetApplication(const TSharedPtr<GenericApplication>& InApplication)
{
	{
		FScopeLock Lock(&ApplicationLock);
		WeakApplication = InApplication;
	}

	// Drop per-device tick state. It is keyed on raw IInputDevice* belonging to the previous
	// application, whose devices may now be destroyed; a new device reallocated at a recycled
	// address would otherwise inherit a stale last-tick timestamp and see a garbage (often huge)
	// DeltaTime on its first poll. Cleared on every (re)assignment — these are rare lifecycle
	// events and the worst case for a device that survives the swap is one zero-delta tick.
	FScopeLock TickLock(&DeviceTickStateLock);
	DeviceLastTickCycles.Empty();
}

TSharedPtr<GenericApplication> FGenericPlatformInputPump::GetApplication() const
{
	FScopeLock Lock(&ApplicationLock);
	return WeakApplication.Pin();
}

void FGenericPlatformInputPump::RegisterConsumer(const TSharedRef<FAsyncInputConsumer>& InConsumer, EInputEventChannel InChannel)
{
	FScopeLock Lock(&ConsumersLock);

	// Idempotent: only add if not already present.
	for (const FRegisteredConsumer& Existing : Consumers)
	{
		if (Existing.Consumer.HasSameObject(&InConsumer.Get()))
		{
			return;
		}
	}
	Consumers.Add(FRegisteredConsumer{ InConsumer, InChannel });
}

void FGenericPlatformInputPump::UnregisterConsumer(const TSharedRef<FAsyncInputConsumer>& InConsumer)
{
	FScopeLock Lock(&ConsumersLock);
	Consumers.RemoveAll([&InConsumer](const FRegisteredConsumer& Slot)
	{
		return !Slot.Consumer.IsValid() || Slot.Consumer.HasSameObject(&InConsumer.Get());
	});
}

// The producer channel for the calling thread. Thread-local so the input thread's Game scope (around
// SendControllerEvents) cannot race the game thread's default Platform scope. Defaults to Platform so
// Win32-pump keyboard/mouse — which run in no explicit scope — are routed to the Platform lane.
static thread_local EInputEventChannel GInputPumpCurrentChannel = EInputEventChannel::Platform;

EInputEventChannel FGenericPlatformInputPump::GetCurrentChannel()
{
	return GInputPumpCurrentChannel;
}

FGenericPlatformInputPump::FScopedInputChannel::FScopedInputChannel(EInputEventChannel InChannel)
	: PreviousChannel(GInputPumpCurrentChannel)
{
	GInputPumpCurrentChannel = InChannel;
}

FGenericPlatformInputPump::FScopedInputChannel::~FScopedInputChannel()
{
	GInputPumpCurrentChannel = PreviousChannel;
}

void FGenericPlatformInputPump::PollAllDevices()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FGenericPlatformInputPump::PollAllDevices);

	TSharedPtr<GenericApplication> App;
	{
		FScopeLock Lock(&ApplicationLock);
		App = WeakApplication.Pin();
	}
	
	if (!App.IsValid())
	{
		return;
	}
	
	const bool   bGameThread          = IsInGameThread();
	const bool   bInputThreadRunning  = FInputThread::IsRunning();
	const uint64 NowCycles            = FPlatformTime::Cycles64();

	App->ForEachInputDevice([this, bGameThread, bInputThreadRunning, NowCycles](const TSharedPtr<IInputDevice>& Device)
	{
		const EInputDeviceThreadAffinity Affinity = Device->GetThreadAffinity();

		bool bAllowedByAffinity = false;
		if (!bGameThread)
		{
			bAllowedByAffinity = (Affinity == EInputDeviceThreadAffinity::InputThreadSafe);
		}
		else if (bInputThreadRunning)
		{
			bAllowedByAffinity = (Affinity == EInputDeviceThreadAffinity::GameThreadOnly);
		}
		else
		{
			bAllowedByAffinity = true;
		}

		// We only want to tick input devices which support the current thread we are on
		if (!bAllowedByAffinity)
		{
			return;
		}

		const double DeltaTime = ComputeDeviceDelta(Device.Get(), NowCycles);

		// These input devices will call into the "OnXXX" functions of the current application message handler.
		// When the input thread is enabled, that will be the multithreaded proxy handler (which routes the
		// resulting events to the consumer registered on the channel scoped here). When the input thread is
		// disabled, it will be the slate app message handler by default and the scope is inert.
		//
		// Tick() and SendPlatformInputEvents() run on the PLATFORM channel: their events must reach Slate
		// regardless of modal-window / focus / debug state (like keyboard/mouse). SendControllerEvents() runs
		// on the GAME channel: gamepad input gated behind the PollGameDeviceState guard.
		{
			FScopedInputChannel ChannelScope(EInputEventChannel::Platform);
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(IInputDevice::Tick);
				Device->Tick(static_cast<float>(DeltaTime));
			}
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(IInputDevice::SendPlatformInputEvents);
				Device->SendPlatformInputEvents();
			}
		}
		{
			FScopedInputChannel ChannelScope(EInputEventChannel::Game);
			TRACE_CPUPROFILER_EVENT_SCOPE(IInputDevice::SendControllerEvents);
			Device->SendControllerEvents();
		}
	});
}


double FGenericPlatformInputPump::ComputeDeviceDelta(IInputDevice* Device, uint64 NowCycles)
{
	if (Device == nullptr)
	{
		return 0.0;
	}

	FScopeLock Lock(&DeviceTickStateLock);
	uint64* StoredPtr = DeviceLastTickCycles.Find(Device);

	if (StoredPtr == nullptr)
	{
		// First time we've seen this device. Record it and report a zero delta so the first Tick
		// doesn't see a bogus huge interval. Presence in the map (not a 0-sentinel) marks "seen":
		// Cycles64() is not guaranteed nonzero on every platform, so a 0 reading must still count.
		DeviceLastTickCycles.Add(Device, NowCycles);
		return 0.0;
	}

	const uint64 PreviousCycles = *StoredPtr;
	*StoredPtr = NowCycles;
	return FPlatformTime::ToSeconds64(NowCycles - PreviousCycles);
}

void FGenericPlatformInputPump::EnqueueToAllConsumers(const FGenericPlatformInputEvent& InEvent)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FGenericPlatformInputPump::EnqueueToAllConsumers);

	// Collect the registered consumers whose channel matches this event, and compact any that may now
	// be invalid. Routing (not broadcast-and-filter): an event reaches only the consumers registered on
	// its own channel.
	TArray<TSharedPtr<FAsyncInputConsumer>, TInlineAllocator<8>> Live;
	{
		FScopeLock Lock(&ConsumersLock);
		Live.Reserve(Consumers.Num());

		bool bAnyExpired = false;
		for (const FRegisteredConsumer& Slot : Consumers)
		{
			TSharedPtr<FAsyncInputConsumer> Pinned = Slot.Consumer.Pin();
			if (!Pinned.IsValid())
			{
				bAnyExpired = true;
				continue;
			}
			if (Slot.Channel == InEvent.Channel)
			{
				Live.Add(MoveTemp(Pinned));
			}
		}

		if (bAnyExpired)
		{
			Consumers.RemoveAllSwap([](const FRegisteredConsumer& Slot)
			{
				return !Slot.Consumer.IsValid();
			});
		}
	}

	for (TSharedPtr<FAsyncInputConsumer>& Consumer : Live)
	{
		// Enqueue the event to all registered consumers
		FGenericPlatformInputEvent EventCopy = InEvent;
		Consumer->EnqueueEvent(MoveTemp(EventCopy));
	}
}
