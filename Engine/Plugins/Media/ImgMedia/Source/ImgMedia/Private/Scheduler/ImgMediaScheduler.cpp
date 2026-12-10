// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ImgMediaScheduler.h"

#include "GenericPlatform/GenericPlatformAffinity.h"
#include "HAL/PlatformProcess.h"
#include "Misc/ScopeLock.h"
#include "UObject/Class.h"
#include "UObject/UObjectGlobals.h"

#include "Loader/ImgMediaLoader.h"
#include "Scheduler/ImgMediaSchedulerThread.h"
#include "ImgMediaSettings.h"


/** Minimum stack size for worker threads. */
#define IMGMEDIA_SCHEDULERTHREAD_MIN_STACK_SIZE 128 * 1024


/* FImgMediaLoaderScheduler structors
 *****************************************************************************/

FImgMediaScheduler::FImgMediaScheduler()
	: LoaderRoundRobin(INDEX_NONE)
{ }


FImgMediaScheduler::~FImgMediaScheduler()
{
	Shutdown();
}


/* FImgMediaLoaderScheduler interface
 *****************************************************************************/

void FImgMediaScheduler::Initialize()
{
	if (AllThreads.Num() > 0)
	{
		return; // already initialized
	}

	int32 NumWorkers = GetTargetNumWorkers();
	uint32 StackSize = GetWorkerStackSize();

	// create worker threads
	FScopeLock Lock(&CriticalSection);

	while (NumWorkers-- > 0)
	{
		CreateWorker(StackSize);
	}

#if WITH_EDITOR
	UpdateSettingsHandle = UImgMediaSettings::OnSettingsChanged().AddRaw(this, &FImgMediaScheduler::UpdateSettings);
#endif
}


uint32 FImgMediaScheduler::GetWorkerStackSize()
{
	uint32 StackSize = GetDefault<UImgMediaSettings>()->CacheThreadStackSizeKB;

	if (StackSize < IMGMEDIA_SCHEDULERTHREAD_MIN_STACK_SIZE)
	{
		StackSize = IMGMEDIA_SCHEDULERTHREAD_MIN_STACK_SIZE;
	}

	return StackSize;
}


int32 FImgMediaScheduler::GetTargetNumWorkers() const
{
	const int32 NumWorkers = GetDefault<UImgMediaSettings>()->CacheThreads;

	return (NumWorkers > 0) ? NumWorkers : FPlatformMisc::NumberOfWorkerThreadsToSpawn();
}


void FImgMediaScheduler::CreateWorker(uint32 StackSize)
{
	FImgMediaSchedulerThread* Thread = new FImgMediaSchedulerThread(*this, StackSize, TPri_Normal);
	AvailableThreads.Add(Thread);
	AllThreads.Add(Thread);
}


void FImgMediaScheduler::RegisterLoader(const TSharedRef<FImgMediaLoader, ESPMode::ThreadSafe>& Loader)
{
	FScopeLock Lock(&CriticalSection);
	Loaders.Add(Loader);
}


void FImgMediaScheduler::Shutdown()
{
	TArray<FImgMediaSchedulerThread*> ThreadsToDelete;
	{
		FScopeLock Lock(&CriticalSection);

#if WITH_EDITOR
		UImgMediaSettings::OnSettingsChanged().Remove(UpdateSettingsHandle);
#endif

		for (FImgMediaSchedulerThread* Thread : AllThreads)
		{
			Thread->RequestStop();
		}

		ThreadsToDelete = MoveTemp(AllThreads);
		AvailableThreads.Empty();

#if WITH_EDITOR
		ThreadsToDelete.Append(RetiredThreads);
		RetiredThreads.Empty();
#endif

		LoaderRoundRobin = INDEX_NONE;
	}

	// Outside the lock: each destructor waits for its worker to finish the job it is on, and the worker
	// then needs the lock once more in GetWorkOrReturnToPool to see that it has been stopped.
	for (FImgMediaSchedulerThread* Thread : ThreadsToDelete)
	{
		delete Thread;
	}
}


void FImgMediaScheduler::UnregisterLoader(const TSharedRef<FImgMediaLoader, ESPMode::ThreadSafe>& Loader)
{
	FScopeLock Lock(&CriticalSection);

	const int32 LoaderIndex = Loaders.Find(Loader);
	RemoveLoader(LoaderIndex);
}


void FImgMediaScheduler::RemoveLoader(int32 LoaderIndex)
{
	if (Loaders.IsValidIndex(LoaderIndex))
	{
		Loaders.RemoveAt(LoaderIndex);

		if (LoaderIndex <= LoaderRoundRobin)
		{
			--LoaderRoundRobin;
			check(LoaderRoundRobin >= INDEX_NONE);
		}
	}
}


/* IMediaClockSink interface
* 
* Note that this is ticked both from its own registration as clock sink with MFW,
* but also explicitly at the end of any ImgMediaPlayer tick. The latter is done to
* ensure we schedule jobs also when waiting for blocked playback to resolve.
 *****************************************************************************/

void FImgMediaScheduler::TickInput(FTimespan DeltaTime, FTimespan Timecode)
{
#if WITH_EDITOR
	DeleteRetiredThreads();
#endif

	FScopeLock Lock(&CriticalSection);

	while (AvailableThreads.Num() > 0)
	{
		IQueuedWork* Work = GetWorkOrReturnToPool(nullptr);

		if (Work == nullptr)
		{
			break;
		}

		FImgMediaSchedulerThread* Thread = AvailableThreads.Pop();
		check(Thread != nullptr);

		Thread->QueueWork(Work);
	}
}


/* IImgMediaScheduler interface
 *****************************************************************************/

IQueuedWork* FImgMediaScheduler::GetWorkOrReturnToPool(FImgMediaSchedulerThread* Thread)
{
	{
		FScopeLock Lock(&CriticalSection);

		// A stopping worker gets no more work and must not re-enter the pool: it is about to exit and
		// be deleted, either because it was retired or because the scheduler is shutting down. Checked
		// under the lock because Shutdown() stops workers and empties the pool under that same lock.
		if ((Thread != nullptr) && Thread->IsStopping())
		{
			return nullptr;
		}

		if ((Thread == nullptr) || FPlatformProcess::SupportsMultithreading())
		{
			const int32 NumLoaders = Loaders.Num();

			if (NumLoaders > 0)
			{
				int32 CheckedLoaders = 0;

				while (CheckedLoaders++ < NumLoaders)
				{
					LoaderRoundRobin = (LoaderRoundRobin + 1) % Loaders.Num();

					TSharedPtr<FImgMediaLoader, ESPMode::ThreadSafe> Loader = Loaders[LoaderRoundRobin].Pin();

					if (Loader.IsValid())
					{
						IQueuedWork* Work = Loader->GetWork();

						if (Work != nullptr)
						{
							return Work;
						}
					}
					else
					{
						RemoveLoader(LoaderRoundRobin);
					}
				}
			}
		}

		if (Thread != nullptr)
		{
#if WITH_EDITOR
			// If there are too many workers then retire this one. It cannot be deleted here: this
			// runs on the worker's own thread, and the destructor waits for that thread to exit.
			if (GetTargetNumWorkers() < AllThreads.Num())
			{
				AllThreads.Remove(Thread);
				Thread->RequestStop();
				RetiredThreads.Add(Thread);
			}
			else
			{
				AvailableThreads.Add(Thread);
			}
#else
			AvailableThreads.Add(Thread);
#endif
		}
	}

	return nullptr;
}


#if WITH_EDITOR

void FImgMediaScheduler::UpdateSettings(const UImgMediaSettings* Settings)
{
	FScopeLock Lock(&CriticalSection);

	// Create more workers if needed. Surplus workers retire themselves, see GetWorkOrReturnToPool.
	const int32 NumWorkers = GetTargetNumWorkers();
	uint32 StackSize = GetWorkerStackSize();
	while (NumWorkers > AllThreads.Num())
	{
		CreateWorker(StackSize);
	}
}


void FImgMediaScheduler::DeleteRetiredThreads()
{
	TArray<FImgMediaSchedulerThread*> ThreadsToDelete;
	{
		FScopeLock Lock(&CriticalSection);
		ThreadsToDelete = MoveTemp(RetiredThreads);
	}

	// Outside the lock: each destructor waits for its thread to exit, which it does straight after
	// the GetWorkOrReturnToPool call that retired it, without needing the lock again.
	for (FImgMediaSchedulerThread* Thread : ThreadsToDelete)
	{
		delete Thread;
	}
}

#endif
