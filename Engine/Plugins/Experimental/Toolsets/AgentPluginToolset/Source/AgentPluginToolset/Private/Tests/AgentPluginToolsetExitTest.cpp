// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AgentPluginToolsetAsync.h"
#include "AgentPluginToolsetLog.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Async/Async.h"
#include "CoreGlobals.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"

namespace UE::AgentPluginToolset::Private
{
	// Run in an isolated editor with -AgentPluginToolsetExitTest
	// -ExecCmds="AgentPluginToolset.TestExitDrain". Check the final PASS/FAIL log marker.
	// Synthetic work avoids accessing UObjects when testing the missing-pre-exit-hook baseline.
	struct FExitTestState
	{
		TWeakPtr<FTrackedAsyncWork, ESPMode::ThreadSafe> Work;
		bool bAdmitted = false;
		bool bCompletedBeforePurge = false;
	};

	FAutoConsoleCommand ExitTestCommand(
		TEXT("AgentPluginToolset.TestExitDrain"),
		TEXT("Test tracked discovery draining during process exit. Requires -AgentPluginToolsetExitTest and exits the editor."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			if (!FParse::Param(FCommandLine::Get(), TEXT("AgentPluginToolsetExitTest")))
			{
				UE_LOGF(LogAgentPluginToolset, Warning, "Exit test requires -AgentPluginToolsetExitTest.");
				return;
			}

			const TSharedRef<FExitTestState, ESPMode::ThreadSafe> State = MakeShared<FExitTestState, ESPMode::ThreadSafe>();
			FCoreDelegates::OnEnginePreExit.AddLambda([State]()
			{
				TSharedPtr<FTrackedAsyncWork, ESPMode::ThreadSafe> Work = BeginTrackedAsyncWork();
				State->bAdmitted = Work.IsValid();
				State->Work = Work;
				if (Work)
				{
					Async(EAsyncExecution::ThreadPool, [State, Work = MoveTemp(Work)]()
					{
						while (!Work->IsCancellationRequested())
						{
							FPlatformProcess::SleepNoStats(0.001f);
						}
						AsyncTask(ENamedThreads::GameThread, [State, Work]()
						{
							State->bCompletedBeforePurge = !GExitPurge;
						});
					});
				}
			});

			FCoreDelegates::OnExit.AddLambda([State]()
			{
				const bool bPassed = State->bAdmitted && State->bCompletedBeforePurge && !State->Work.IsValid();
				UE_LOGF(LogAgentPluginToolset, Display,
					"AgentPluginToolsetExitTest: %ls (admitted=%d, completed before purge=%d, still tracked=%d)",
					bPassed ? TEXT("PASS") : TEXT("FAIL"), State->bAdmitted, State->bCompletedBeforePurge, State->Work.IsValid());
			});

			FPlatformMisc::RequestExit(false, TEXT("AgentPluginToolset.TestExitDrain"));
		}));
}

#endif
