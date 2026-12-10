// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Timespan.h"
#include "Templates/SharedPointer.h"

class IMediaClock;


/**
 * The owner's side of a media clock: sets its time code and ticks its sinks. Sinks only see IMediaClock, so they can't
 * tick the clock that ticks them. Created with UE::Media::CreateClock().
 *
 * Tick the stages in the order IMediaClockSink documents (Input, Fetch, Render, Output), all from one thread.
 */
class IMediaClockDriver
{
public:

	/**
	 * Get the clock, to give to whatever should run on it, such as UMediaPlayer::SetMediaClock.
	 *
	 * @return The clock.
	 */
	virtual TSharedRef<IMediaClock, ESPMode::ThreadSafe> GetClock() = 0;

	/**
	 * Set the clock's time code. The following ticks give sinks the difference from the previous time code as their
	 * delta time.
	 *
	 * @param NewTimecode The new time code.
	 * @param bNewTimecodeLocked Whether media objects should lock to the time code.
	 */
	virtual void UpdateTimecode(FTimespan NewTimecode, bool bNewTimecodeLocked) = 0;

	/** Tick the clock's sinks in the Input stage. */
	virtual void TickInput() = 0;

	/** Tick the clock's sinks in the Fetch stage. */
	virtual void TickFetch() = 0;

	/** Tick the clock's sinks in the Render stage. */
	virtual void TickRender() = 0;

	/** Tick the clock's sinks in the Output stage. */
	virtual void TickOutput() = 0;

public:

	/** Virtual destructor. */
	virtual ~IMediaClockDriver() = default;
};


namespace UE::Media
{
	/**
	 * Create a media clock independent of the Media module's global one. Only its driver ticks it; the clock lives as
	 * long as a reference to it or to its driver, a player's included.
	 *
	 * @return A driver for the new clock.
	 * @see GetGlobalClock, UMediaPlayer::SetMediaClock
	 */
	MEDIA_API TSharedRef<IMediaClockDriver, ESPMode::ThreadSafe> CreateClock();
}
