// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Misc/Timespan.h"
#include "Templates/SharedPointer.h"

#include "IMediaClock.h"
#include "IMediaClockDriver.h"

class IMediaClockSink;


/**
 * Implements the media clock.
 *
 * A clock is both the sink-facing IMediaClock that sinks register on and the
 * owner-facing IMediaClockDriver that advances it. Handing out only one of the two
 * views is what keeps a sink from ticking the clock that ticks it.
 *
 * Instances must be owned by a shared pointer - see UE::Media::CreateClock.
 */
class FMediaClock
	: public IMediaClock
	, public IMediaClockDriver
	, public TSharedFromThis<FMediaClock, ESPMode::ThreadSafe>
{
public:

	/** Default constructor. */
	FMediaClock();

public:

	//~ IMediaClockDriver interface

	virtual TSharedRef<IMediaClock, ESPMode::ThreadSafe> GetClock() override;
	virtual void UpdateTimecode(FTimespan NewTimecode, bool bNewTimecodeLocked) override;
	virtual void TickInput() override;
	virtual void TickFetch() override;
	virtual void TickRender() override;
	virtual void TickOutput() override;

public:

	//~ IMediaClock interface

	virtual void AddSink(const TSharedRef<IMediaClockSink, ESPMode::ThreadSafe>& Sink) override;
	virtual FTimespan GetTimecode() const override;
	virtual bool IsTimecodeLocked() const override;
	virtual void RemoveSink(const TSharedRef<IMediaClockSink, ESPMode::ThreadSafe>& Sink) override;

private:

	/** The current delta time. */
	FTimespan DeltaTime;

	/** Whether media objects should lock to the media clock's time code. */
	bool Locked;

	/** Registered clock sinks. */
	TArray<TWeakPtr<IMediaClockSink, ESPMode::ThreadSafe>> Sinks;

	/** Sinks that need to be added. */
	TArray<TWeakPtr<IMediaClockSink, ESPMode::ThreadSafe>> SinksToAdd;

	/** Sinks that need to be removed. */
	TArray<TWeakPtr<IMediaClockSink, ESPMode::ThreadSafe>> SinksToRemove;

	/** Critical section for synchronizing access to sink. */
	mutable FCriticalSection SinkCriticalSection;

	/** The current time code. */
	FTimespan Timecode;

	/** Whether the time code is locked to an external clock. */
	bool TimecodeLocked = false;

	/**
	 * Updates the Sink array to reflect what has been added and removed since the last call to UpdateSinkArray.
	 */
	void UpdateSinkArray();
	
};
