// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "GenericPlatform/GenericPlatformAffinity.h"
#include "HAL/Runnable.h"
#include "Misc/SingleThreadRunnable.h"
#include "Templates/Atomic.h"

class FEvent;
class FRunnableThread;
class IImgMediaScheduler;
class IQueuedWork;


class FImgMediaSchedulerThread
	: public FRunnable
	, private FSingleThreadRunnable
{
public:

	/**
	 * Create and initialize a new instance.
	 *
	 * @param InOwner The scheduler that owns this thread.
	 */
	FImgMediaSchedulerThread(IImgMediaScheduler& InOwner, uint32 StackSize, EThreadPriority ThreadPriority);

	/** Virtual destructor. */
	virtual ~FImgMediaSchedulerThread();

public:

	/**
	 * Queue the specified work item.
	 *
	 * This method is called by the scheduler on threads that currently do not perform any work.
	 *
	 * @param Work The work item to queue.
	 */
	void QueueWork(IQueuedWork* Work);

	/**
	 * Makes Run() return once its current work item ends, without waiting for it. The scheduler
	 * hands no further work to a stopping thread and does not return it to the pool.
	 *
	 * Unlike the destructor, which waits for the thread to exit, this is safe to call from the
	 * worker's own thread. The object still has to be deleted afterwards, from another thread.
	 */
	void RequestStop();

	/** Whether RequestStop() was called or the thread is being destroyed. */
	bool IsStopping() const;

public:

	//~ FRunnable interface

	virtual FSingleThreadRunnable* GetSingleThreadInterface() override;
	virtual uint32 Run() override;

protected:

	//~ FSingleThreadRunnable interface

	virtual void Tick() override;

private:

	/** The scheduler that owns this thread. */
	IImgMediaScheduler& Owner;

	/** Queued work item to be processed by this thread. */
	IQueuedWork* QueuedWork;

	/** Whether this thread is stopping. */
	TAtomic<bool> Stopping;

	/** The thread object. */
	FRunnableThread* Thread;

	/** Event signaling that work is available. */
	FEvent* WorkEvent;
};