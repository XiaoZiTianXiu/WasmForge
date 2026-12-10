// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "HAL/CriticalSection.h"
#include "HAL/Runnable.h"
#include "Templates/Atomic.h"
#include "Templates/SharedPointer.h"

#include "IMediaTicker.h"

class FEvent;
class IMediaTickable;


/**
 * High frequency ticker thread.
 */
class FMediaTicker
	: public FRunnable
	, public IMediaTicker
{
public:

	/** Default constructor. */
	FMediaTicker();

	/** Virtual destructor. */
	virtual ~FMediaTicker();

public:

	//~ FRunnable interface

	virtual bool Init() override;
	virtual uint32 Run() override;
	virtual void Stop() override;
	virtual void Exit() override;

public:

	//~ IMediaTicker interface

	virtual void AddTickable(const TSharedRef<IMediaTickable, ESPMode::ThreadSafe>& Tickable) override;
	virtual void RemoveTickable(const TSharedRef<IMediaTickable, ESPMode::ThreadSafe>& Tickable) override;

#if PLATFORM_WASM
	/** UE 5.9: the web runs no ticker thread; the media module ticks the tickables on the game thread instead */
	void TickOnGameThread() { TickTickables(); }
#endif

protected:

	/** Tick all tickables. */
	void TickTickables();

private:

	/** Critical section for synchronizing access to high-frequency clock sinks. */
	FCriticalSection CriticalSection;

	/** Holds a flag indicating that the thread is stopping. */
	TAtomic<bool> Stopping;

	/** Collection of tickable objects. */
	TArray<TWeakPtr<IMediaTickable, ESPMode::ThreadSafe>> Tickables;

	/** Variable to avoid rellocating the Tickables array repeatedly. */
	TArray<TWeakPtr<IMediaTickable, ESPMode::ThreadSafe>> TickablesCopy;

	/** Holds an event signaling the thread to wake up. */
	FEvent* WakeupEvent;
};