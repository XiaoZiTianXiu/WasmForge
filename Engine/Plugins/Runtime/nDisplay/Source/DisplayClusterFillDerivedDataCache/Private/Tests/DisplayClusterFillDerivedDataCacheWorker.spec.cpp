// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "DisplayClusterFillDerivedDataCacheModule.h"
#include "DisplayClusterFillDerivedDataCacheSubsystem.h"
#include "DisplayClusterFillDerivedDataCacheWorker.h"
#include "Editor.h"
#include "HAL/PlatformProperties.h"
#include "Misc/AutomationTest.h"
#include "Misc/Timespan.h"
#include "Modules/ModuleManager.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::DisplayClusterFillDerivedDataCache::Tests
{
	// Trivial child processes that stand in for the commandlet
#if PLATFORM_WINDOWS
	const TCHAR* const ShellExecutable = TEXT("cmd.exe");
	const TCHAR* const ExitWithCode3Arguments = TEXT("/c exit 3");
	const TCHAR* const ExitWithCode0Arguments = TEXT("/c exit 0");
	const TCHAR* const RunForAMinuteArguments = TEXT("/c ping -n 60 127.0.0.1");
#else
	const TCHAR* const ShellExecutable = TEXT("/bin/sh");
	const TCHAR* const ExitWithCode3Arguments = TEXT("-c \"exit 3\"");
	const TCHAR* const ExitWithCode0Arguments = TEXT("-c \"exit 0\"");
	const TCHAR* const RunForAMinuteArguments = TEXT("-c \"sleep 60\"");
#endif

	const FTimespan CompletionTimeout = FTimespan::FromSeconds(30);

	FDisplayClusterFillDerivedDataCacheModule* GetModule()
	{
		return FModuleManager::GetModulePtr<FDisplayClusterFillDerivedDataCacheModule>(TEXT("DisplayClusterFillDerivedDataCache"));
	}
}

BEGIN_DEFINE_SPEC(FDisplayClusterFillDerivedDataCacheWorkerSpec, "DisplayCluster.Script.RenderTools.FillDerivedDataCacheWorker", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	TUniquePtr<FDisplayClusterFillDerivedDataCacheWorker> Worker;

END_DEFINE_SPEC(FDisplayClusterFillDerivedDataCacheWorkerSpec)

void FDisplayClusterFillDerivedDataCacheWorkerSpec::Define()
{
	using namespace UE::DisplayClusterFillDerivedDataCache::Tests;

	AfterEach([this]()
	{
		// Destroying a running worker kills its process
		Worker.Reset();

		if (FDisplayClusterFillDerivedDataCacheModule* Module = GetModule())
		{
			Module->CancelWorker();
		}
	});

	Describe("GetSupportedPlatforms", [this]()
	{
		It("lists the host platform", [this]()
		{
			const TArray<FString> Platforms = FDisplayClusterFillDerivedDataCacheWorker::GetSupportedPlatforms();
			TestTrue(TEXT("The project supports at least one platform"), Platforms.Num() > 0);
			TestTrue(TEXT("The host platform is supported"), Platforms.Contains(FString(ANSI_TO_TCHAR(FPlatformProperties::IniPlatformName()))));
		});
	});

	Describe("Completion callback", [this]()
	{
		LatentIt("receives a non-zero exit code", CompletionTimeout, [this](const FDoneDelegate& Done)
		{
			// The worker logs a failed run as errors
			AddExpectedError(TEXT("Commandlet Finished With Errors"), EAutomationExpectedErrorFlags::Contains, 1);
			AddExpectedError(TEXT("Return Code: 3"), EAutomationExpectedErrorFlags::Contains, 1);
			AddExpectedErrorPlain(ExitWithCode3Arguments, EAutomationExpectedErrorFlags::Contains, 1);

			Worker = FDisplayClusterFillDerivedDataCacheWorker::CreateForCommand(ShellExecutable, ExitWithCode3Arguments,
				[this, Done](int32 ReturnCode, bool bWasCancelled)
				{
					TestEqual(TEXT("The exit code is passed on"), ReturnCode, 3);
					TestFalse(TEXT("The run isn't reported as cancelled"), bWasCancelled);
					Done.ExecuteIfBound();
				});

			if (Worker == nullptr || !TestTrue(TEXT("The process started"), Worker->Start()))
			{
				Done.ExecuteIfBound();
				return;
			}

			TestTrue(TEXT("The worker is running until the callback"), Worker->IsRunning());
		});

		LatentIt("receives exit code 0", CompletionTimeout, [this](const FDoneDelegate& Done)
		{
			Worker = FDisplayClusterFillDerivedDataCacheWorker::CreateForCommand(ShellExecutable, ExitWithCode0Arguments,
				[this, Done](int32 ReturnCode, bool bWasCancelled)
				{
					TestEqual(TEXT("The exit code is passed on"), ReturnCode, 0);
					TestFalse(TEXT("The run isn't reported as cancelled"), bWasCancelled);
					TestFalse(TEXT("The worker isn't running in the callback"), Worker.IsValid() && Worker->IsRunning());
					Done.ExecuteIfBound();
				});

			if (Worker == nullptr || !TestTrue(TEXT("The process started"), Worker->Start()))
			{
				Done.ExecuteIfBound();
			}
		});

		LatentIt("reports a cancelled run as cancelled", CompletionTimeout, [this](const FDoneDelegate& Done)
		{
			Worker = FDisplayClusterFillDerivedDataCacheWorker::CreateForCommand(ShellExecutable, RunForAMinuteArguments,
				[this, Done](int32 ReturnCode, bool bWasCancelled)
				{
					TestTrue(TEXT("The run is reported as cancelled"), bWasCancelled);
					Done.ExecuteIfBound();
				});

			if (Worker == nullptr || !TestTrue(TEXT("The process started"), Worker->Start()))
			{
				Done.ExecuteIfBound();
				return;
			}

			Worker->Cancel();
		});

		It("can't be started twice", [this]()
		{
			AddExpectedError(TEXT("already started"), EAutomationExpectedErrorFlags::Contains, 1);

			Worker = FDisplayClusterFillDerivedDataCacheWorker::CreateForCommand(ShellExecutable, RunForAMinuteArguments, nullptr);
			if (Worker == nullptr || !TestTrue(TEXT("The process started"), Worker->Start()))
			{
				return;
			}

			TestFalse(TEXT("A second Start fails"), Worker->Start());
		});
	});

	Describe("Shared run", [this]()
	{
		LatentIt("allows one run at a time across the module and the subsystem", CompletionTimeout, [this](const FDoneDelegate& Done)
		{
			FDisplayClusterFillDerivedDataCacheModule* Module = GetModule();
			UDisplayClusterFillDerivedDataCacheSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UDisplayClusterFillDerivedDataCacheSubsystem>() : nullptr;
			if (Module == nullptr || Subsystem == nullptr)
			{
				AddError(TEXT("The DisplayClusterFillDerivedDataCache module or subsystem doesn't exist"));
				Done.ExecuteIfBound();
				return;
			}

			if (Module->IsWorkerRunning())
			{
				AddWarning(TEXT("A Fill Derived Data Cache run is already in progress; skipped"));
				Done.ExecuteIfBound();
				return;
			}

			const bool bStarted = Module->StartWorker(FDisplayClusterFillDerivedDataCacheWorker::CreateForCommand(ShellExecutable, RunForAMinuteArguments,
				[this, Done, Subsystem](int32 ReturnCode, bool bWasCancelled)
				{
					TestTrue(TEXT("The run is reported as cancelled"), bWasCancelled);
					TestFalse(TEXT("The run has ended in the callback"), Subsystem->IsFillDerivedDataCacheRunning());
					Done.ExecuteIfBound();
				}));
			if (!TestTrue(TEXT("The first run started"), bStarted))
			{
				Done.ExecuteIfBound();
				return;
			}

			TestTrue(TEXT("The subsystem sees the run"), Subsystem->IsFillDerivedDataCacheRunning());
			TestFalse(TEXT("A second run doesn't start"), Module->StartWorker(FDisplayClusterFillDerivedDataCacheWorker::CreateForCommand(ShellExecutable, ExitWithCode0Arguments, nullptr)));

			UAsyncFunctionResultVoid* Result = Subsystem->FillDerivedDataCache({});
			if (Result == nullptr)
			{
				AddError(TEXT("FillDerivedDataCache returned no result"));
			}
			else
			{
				TestTrue(TEXT("FillDerivedDataCache completes at once while a run is in progress"), Result->bIsComplete);
				TestTrue(TEXT("Its error says a run is in progress"), Result->Error.Contains(TEXT("already in progress")));
			}

			// Running, so this doesn't raise
			Subsystem->CancelFillDerivedDataCache();
		});
	});
}

#endif
