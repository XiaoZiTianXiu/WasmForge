// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

#include "IMediaClock.h"
#include "IMediaClockSink.h"


namespace UE::Media
{
	/**
	 * Get the Media module's global clock, which the engine loop ticks.
	 *
	 * @return The global clock, or an invalid pointer if the Media module is not loaded.
	 * @see CreateClock
	 */
	MEDIA_API TSharedPtr<IMediaClock, ESPMode::ThreadSafe> GetGlobalClock();
}


/**
 * Registers a sink on a clock for as long as the binding holds it. Both are held weakly: the sink's owner keeps it
 * alive, and a local clock can be destroyed before the sink.
 *
 * Use it from the thread that ticks the clock, with one binding per sink and clock: a clock knows a sink once, so
 * unbinding either of two bindings unregisters it.
 */
class FMediaClockSinkBinding
{
public:

	FMediaClockSinkBinding() = default;

	FMediaClockSinkBinding(const TSharedRef<IMediaClock, ESPMode::ThreadSafe>& InClock, const TSharedRef<IMediaClockSink, ESPMode::ThreadSafe>& InSink)
	{
		Bind(InClock, InSink);
	}

	~FMediaClockSinkBinding()
	{
		Unbind();
	}

	FMediaClockSinkBinding(const FMediaClockSinkBinding&) = delete;
	FMediaClockSinkBinding& operator=(const FMediaClockSinkBinding&) = delete;

	/** Moving transfers the registration; the moved-from binding is left unbound. */
	FMediaClockSinkBinding(FMediaClockSinkBinding&&) = default;

	FMediaClockSinkBinding& operator=(FMediaClockSinkBinding&& Other)
	{
		if (this != &Other)
		{
			Unbind();

			Clock = MoveTemp(Other.Clock);
			Sink = MoveTemp(Other.Sink);
		}

		return *this;
	}

public:

	/** Register InSink on InClock, replacing any registration this binding holds. */
	void Bind(const TSharedRef<IMediaClock, ESPMode::ThreadSafe>& InClock, const TSharedRef<IMediaClockSink, ESPMode::ThreadSafe>& InSink)
	{
		Unbind();

		InClock->AddSink(InSink);

		Clock = InClock;
		Sink = InSink;
	}

	/** Remove the sink from the clock, if both still exist. */
	void Unbind()
	{
		// Either may already be gone: a local clock can die first, and a clock drops sinks that died.
		const TSharedPtr<IMediaClock, ESPMode::ThreadSafe> PinnedClock = Clock.Pin();
		const TSharedPtr<IMediaClockSink, ESPMode::ThreadSafe> PinnedSink = Sink.Pin();
		if (PinnedClock.IsValid() && PinnedSink.IsValid())
		{
			PinnedClock->RemoveSink(PinnedSink.ToSharedRef());
		}

		Sink.Reset();
		Clock.Reset();
	}

	/** Whether the sink is registered on a clock that still exists. */
	bool IsBound() const
	{
		return Sink.IsValid() && Clock.IsValid();
	}

	/** Get the clock, or an invalid pointer if unbound or the clock is gone. */
	TSharedPtr<IMediaClock, ESPMode::ThreadSafe> GetClock() const
	{
		return Clock.Pin();
	}

	/** Get the sink, or an invalid pointer if unbound or the sink is gone. */
	TSharedPtr<IMediaClockSink, ESPMode::ThreadSafe> GetSink() const
	{
		return Sink.Pin();
	}

private:

	TWeakPtr<IMediaClock, ESPMode::ThreadSafe> Clock;

	TWeakPtr<IMediaClockSink, ESPMode::ThreadSafe> Sink;
};
