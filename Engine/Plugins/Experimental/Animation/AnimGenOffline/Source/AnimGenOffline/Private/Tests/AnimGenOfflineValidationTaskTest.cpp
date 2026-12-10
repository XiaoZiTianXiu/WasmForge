// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineValidationTask.h"

#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Templates/UniquePtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AnimGenOffline
{
	// 1. Start a worker owning a shared resource and destroy its task owner while the worker is waiting.
	// 2. Verify destruction stays within the UI budget, cancellation is observed, and the captured resource is released.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineValidationTaskCancellationTest,
		"Animation.AnimGenOffline.Core.Character.ValidationTask.OwnerCancellation",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineValidationTaskCancellationTest::RunTest(const FString& Parameters)
	{
		struct FObservation
		{
			std::atomic<bool> bObservedCancellation = false;
		};
		const TSharedRef<FObservation, ESPMode::ThreadSafe> Observation = MakeShared<FObservation, ESPMode::ThreadSafe>();
		TSharedPtr<int32, ESPMode::ThreadSafe> Resource = MakeShared<int32, ESPMode::ThreadSafe>(42);
		const TWeakPtr<int32, ESPMode::ThreadSafe> WeakResource = Resource;
		TUniquePtr<TAnimGenOfflineValidationTask<bool>> Task = MakeUnique<TAnimGenOfflineValidationTask<bool>>();
		Task->Start([Observation, WorkerResource = Resource.ToSharedRef()](const std::atomic<bool>& bCanceled)
		{
			const double Deadline = FPlatformTime::Seconds() + 5.0;
			while (!bCanceled.load(std::memory_order_relaxed) && FPlatformTime::Seconds() < Deadline)
			{
				FPlatformProcess::SleepNoStats(0.001f);
			}
			Observation->bObservedCancellation.store(bCanceled.load(std::memory_order_relaxed), std::memory_order_release);
			return *WorkerResource == 42;
		});
		Resource.Reset();
		const double CancelStart = FPlatformTime::Seconds();
		Task.Reset();
		TestTrue(TEXT("Destroying the owner does not wait for its worker"), FPlatformTime::Seconds() - CancelStart < 0.1);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Observation, WeakResource, CancelStart]()
		{
			if (WeakResource.IsValid() && FPlatformTime::Seconds() - CancelStart < 2.0)
			{
				return false;
			}
			TestTrue(TEXT("The worker observes owner cancellation"), Observation->bObservedCancellation.load(std::memory_order_acquire));
			TestFalse(TEXT("The canceled worker releases its captured resources"), WeakResource.IsValid());
			return true;
		}));
		return true;
	}

	// 1. Start and cancel 64 waiting validation workers, then wait for their results.
	// 2. Verify cancellation stays within the UI budget and every worker completes and acknowledges cancellation.
	// 3. Release all completed task owners.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineValidationTaskCancellationPerformanceTest,
		"Animation.AnimGenOffline.Core.Performance.ValidationTaskCancellation",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

	bool FAnimGenOfflineValidationTaskCancellationPerformanceTest::RunTest(const FString& Parameters)
	{
		const TSharedRef<TArray<TUniquePtr<TAnimGenOfflineValidationTask<bool>>>> Tasks =
			MakeShared<TArray<TUniquePtr<TAnimGenOfflineValidationTask<bool>>>>();
		Tasks->Reserve(64);
		for (int32 TaskIndex = 0; TaskIndex < 64; ++TaskIndex)
		{
			TUniquePtr<TAnimGenOfflineValidationTask<bool>> Task = MakeUnique<TAnimGenOfflineValidationTask<bool>>();
			Task->Start([](const std::atomic<bool>& bCanceled)
			{
				const double Deadline = FPlatformTime::Seconds() + 5.0;
				while (!bCanceled.load(std::memory_order_relaxed) && FPlatformTime::Seconds() < Deadline)
				{
					FPlatformProcess::SleepNoStats(0.001f);
				}
				return bCanceled.load(std::memory_order_relaxed);
			});
			Tasks->Add(MoveTemp(Task));
		}
		const double CancelStart = FPlatformTime::Seconds();
		for (const TUniquePtr<TAnimGenOfflineValidationTask<bool>>& Task : *Tasks)
		{
			if (Task)
			{
				Task->Cancel();
			}
		}
		const double CancelSeconds = FPlatformTime::Seconds() - CancelStart;
		TestTrue(TEXT("Canceling 64 workers stays within the UI budget"), CancelSeconds < 0.1);
		AddInfo(FString::Printf(TEXT("Canceled 64 validation tasks in %.3f ms"), CancelSeconds * 1000.0));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Tasks, CancelStart]()
		{
			for (const TUniquePtr<TAnimGenOfflineValidationTask<bool>>& Task : *Tasks)
			{
				if (Task && !Task->IsReady() && FPlatformTime::Seconds() - CancelStart < 2.0)
				{
					return false;
				}
			}
			for (const TUniquePtr<TAnimGenOfflineValidationTask<bool>>& Task : *Tasks)
			{
				if (!Task)
				{
					AddError(TEXT("A validation task was released before completion was checked."));
					continue;
				}
				if (!Task->IsReady())
				{
					AddError(TEXT("A canceled worker did not finish within two seconds."));
					continue;
				}
				TestTrue(TEXT("The worker finished after cancellation"), Task->IsComplete());
				TestTrue(TEXT("The worker acknowledged cancellation"), Task->GetResult());
			}
			Tasks->Reset();
			return true;
		}));
		return true;
	}
}

#endif
