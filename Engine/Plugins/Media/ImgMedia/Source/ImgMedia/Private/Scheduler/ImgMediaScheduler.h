// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Delegates/IDelegateInstance.h"
#include "HAL/CriticalSection.h"
#include "IImgMediaScheduler.h"
#include "IMediaClockSink.h"
#include "Templates/SharedPointer.h"

class FImgMediaLoader;
class FImgMediaSchedulerThread;
class UImgMediaSettings;


class FImgMediaScheduler
	: public IMediaClockSink
	, protected IImgMediaScheduler
{
public:

	/** Default constructor. */
	FImgMediaScheduler();

	/** Virtual destructor. */
	virtual ~FImgMediaScheduler();

public:

	/**
	 * Initialize the scheduler.
	 *
	 * @see Shutdown
	 */
	void Initialize();

	/**
	 * Register an image sequencer loader.
	 *
	 * @param Loader The loader to register.
	 * @see UnregisterLoader
	 */
	void RegisterLoader(const TSharedRef<FImgMediaLoader, ESPMode::ThreadSafe>& Loader);

	/**
	 * Shut down the scheduler.
	 *
	 * @see Initialize
	 */
	void Shutdown();

	/**
	 * Unregister an image sequence loader.
	 *
	 * @param Loader The loader to unregister.
	 * @see RegisterLoader
	 */
	void UnregisterLoader(const TSharedRef<FImgMediaLoader, ESPMode::ThreadSafe>& Loader);

public:

	//~ IMediaClockSink interface

	virtual void TickInput(FTimespan DeltaTime, FTimespan Timecode) override;

protected:

	/**
	 * Remove the loader with the specified index.
	 *
	 * @param LoaderIndex Index of the loader to remove.
	 */
	void RemoveLoader(int32 LoaderIndex);

protected:

	//~ IImgMediaScheduler interface

	virtual IQueuedWork* GetWorkOrReturnToPool(FImgMediaSchedulerThread* Thread) override;

private:

	/** Collection of all worker threads. */
	TArray<FImgMediaSchedulerThread*> AllThreads;

	/** Threads that are available to perform work. */
	TArray<FImgMediaSchedulerThread*> AvailableThreads;

	/** Critical section for locking access to loader collection. */
	FCriticalSection CriticalSection;

	/** Collection of registered image sequence loaders. */
	TArray<TWeakPtr<FImgMediaLoader, ESPMode::ThreadSafe>> Loaders;

	/** Index of the last loader that provided a work item. */
	int32 LoaderRoundRobin;

	uint32 GetWorkerStackSize();

	/** Number of workers CacheThreads asks for, with 0 resolved to the platform's worker thread count. */
	int32 GetTargetNumWorkers() const;

	void CreateWorker(uint32 StackSize);

#if WITH_EDITOR

	FDelegateHandle UpdateSettingsHandle;
	/**
	 * Updates our settings from ImgMediaAsettings.
	 */
	void UpdateSettings(const UImgMediaSettings* Settings);

	/**
	 * Workers retired because CacheThreads was lowered, waiting to be deleted. A worker retires
	 * itself from its own thread, which cannot delete it: the destructor waits for that thread to
	 * exit, so the worker would block on itself forever.
	 */
	TArray<FImgMediaSchedulerThread*> RetiredThreads;

	/** Deletes RetiredThreads. Must not be called from a worker thread. */
	void DeleteRetiredThreads();

#endif
};
