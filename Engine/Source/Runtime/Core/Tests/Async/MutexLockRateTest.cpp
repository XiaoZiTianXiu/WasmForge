// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_LOW_LEVEL_TESTS

#include "Algo/Accumulate.h"
#include "Algo/Sort.h"
#include "Async/ExternalMutex.h"
#include "Async/Fundamental/Scheduler.h"
#include "Async/IntrusiveMutex.h"
#include "Async/Mutex.h"
#include "Async/ParallelFor.h"
#include "Async/RecursiveMutex.h"
#include "Async/SharedMutex.h"
#include "Async/SharedRecursiveMutex.h"
#include "Async/UniqueLock.h"
#include "Async/WordMutex.h"
#include "HAL/PlatformMutex.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/ScopeExit.h"
#include "Tasks/Task.h"
#include "TestHarness.h"

namespace UE
{

template <typename BodyType>
static double TestConcurrency(const int32 TaskCount, BodyType&& Body)
{
	constexpr int32 MaxTaskCount = 256;
	check(TaskCount <= MaxTaskCount);

	LowLevelTasks::FTask Tasks[MaxTaskCount];
	std::atomic<int32> StartCount = TaskCount;
	std::atomic<int32> EndCount = TaskCount;

	const auto TaskBody = [&Body, &StartCount, &EndCount](int32 TaskIndex)
	{
		StartCount.fetch_sub(1, std::memory_order_relaxed);
		while (StartCount.load(std::memory_order_relaxed) > 0)
		{
		}
		Invoke(Body, TaskIndex);
		EndCount.fetch_sub(1, std::memory_order_relaxed);
	};

	for (int32 TaskIndex = 1; TaskIndex < TaskCount; ++TaskIndex)
	{
		Tasks[TaskIndex].Init(UE_SOURCE_LOCATION, LowLevelTasks::ETaskPriority::Normal, [&TaskBody, TaskIndex]
		{
			Invoke(TaskBody, TaskIndex);
		});
		verify(LowLevelTasks::TryLaunch(Tasks[TaskIndex]));
	}

	while (StartCount.load(std::memory_order_relaxed) > 1)
	{
	}

	const double StartTime = FPlatformTime::Seconds();
	StartCount.fetch_sub(1, std::memory_order_relaxed);
	Invoke(Body, 0);
	while (EndCount.load(std::memory_order_relaxed) > 1)
	{
	}
	const double EndTime = FPlatformTime::Seconds();

	for (LowLevelTasks::FTask& Task : MakeArrayView(Tasks, TaskCount))
	{
		while (!Task.IsCompleted())
		{
		}
	}

	return EndTime - StartTime;
}

template <typename LockType>
static void TestLockRate(LockType& Mutex, int32 LockTarget, int32 IterationCount)
{
	using namespace UE::Core::Private;

	UE_LOGF(LogCore, Display, "%-8ls %12ls %12ls %12ls", TEXT("Threads"), TEXT("LockRate"), TEXT("Mean"), TEXT("StdDev"));

	static const int32 MinThreadCount = []
	{
		int32 Value = 1;
		FParse::Value(FCommandLine::Get(), TEXT("-MinThreadCount="), Value);
		return Value;
	}();
	static const int32 MaxThreadCount = []
	{
		int32 Value = 1024;
		FParse::Value(FCommandLine::Get(), TEXT("-MaxThreadCount="), Value);
		return Value;
	}();

	struct FIteration
	{
		int64 LockRate = 0;
		int64 LockCount = 0;
		TArray<int64> LockCountByThread;
	};
	TArray<FIteration> Iterations;

	const int32 ThreadLimit = FMath::Min((int32)LowLevelTasks::FScheduler::Get().GetNumWorkers(), FPlatformMisc::NumberOfCores());
	for (int32 ThreadCount = FPlatformMath::Min(MinThreadCount, ThreadLimit); ThreadCount <= FPlatformMath::Min(MaxThreadCount, ThreadLimit); ++ThreadCount)
	{
		Iterations.Reset(IterationCount);
		for (int32 Iteration = 0; Iteration < IterationCount; ++Iteration)
		{
			TArray<int64> LockCountByThread;
			LockCountByThread.AddZeroed(ThreadCount);
			std::atomic<bool> bStop = false;
			std::atomic<int64> LockCount = 0;
			const double Duration = TestConcurrency(ThreadCount, [&Mutex, &LockCount, &LockCountByThread, LockTarget, &bStop](int32 ThreadIndex)
			{
				int64 ThreadLockCount = 0;
				while (!bStop.load(std::memory_order_relaxed))
				{
					Mutex.Lock();
					Mutex.Unlock();
					if (++ThreadLockCount >= LockTarget && ThreadIndex == 0)
					{
						bStop.store(true, std::memory_order_relaxed);
					}
				}
				LockCount.fetch_add(ThreadLockCount, std::memory_order_relaxed);
				LockCountByThread[ThreadIndex] = ThreadLockCount;
			});
			Iterations.Add({int64(LockCount / Duration), LockCount, MoveTemp(LockCountByThread)});
		}

		Algo::SortBy(Iterations, &FIteration::LockRate);
		const FIteration& Iteration = Iterations.Last();
		const int64 LockRate = Iteration.LockRate;
		const int64 LockCountMean = Iteration.LockCount / ThreadCount;
		const int64 LockCountStdDev =
			int64(FMath::Sqrt(double(Algo::TransformAccumulate(Iteration.LockCountByThread, [LockCountMean](int64 ThreadLockRate)
			{
				return FMath::Square(FMath::Abs(ThreadLockRate - LockCountMean));
			}, int64(0))) / ThreadCount));

		UE_LOG(LogCore, Display, TEXT("%-8d %12" INT64_FMT " %12" INT64_FMT " %12" INT64_FMT), ThreadCount, LockRate, LockCountMean, LockCountStdDev);
	}
}

template <typename LockType>
static void TestLockRate(const ANSICHAR* Name)
{
	using namespace UE;

	LowLevelTasks::FScheduler::Get().RestartWorkers(0, FPlatformMisc::NumberOfWorkerThreadsToSpawn());
	ON_SCOPE_EXIT { LowLevelTasks::FScheduler::Get().RestartWorkers(); };

	GLog->Flush();
	TGuardValue NoTime(GPrintLogTimes, ELogTimes::None);
	TGuardValue NoCategory(GPrintLogCategory, false);
	TGuardValue NoVerbosity(GPrintLogVerbosity, false);

	int32 LockTarget = 24576;
	FParse::Value(FCommandLine::Get(), TEXT("-LockTarget="), LockTarget);
	int32 IterationCount = 16;
	FParse::Value(FCommandLine::Get(), TEXT("-Iterations="), IterationCount);

	UE_LOGF(LogCore, Display, "%s", Name);
	TestLockRate(*MakeUnique<LockType>(), LockTarget, IterationCount);

	GLog->Flush();
}

TEST_CASE("Core::Async::MutexLockRate::WordMutex", "[.][Core][Async][Slow]")
{
	TestLockRate<FWordMutex>("FWordMutex");
}

TEST_CASE("Core::Async::MutexLockRate::Mutex", "[.][Core][Async][Slow]")
{
	TestLockRate<FMutex>("FMutex");
}

TEST_CASE("Core::Async::MutexLockRate::RecursiveMutex", "[.][Core][Async][Slow]")
{
	TestLockRate<FRecursiveMutex>("FRecursiveMutex");
}

TEST_CASE("Core::Async::MutexLockRate::SharedMutex", "[.][Core][Async][Slow]")
{
	TestLockRate<FSharedMutex>("FSharedMutex");
}

TEST_CASE("Core::Async::MutexLockRate::SharedRecursiveMutex", "[.][Core][Async][Slow]")
{
	TestLockRate<FSharedRecursiveMutex>("FSharedRecursiveMutex");
}

struct FIntrusiveMutexRateTestParams
{
	constexpr static int64 IsLockedFlag = int64(1) << 40;
	constexpr static int64 MayHaveWaitingLockFlag = int64(1) << 50;
};

TEST_CASE("Core::Async::MutexLockRate::IntrusiveMutex", "[.][Core][Async][Slow]")
{
	struct FIntrusiveMutexType
	{
		std::atomic<int64> State = 0;
		void Lock() { TIntrusiveMutex<FIntrusiveMutexRateTestParams>::Lock(State); }
		void Unlock() { TIntrusiveMutex<FIntrusiveMutexRateTestParams>::Unlock(State); }
	};
	TestLockRate<FIntrusiveMutexType>("TIntrusiveMutex(int64)");
}

TEST_CASE("Core::Async::MutexLockRate::PlatformRecursiveMutex", "[.][Core][Async][Slow]")
{
	TestLockRate<FPlatformRecursiveMutex>("FPlatformRecursiveMutex");
}

TEST_CASE("Core::Async::MutexLockRate::PlatformSharedMutex", "[.][Core][Async][Slow]")
{
	TestLockRate<FPlatformSharedMutex>("FPlatformSharedMutex");
}

} // UE

#endif // WITH_LOW_LEVEL_TESTS
