// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "GenericPlatform/GenericPlatformInputEvent.h"
#include "HAL/CriticalSection.h"
#include "Templates/SharedPointer.h"

class FAsyncInputConsumer;
class GenericApplication;
class IInputDevice;

/**
 * Central registry and pump for the multi-threaded input system.
 *
 * Owns the list of registered FAsyncInputConsumer consumers. When the proxy
 * FMultiThreadedInputMessageHandler intercepts an input call from a device, it builds an
 * FGenericPlatformInputEvent and asks the pump to fan it to every live consumer's queue.
 *
 * Also exposes PollAllDevices() — ticks (Tick / SendControllerEvents) every
 * IInputDeviceModule plugin owned by the registered application. Honors
 * EInputDeviceThreadAffinity: GameThreadOnly devices are polled only when PollAllDevices()
 * is called from the game thread; InputThreadSafe devices are polled from any thread.
 *
 * The pump holds a weak reference to the platform application (set via SetApplication) so
 * it can reach the device list without taking a dependency on Slate or relying on a global.
 */
class FGenericPlatformInputPump
{
public:
	/** Singleton accessor. The pump is constructed on first call and outlives the engine. */
	APPLICATIONCORE_API static FGenericPlatformInputPump& Get();

	/**
	 * Publish the platform application whose input devices PollAllDevices() should tick.
	 * Stored as a weak reference, so the application's owner (Slate) keeps controlling its
	 * lifetime. Called whenever the platform application is established or swapped.
	 */
	APPLICATIONCORE_API void SetApplication(const TSharedPtr<GenericApplication>& InApplication);

	/** Returns the currently-published platform application, or null if none/expired. */
	APPLICATIONCORE_API TSharedPtr<GenericApplication> GetApplication() const;

	/**
	 * Register a consumer for input events on a given channel. The consumer receives ONLY events
	 * whose EInputEventChannel matches (events are routed, not broadcast-and-filtered). Holds a weak
	 * reference; consumer owns lifetime.
	 */
	APPLICATIONCORE_API void RegisterConsumer(const TSharedRef<FAsyncInputConsumer>& InConsumer, EInputEventChannel InChannel);

	/** Unregister a consumer (from whichever channel it was registered on). Safe to call from any thread. */
	APPLICATIONCORE_API void UnregisterConsumer(const TSharedRef<FAsyncInputConsumer>& InConsumer);

	/**
	 * The channel that EnqueueToAllConsumers() will stamp/route events under right now, for the
	 * calling thread. The proxy reads this when constructing an FGenericPlatformInputEvent so the
	 * producer's lane is authoritative and single-sourced.
	 *
	 * Thread-local: the input thread can be inside a Game scope around SendControllerEvents() on its
	 * own thread while the game thread is simultaneously in the default Platform scope. A shared
	 * value would race; per-thread does not. Defaults to Platform (so Win32-pump KBM, which runs in
	 * no explicit scope, is correctly Platform-lane).
	 */
	APPLICATIONCORE_API static EInputEventChannel GetCurrentChannel();

	/**
	 * RAII scope that sets the current producer channel for the calling thread, restoring the prior
	 * value on destruction. PollAllDevices wraps each device phase in one of these; any producer that
	 * wants its events routed to a specific channel does the same.
	 */
	struct FScopedInputChannel
	{
		APPLICATIONCORE_API explicit FScopedInputChannel(EInputEventChannel InChannel);
		APPLICATIONCORE_API ~FScopedInputChannel();

		FScopedInputChannel(const FScopedInputChannel&) = delete;
		FScopedInputChannel& operator=(const FScopedInputChannel&) = delete;

	private:
		EInputEventChannel PreviousChannel;
	};

	/**
	 * Tick (Tick / SendControllerEvents) every IInputDevice owned by the registered
	 * application that is allowed to run on the calling thread. Devices push events back
	 * into FMultiThreadedInputMessageHandler, which calls EnqueueToAllConsumers() on this pump.
	 *
	 * GameThreadOnly devices are polled only when this is called from the game thread;
	 * InputThreadSafe devices are polled from any thread. No-ops if no application has been
	 * published via SetApplication.
	 */
	APPLICATIONCORE_API void PollAllDevices();

	/**
	 * Fan a single input event into every live registered consumer's queue. Drops
	 * expired weak-pointer slots opportunistically. Called by FMultiThreadedInputMessageHandler
	 * once per intercepted input call.
	 */
	APPLICATIONCORE_API void EnqueueToAllConsumers(const FGenericPlatformInputEvent& InEvent);
	
	FGenericPlatformInputPump() = default;
	~FGenericPlatformInputPump() = default;

private:
	/**
	 * Compute the DeltaTime (in seconds) for this device's tick from its stored last-tick timestamp.
	 * The first time a device is seen it is recorded and 0.0 returned, so the first Tick sees a zero
	 * delta rather than a bogus huge interval; thereafter the delta since the previous tick is
	 * returned and the stored timestamp advanced to NowCycles. The read-and-update is atomic under
	 * DeviceTickStateLock. Called only by PollAllDevices.
	 */
	double ComputeDeviceDelta(IInputDevice* Device, uint64 NowCycles);

	// The platform application whose devices PollAllDevices() ticks. Weak so we never
	// extend its lifetime; Slate owns the strong ref. Read on the game thread and the
	// input thread, written on the game thread when the application is set/swapped.
	// mutable so the const GetApplication() accessor can lock.
	mutable FCriticalSection                ApplicationLock;
	TWeakPtr<GenericApplication>            WeakApplication;

	// Registered consumers, paired with the channel each was registered on. Held as weak refs so
	// consumers can be destroyed from any thread without coordinating with the pump. EnqueueToAllConsumers
	// routes an event only to consumers whose channel matches the event's channel.
	struct FRegisteredConsumer
	{
		TWeakPtr<FAsyncInputConsumer> Consumer;
		EInputEventChannel            Channel;
	};
	FCriticalSection                  ConsumersLock;
	TArray<FRegisteredConsumer>       Consumers;

	// Per-device last-tick cycle counter, in FPlatformTime::Cycles64() units. Used to
	// compute correct per-device delta times when the game thread and the input thread
	// poll devices in the same frame from different threads.
	FCriticalSection                        DeviceTickStateLock;
	TMap<IInputDevice*, uint64>             DeviceLastTickCycles;
};
