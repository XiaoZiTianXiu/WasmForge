// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "Async/Async.h"
#include "Async/TaskGraphInterfaces.h"
#include "HAL/Event.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/QueuedThreadPool.h"
#include "Misc/ScopeExit.h"
#include "ShellToolset.h"
#include "ShellToolsetProcess.h"
#include "ShellToolsetTestPermissionProvider.h"
#include "Tasks/Task.h"
#include "Templates/Function.h"
#include "Templates/UniquePtr.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "UObject/StrongObjectPtr.h"
#include "Windows/WindowsHWrapper.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::ShellToolset::Tests
{
	const auto TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::ProductFilter | EAutomationTestFlags::CriticalPriority;
	constexpr double LatentCommandTimeoutSeconds = 45.0;

	struct FRunProcessTestState
	{
		TStrongObjectPtr<UToolCallAsyncResultShellExecution> Result;
		FAutomationTestBase* Test = nullptr;
		double StartTime = 0.0;
		TFunction<void(FAutomationTestBase&, const FShellExecutionResult&)> Validate;
		FString ExpectedError;
		TFunction<void(FAutomationTestBase&, const FString&)> ValidateError;
	};

	struct FRunShellCommandTestState
	{
		TStrongObjectPtr<UToolCallAsyncResultShellExecution> Result;
		FAutomationTestBase* Test = nullptr;
		double StartTime = 0.0;
		TFunction<void(FAutomationTestBase&, const FShellExecutionResult&)> Validate;
		TFunction<void(FAutomationTestBase&, const FString&)> ValidateError;
		TFunction<void()> Cleanup;
	};

	struct FCancelRunningProcessState
	{
		TStrongObjectPtr<UToolCallAsyncResultShellExecution> Result;
		UE::ToolsetRegistry::FToolCancellationSource CancellationSource;
		FString StartedFilePath;
		FAutomationTestBase* Test = nullptr;
		double StartTime = 0.0;
	};

	static UToolCallAsyncResultShellExecution* RunProcessForTest(const FString& Executable, const TArray<FString>& Arguments, const FString& WorkingDirectory = FString(), int32 TimeoutMilliseconds = 30000)
	{
		const FString ProjectDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
		UE::ShellToolset::FScopedWorkingDirectory ScopedWorkingDirectory(ProjectDirectory);
		return UShellToolset::RunProcess(Executable, Arguments, WorkingDirectory, TimeoutMilliseconds);
	}

	static UToolCallAsyncResultShellExecution* RunShellCommandForTest(const FString& Command, const FString& WorkingDirectory = FString(), int32 TimeoutMilliseconds = 30000)
	{
		const FString ProjectDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
		UE::ShellToolset::FScopedWorkingDirectory ScopedWorkingDirectory(ProjectDirectory);
		return UShellToolset::RunShellCommand(Command, WorkingDirectory, TimeoutMilliseconds);
	}

	static void ValidateTimeoutError(FAutomationTestBase& Test, const FString& Error, int32 TimeoutMilliseconds)
	{
		Test.TestTrue(TEXT("Timeout is an error"), Error.StartsWith(FString::Printf(TEXT("Shell execution timed out after %d ms."), TimeoutMilliseconds)));
		Test.TestTrue(TEXT("Timeout error has the exit code"), Error.Contains(TEXT("\nExit code: -1\n")));
		Test.TestTrue(TEXT("Timeout error has the standard output truncation state"), Error.Contains(TEXT("\nStandard output truncated: false\n")));
		Test.TestTrue(TEXT("Timeout error has the standard error truncation state"), Error.Contains(TEXT("\nStandard error truncated: false\n")));
		Test.TestTrue(TEXT("Timeout error retains standard output"), Error.Contains(TEXT("\nStandard output:\nbefore-timeout\n")));
		Test.TestTrue(TEXT("Timeout error retains standard error"), Error.Contains(TEXT("\nStandard error:\nbefore-timeout-error")));
	}
}

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FWaitForRunProcessResult, UE::ShellToolset::Tests::FRunProcessTestState, State);
DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FCancelRunningProcess, UE::ShellToolset::Tests::FCancelRunningProcessState, State);

bool FCancelRunningProcess::Update()
{
	if (State.Result->bIsComplete)
	{
		State.Test->TestTrue(TEXT("Process reported startup before completing"), State.CancellationSource->IsCanceled());
		State.Test->TestTrue(TEXT("Removed startup marker after process completion"), IFileManager::Get().Delete(*State.StartedFilePath));
		return true;
	}
	if (IFileManager::Get().FileExists(*State.StartedFilePath))
	{
		State.CancellationSource->Cancel();
	}
	if (FPlatformTime::Seconds() - State.StartTime > 10.0)
	{
		State.Test->AddError(TEXT("Process did not report startup within 10 seconds."));
		State.CancellationSource->Cancel();
		return true;
	}
	return false;
}

bool FWaitForRunProcessResult::Update()
{
	if (State.Result->bIsComplete)
	{
		if (!State.ExpectedError.IsEmpty())
		{
			State.Test->TestEqual(TEXT("Process error"), State.Result->Error, State.ExpectedError);
		}
		else if (State.ValidateError)
		{
			State.ValidateError(*State.Test, State.Result->Error);
		}
		else if (State.Test->TestTrue(TEXT("No process error"), State.Result->Error.IsEmpty()))
		{
			if (State.Validate)
			{
				State.Validate(*State.Test, State.Result->Value);
			}
			else
			{
				State.Test->TestEqual(TEXT("Exit code"), State.Result->Value.ExitCode, 0);
				State.Test->TestTrue(TEXT("Captured output"), !State.Result->Value.StandardOutput.IsEmpty());
			}
		}
		return true;
	}
	if (FPlatformTime::Seconds() - State.StartTime > UE::ShellToolset::Tests::LatentCommandTimeoutSeconds)
	{
		State.Test->AddError(FString::Printf(TEXT("RunProcess did not complete within %.0f seconds."), UE::ShellToolset::Tests::LatentCommandTimeoutSeconds));
		return true;
	}
	return false;
}

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FWaitForRunShellCommandResult, UE::ShellToolset::Tests::FRunShellCommandTestState, State);

bool FWaitForRunShellCommandResult::Update()
{
	if (State.Result->bIsComplete)
	{
		if (State.ValidateError)
		{
			State.ValidateError(*State.Test, State.Result->Error);
		}
		else if (State.Test->TestTrue(TEXT("No shell command error"), State.Result->Error.IsEmpty()))
		{
			if (State.Validate)
			{
				State.Validate(*State.Test, State.Result->Value);
			}
		}
		if (State.Cleanup)
		{
			State.Cleanup();
		}
		return true;
	}
	if (FPlatformTime::Seconds() - State.StartTime > UE::ShellToolset::Tests::LatentCommandTimeoutSeconds)
	{
		State.Test->AddError(FString::Printf(TEXT("RunShellCommand did not complete within %.0f seconds."), UE::ShellToolset::Tests::LatentCommandTimeoutSeconds));
		return true;
	}
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRestrictedProviderTest, "AIAssistant.Toolsets.ShellToolset.HidesToolsForRestrictedProviders", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRestrictedProviderTest::RunTest(const FString& Parameters)
{
	const UToolsetDefinition* Definition = GetDefault<UShellToolset>();
	const TStrongObjectPtr<UShellToolsetTestPermissionProvider> Provider(NewObject<UShellToolsetTestPermissionProvider>());
	TestFalse(TEXT("Unrestricted provider keeps the toolset"), IToolsetProvider::Execute_IsToolsetHidden(Definition, Provider.Get()));
	Provider->bRestricted = true;
	TestTrue(TEXT("Restricted provider hides the toolset"), IToolsetProvider::Execute_IsToolsetHidden(Definition, Provider.Get()));
	Provider->bRestricted = false;
	TestFalse(TEXT("Leaving restricted mode restores the toolset"), IToolsetProvider::Execute_IsToolsetHidden(Definition, Provider.Get()));
	UE::ToolsetRegistry::FToolsetRegistry* const GlobalRegistry = UE::ToolsetRegistry::FToolsetRegistry::Get();
	const TSharedPtr<UE::ToolsetRegistry::FToolset> Toolset = GlobalRegistry ? GlobalRegistry->Find(TEXT("ShellToolset.ShellToolset")) : nullptr;
	if (!TestTrue(TEXT("Shell toolset registered"), Toolset.IsValid()))
	{
		return false;
	}
	const TArray<FString> OriginalToolNames = Toolset->GetJsonSchema().ListToolNames();
	if (!TestEqual(TEXT("Shell toolset has all three tools"), OriginalToolNames.Num(), 3))
	{
		return false;
	}
	{
		GlobalRegistry->RegisterToolsetPermissionProvider(Provider.Get());
		ON_SCOPE_EXIT
		{
			GlobalRegistry->UnregisterToolsetPermissionProvider(Provider.Get());
		};
		TestTrue(TEXT("Unrestricted provider preserves the schema"), Toolset->GetJsonSchema().ListToolNames() == OriginalToolNames);
		Provider->bRestricted = true;
		TestTrue(TEXT("Restricted schema has no tools"), Toolset->GetJsonSchema().ListToolNames().IsEmpty());
		for (const FString& FullToolName : OriginalToolNames)
		{
			const TValueOrError<FString, FString> Result = GlobalRegistry->ExecuteTool(FullToolName, TEXT("{}")).Get();
			if (TestTrue(*FString::Printf(TEXT("%s is rejected"), *FullToolName), Result.HasError()))
			{
				const FString ToolName = FullToolName.RightChop(FullToolName.Find(TEXT("."), ESearchCase::CaseSensitive, ESearchDir::FromEnd) + 1);
				TestEqual(TEXT("Hidden tool behaves like an unknown tool"), Result.GetError(), FString::Printf(TEXT("Unknown tool %s"), *ToolName));
			}
		}
		Provider->bRestricted = false;
		TestTrue(TEXT("Leaving restricted mode restores the schema"), Toolset->GetJsonSchema().ListToolNames() == OriginalToolNames);
		TestTrue(TEXT("Unrestricted tool call succeeds"), GlobalRegistry->ExecuteTool(TEXT("ShellToolset.ShellToolset.GetWorkingDirectory"), TEXT("{}")).Get().HasValue());
		Provider->bRestricted = true;
	}
	TestTrue(TEXT("Removing the restricted provider restores the schema"), Toolset->GetJsonSchema().ListToolNames() == OriginalToolNames);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetWorkingDirectoryTest, "AIAssistant.Toolsets.ShellToolset.ReturnsScopedWorkingDirectory", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetWorkingDirectoryTest::RunTest(const FString& Parameters)
{
	UE::ToolsetRegistry::FToolsetRegistry* const GlobalRegistry = UE::ToolsetRegistry::FToolsetRegistry::Get();
	const TSharedPtr<UE::ToolsetRegistry::FToolset> ShellToolset = GlobalRegistry ? GlobalRegistry->Find(TEXT("ShellToolset.ShellToolset")) : nullptr;
	if (!TestTrue(TEXT("Shell toolset registered"), ShellToolset.IsValid()))
	{
		return false;
	}
	const FString WorkingDirectory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ShellToolsetWorkingDirectory")));
	UE::ShellToolset::FScopedWorkingDirectory ScopedWorkingDirectory(WorkingDirectory);
	const TValueOrError<FString, FString> Result = GlobalRegistry->ExecuteTool(TEXT("ShellToolset.ShellToolset.GetWorkingDirectory"), TEXT("{}")).Get();
	TestTrue(TEXT("Tool call succeeded"), Result.HasValue());
	if (Result.HasValue())
	{
		TestTrue(TEXT("Returned working directory"), Result.GetValue().Contains(TEXT("ShellToolsetWorkingDirectory")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunProcessTest, "AIAssistant.Toolsets.ShellToolset.RunsExecutable", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunProcessTest::RunTest(const FString& Parameters)
{
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunProcessForTest(TEXT("where.exe"), {TEXT("where.exe")});
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunProcessResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds()}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunProcessTimeoutTest, "AIAssistant.Toolsets.ShellToolset.TimesOutExecutable", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunProcessTimeoutTest::RunTest(const FString& Parameters)
{
	constexpr int32 TimeoutMilliseconds = 3000;
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunProcessForTest(TEXT("powershell.exe"), {TEXT("-NoLogo"), TEXT("-NoProfile"), TEXT("-NonInteractive"), TEXT("-Command"), TEXT("[Console]::Out.Write('before-timeout'); [Console]::Out.Flush(); [Console]::Error.Write('before-timeout-error'); [Console]::Error.Flush(); Start-Sleep -Seconds 10")}, TEXT(""), TimeoutMilliseconds);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunProcessResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), {}, FString(), [](FAutomationTestBase& Test, const FString& Error) { UE::ShellToolset::Tests::ValidateTimeoutError(Test, Error, TimeoutMilliseconds); }}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunProcessArgumentsTest, "AIAssistant.Toolsets.ShellToolset.PreservesExecutableArguments", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunProcessArgumentsTest::RunTest(const FString& Parameters)
{
	const FString Expected(TEXT("a\" b's"));
#if defined(UE_PYTHON_DIR)
	// The engine's Python at the version this build uses (UE_PYTHON_DIR, from the Python3 module)
	FString PythonDir = UTF8_TO_TCHAR(UE_PYTHON_DIR);
	PythonDir.ReplaceInline(TEXT("{ENGINE_DIR}"), *FPaths::EngineDir(), ESearchCase::CaseSensitive);
	const FString PythonExecutable = FPaths::Combine(PythonDir, TEXT("python.exe"));
#else
	AddWarning(TEXT("This build has no engine Python (UE_PYTHON_DIR isn't defined)"));
	return true;
#endif
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunProcessForTest(PythonExecutable, {TEXT("-c"), TEXT("import sys; sys.stdout.write(sys.argv[1])"), Expected});
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunProcessResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), [Expected](FAutomationTestBase& Test, const FShellExecutionResult& Value)
	{
		Test.TestEqual(TEXT("Exit code"), Value.ExitCode, 0);
		Test.TestEqual(TEXT("Argument"), Value.StandardOutput, Expected);
	}}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunProcessUTF8OutputTest, "AIAssistant.Toolsets.ShellToolset.DecodesUTF8Output", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunProcessUTF8OutputTest::RunTest(const FString& Parameters)
{
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunProcessForTest(TEXT("powershell.exe"), {TEXT("-NoLogo"), TEXT("-NoProfile"), TEXT("-NonInteractive"), TEXT("-Command"), TEXT("[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false); [Console]::Out.Write([char]0x03A9)")});
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunProcessResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), [](FAutomationTestBase& Test, const FShellExecutionResult& Value)
	{
		Test.TestEqual(TEXT("Exit code"), Value.ExitCode, 0);
		Test.TestEqual(TEXT("UTF-8 output"), Value.StandardOutput, FString::Chr(0x03A9));
	}}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunProcessOutputLimitTest, "AIAssistant.Toolsets.ShellToolset.TruncatesExecutableOutput", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunProcessOutputLimitTest::RunTest(const FString& Parameters)
{
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunProcessForTest(TEXT("powershell.exe"), {TEXT("-NoLogo"), TEXT("-NoProfile"), TEXT("-NonInteractive"), TEXT("-Command"), TEXT("[Console]::Out.Write('x' * 1048577)")});
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunProcessResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), [](FAutomationTestBase& Test, const FShellExecutionResult& Value)
	{
		Test.TestTrue(TEXT("Output was truncated"), Value.bStandardOutputTruncated);
		Test.TestEqual(TEXT("Captured output size"), Value.StandardOutput.Len(), 1024 * 1024);
	}}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunProcessTruncatedUTF8OutputTest, "AIAssistant.Toolsets.ShellToolset.DropsTruncatedUTF8Sequence", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunProcessTruncatedUTF8OutputTest::RunTest(const FString& Parameters)
{
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunProcessForTest(TEXT("powershell.exe"), {TEXT("-NoLogo"), TEXT("-NoProfile"), TEXT("-NonInteractive"), TEXT("-Command"), TEXT("[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false); [Console]::Out.Write(('x' * 1048575) + [char]0x20AC)")});
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunProcessResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), [](FAutomationTestBase& Test, const FShellExecutionResult& Value)
	{
		Test.TestTrue(TEXT("Output was truncated"), Value.bStandardOutputTruncated);
		Test.TestEqual(TEXT("Complete character count"), Value.StandardOutput.Len(), 1024 * 1024 - 1);
		Test.TestEqual(TEXT("Last complete character"), Value.StandardOutput.Right(1), FString(TEXT("x")));
	}}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunProcessCancellationTest, "AIAssistant.Toolsets.ShellToolset.CancelsExecutable", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunProcessCancellationTest::RunTest(const FString& Parameters)
{
	const FString StartedFilePath = FPaths::ConvertRelativePathToFull(FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("ShellToolsetStarted"), TEXT(".tmp")));
	IFileManager::Get().Delete(*StartedFilePath);
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunProcessForTest(TEXT("powershell.exe"), {TEXT("-NoLogo"), TEXT("-NoProfile"), TEXT("-NonInteractive"), TEXT("-Command"), TEXT("& { param($MarkerPath) [System.IO.File]::WriteAllText($MarkerPath, 'started'); Start-Sleep -Seconds 10 }"), StartedFilePath});
	UE::ToolsetRegistry::FToolCancellationSource CancellationSource = MakeShared<UE::Tasks::FCancellationToken>();
	UE::ToolsetRegistry::FToolCallContext Context;
	Context.CancellationToken = CancellationSource;
	Result->SetToolCallContext(Context);
	ADD_LATENT_AUTOMATION_COMMAND(FCancelRunningProcess({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), CancellationSource, StartedFilePath, this, FPlatformTime::Seconds()}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunProcessResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), {}, TEXT("Process was canceled.")}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetShutdownTest, "AIAssistant.Toolsets.ShellToolset.DrainsActiveExecutionsOnShutdown", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetShutdownTest::RunTest(const FString& Parameters)
{
	const FString TestDirectory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT(".sandbox/ShellToolsetTests")));
	IFileManager::Get().MakeDirectory(*TestDirectory, true);
	for (bool bShellCommand : { false, true })
	{
		const FString StartedFilePath = FPaths::Combine(TestDirectory, FGuid::NewGuid().ToString() + TEXT(".tmp"));
		FProcHandle ObservedProcess;
		ON_SCOPE_EXIT
		{
			UE::ShellToolset::ShutdownAsyncExecution();
			UE::ShellToolset::InitializeAsyncExecution();
			FPlatformProcess::CloseProc(ObservedProcess);
			IFileManager::Get().Delete(*StartedFilePath);
		};
		const FString Command = FString::Printf(TEXT("[System.IO.File]::WriteAllText('%s', [string]$PID); Start-Sleep -Seconds 30"), *StartedFilePath.Replace(TEXT("'"), TEXT("''")));
		TStrongObjectPtr<UToolCallAsyncResultShellExecution> Result(bShellCommand ? UE::ShellToolset::Tests::RunShellCommandForTest(Command) : UE::ShellToolset::Tests::RunProcessForTest(TEXT("powershell.exe"), {TEXT("-NoLogo"), TEXT("-NoProfile"), TEXT("-NonInteractive"), TEXT("-Command"), Command}));
		const double Deadline = FPlatformTime::Seconds() + 10.0;
		int32 ProcessId = 0;
		while (ProcessId == 0 && FPlatformTime::Seconds() < Deadline)
		{
			FString StartedProcessId;
			if (FFileHelper::LoadFileToString(StartedProcessId, *StartedFilePath))
			{
				ProcessId = FCString::Atoi(*StartedProcessId);
			}
			FPlatformProcess::SleepNoStats(0.01f);
		}
		if (!TestTrue(TEXT("Child reported startup"), ProcessId > 0))
		{
			return false;
		}
		ObservedProcess = FPlatformProcess::OpenProcess(ProcessId);
		if (!TestTrue(TEXT("Observed active child"), ObservedProcess.IsValid()))
		{
			return false;
		}
		TestTrue(TEXT("Child is running before shutdown"), FPlatformProcess::IsProcRunning(ObservedProcess));
		TestFalse(TEXT("Result is pending before shutdown"), Result->bIsComplete);
		UE::ShellToolset::ShutdownAsyncExecution();
		TestTrue(TEXT("Shutdown completes the result"), Result->bIsComplete);
		TestEqual(TEXT("Shutdown reports cancellation"), Result->Error, FString(TEXT("Process was canceled.")));
		TestFalse(TEXT("Shutdown stops the child"), FPlatformProcess::IsProcRunning(ObservedProcess));
		TestEqual(TEXT("Shutdown rejects new process calls"), UE::ShellToolset::Tests::RunProcessForTest(TEXT("powershell.exe"), {})->Error, FString(TEXT("Shell execution is shutting down.")));
		TestEqual(TEXT("Shutdown rejects new shell calls"), UE::ShellToolset::Tests::RunShellCommandForTest(TEXT("Write-Output 'unexpected'"))->Error, FString(TEXT("Shell execution is shutting down.")));
		UE::ShellToolset::ShutdownAsyncExecution();
		TestTrue(TEXT("Repeated shutdown leaves the result complete"), Result->bIsComplete);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetBusyThreadPoolTest, "AIAssistant.Toolsets.ShellToolset.RunsAndShutsDownWithBusyThreadPool", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetBusyThreadPoolTest::RunTest(const FString& Parameters)
{
	TUniquePtr<FQueuedThreadPool> ThreadPool(FQueuedThreadPool::Allocate());
	if (!TestTrue(TEXT("Created test thread pool"), ThreadPool->Create(1)))
	{
		return false;
	}
	FEventRef WorkerStarted;
	FEventRef ReleaseWorker;
	TFuture<void> BlockingWork = AsyncPool(*ThreadPool, [&WorkerStarted, &ReleaseWorker]() { WorkerStarted->Trigger(); ReleaseWorker->Wait(); });
	FQueuedThreadPool* const OriginalThreadPool = GThreadPool;
	ON_SCOPE_EXIT
	{
		GThreadPool = OriginalThreadPool;
		ReleaseWorker->Trigger();
		BlockingWork.Wait();
		ThreadPool->Destroy();
		UE::ShellToolset::ShutdownAsyncExecution();
		UE::ShellToolset::InitializeAsyncExecution();
	};
	if (!TestTrue(TEXT("Test thread pool worker is busy"), WorkerStarted->Wait(5000)))
	{
		return false;
	}
	GThreadPool = ThreadPool.Get();
	TStrongObjectPtr<UToolCallAsyncResultShellExecution> ProcessResult(UE::ShellToolset::Tests::RunProcessForTest(TEXT("cmd.exe"), {TEXT("/c"), TEXT("exit 0")}));
	TStrongObjectPtr<UToolCallAsyncResultShellExecution> ShellResult(UE::ShellToolset::Tests::RunShellCommandForTest(TEXT("Write-Output 'ready'")));
	const double Deadline = FPlatformTime::Seconds() + 10.0;
	while ((!ProcessResult->bIsComplete || !ShellResult->bIsComplete) && FPlatformTime::Seconds() < Deadline)
	{
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		FPlatformProcess::SleepNoStats(0.001f);
	}
	if (!TestTrue(TEXT("Process completes while shared pool is busy"), ProcessResult->bIsComplete) || !TestTrue(TEXT("Shell command completes while shared pool is busy"), ShellResult->bIsComplete))
	{
		return false;
	}
	TestTrue(TEXT("Process succeeds"), ProcessResult->Error.IsEmpty());
	TestTrue(TEXT("Shell command succeeds"), ShellResult->Error.IsEmpty());
	ProcessResult.Reset(UE::ShellToolset::Tests::RunProcessForTest(TEXT("powershell.exe"), {TEXT("-NoProfile"), TEXT("-NonInteractive"), TEXT("-Command"), TEXT("Start-Sleep -Seconds 30")}));
	ShellResult.Reset(UE::ShellToolset::Tests::RunShellCommandForTest(TEXT("Start-Sleep -Seconds 30")));
	UE::ShellToolset::ShutdownAsyncExecution();
	TestTrue(TEXT("Shutdown completes the process result while shared pool is busy"), ProcessResult->bIsComplete);
	TestTrue(TEXT("Shutdown completes the shell result while shared pool is busy"), ShellResult->bIsComplete);
	TestEqual(TEXT("Shutdown cancels the process"), ProcessResult->Error, FString(TEXT("Process was canceled.")));
	TestEqual(TEXT("Shutdown cancels the shell command"), ShellResult->Error, FString(TEXT("Process was canceled.")));
	TestFalse(TEXT("Shared pool worker stays busy through shutdown"), BlockingWork.IsReady());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetFailedTerminationTest, "AIAssistant.Toolsets.ShellToolset.RetainsFailedTerminationResourcesUntilExit", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetFailedTerminationTest::RunTest(const FString& Parameters)
{
	const FString TestDirectory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT(".sandbox/ShellToolsetTests")));
	IFileManager::Get().MakeDirectory(*TestDirectory, true);
	for (bool bCancel : { false, true })
	{
		const FString ScriptPath = FPaths::Combine(TestDirectory, FGuid::NewGuid().ToString() + TEXT(".ps1"));
		if (!TestTrue(TEXT("Created test script"), FFileHelper::SaveStringToFile(TEXT("Start-Sleep -Seconds 30"), *ScriptPath)))
		{
			return false;
		}
		FProcHandle ObservedProcess;
		ON_SCOPE_EXIT
		{
			if (ObservedProcess.IsValid())
			{
				if (FPlatformProcess::IsProcRunning(ObservedProcess))
				{
					FPlatformProcess::TerminateProc(ObservedProcess, true);
					FPlatformProcess::WaitForProcWithTimeout(ObservedProcess, 2.0, 0.01);
				}
				FPlatformProcess::CloseProc(ObservedProcess);
			}
			UE::ShellToolset::Private::TickProcessCleanup();
		};
		int32 CancellationChecks = 0;
		const FString Arguments = FString::Printf(TEXT("-NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"%s\""), *ScriptPath);
		TValueOrError<FShellExecutionResult, FString> Result = UE::ShellToolset::Private::ExecuteProcess(TEXT("powershell.exe"), Arguments, TestDirectory, 1, [&]() { return bCancel && ++CancellationChecks > 1; }, [&](FProcHandle& ProcessHandle)
		{
			ObservedProcess = FPlatformProcess::OpenProcess(::GetProcessId(ProcessHandle.Get()));
			return false;
		}, ScriptPath);
		TestTrue(TEXT("Failed termination reports an error"), Result.HasError());
		if (Result.HasError() && bCancel)
		{
			TestEqual(TEXT("Termination error"), Result.GetError(), FString(TEXT("Process did not stop after termination was requested.")));
		}
		else if (Result.HasError())
		{
			TestTrue(TEXT("Timeout details are retained"), Result.GetError().StartsWith(TEXT("Shell execution timed out after 1 ms.")));
			TestTrue(TEXT("Termination failure is retained"), Result.GetError().Contains(TEXT("\nTermination error: Process did not stop after termination was requested.")));
		}
		if (!TestTrue(TEXT("Observed child process"), ObservedProcess.IsValid()))
		{
			return false;
		}
		TestTrue(TEXT("Child remains alive after simulated termination failure"), FPlatformProcess::IsProcRunning(ObservedProcess));
		TestTrue(TEXT("Script remains owned while child is alive"), IFileManager::Get().FileExists(*ScriptPath));
		if (bCancel)
		{
			UE::ShellToolset::ShutdownAsyncExecution();
			UE::ShellToolset::InitializeAsyncExecution();
		}
		else
		{
			const double Deadline = FPlatformTime::Seconds() + 5.0;
			while (IFileManager::Get().FileExists(*ScriptPath) && FPlatformTime::Seconds() < Deadline)
			{
				UE::ShellToolset::Private::TickProcessCleanup();
				FPlatformProcess::SleepNoStats(0.01f);
			}
		}
		TestFalse(TEXT("Cleanup retries termination"), FPlatformProcess::IsProcRunning(ObservedProcess));
		TestFalse(TEXT("Cleanup deletes script after exit"), IFileManager::Get().FileExists(*ScriptPath));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunProcessEmptyExecutableTest, "AIAssistant.Toolsets.ShellToolset.RejectsEmptyExecutable", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunProcessEmptyExecutableTest::RunTest(const FString& Parameters)
{
	const UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunProcessForTest(TEXT(""), {});
	TestTrue(TEXT("Result is complete"), Result->bIsComplete);
	TestEqual(TEXT("Error"), Result->Error, FString(TEXT("Executable must not be empty.")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunProcessQuotedExecutableTest, "AIAssistant.Toolsets.ShellToolset.RejectsQuotedExecutable", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunProcessQuotedExecutableTest::RunTest(const FString& Parameters)
{
	const UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunProcessForTest(TEXT("\"powershell.exe\""), {});
	TestTrue(TEXT("Result is complete"), Result->bIsComplete);
	TestEqual(TEXT("Error"), Result->Error, FString(TEXT("Executable must not start with a quote.")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunProcessInvalidTimeoutTest, "AIAssistant.Toolsets.ShellToolset.RejectsInvalidExecutableTimeout", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunProcessInvalidTimeoutTest::RunTest(const FString& Parameters)
{
	const UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunProcessForTest(TEXT("example"), {}, TEXT(""), 0);
	TestTrue(TEXT("Result is complete"), Result->bIsComplete);
	TestEqual(TEXT("Error"), Result->Error, FString(TEXT("TimeoutMilliseconds must be greater than zero.")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunShellCommandSyntaxTest, "AIAssistant.Toolsets.ShellToolset.RunsShellSyntax", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunShellCommandSyntaxTest::RunTest(const FString& Parameters)
{
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunShellCommandForTest(TEXT("Write-Output 'hidden' > $null; Write-Output 'alpha','beta' | Select-String 'beta'; [Console]::Error.WriteLine('shell-error')"));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunShellCommandResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), [](FAutomationTestBase& Test, const FShellExecutionResult& Value)
	{
		Test.TestEqual(TEXT("Exit code"), Value.ExitCode, 0);
		Test.TestFalse(TEXT("Did not time out"), Value.bTimedOut);
		Test.TestFalse(TEXT("Output was not truncated"), Value.bStandardOutputTruncated);
		Test.TestTrue(TEXT("Pipe output"), Value.StandardOutput.Contains(TEXT("beta")));
		Test.TestFalse(TEXT("Redirected output"), Value.StandardOutput.Contains(TEXT("hidden")));
		Test.TestTrue(TEXT("Standard error"), Value.StandardError.Contains(TEXT("shell-error")));
	}}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunShellCommandRedirectEncodingTest, "AIAssistant.Toolsets.ShellToolset.WritesUTF8Redirects", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunShellCommandRedirectEncodingTest::RunTest(const FString& Parameters)
{
	const FString RedirectedPath = FPaths::ConvertRelativePathToFull(FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("ShellToolsetRedirect"), TEXT(".txt")));
	const FString Command = FString::Printf(TEXT("'alpha' > '%s'"), *RedirectedPath.Replace(TEXT("'"), TEXT("''")));
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunShellCommandForTest(Command);
	UE::ShellToolset::Tests::FRunShellCommandTestState State{TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), [RedirectedPath](FAutomationTestBase& Test, const FShellExecutionResult& Value)
	{
		TArray<uint8> Bytes;
		Test.TestEqual(TEXT("Exit code"), Value.ExitCode, 0);
		if (Test.TestTrue(TEXT("Read redirected file"), FFileHelper::LoadFileToArray(Bytes, *RedirectedPath)))
		{
			Test.TestTrue(TEXT("UTF-8 byte order mark"), Bytes.Num() >= 3 && Bytes[0] == 0xEF && Bytes[1] == 0xBB && Bytes[2] == 0xBF);
			Test.TestFalse(TEXT("No UTF-16 null bytes"), Bytes.Contains(0));
		}
	}};
	State.Cleanup = [RedirectedPath]() { IFileManager::Get().Delete(*RedirectedPath); };
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunShellCommandResult(MoveTemp(State)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunShellCommandTopLevelSyntaxTest, "AIAssistant.Toolsets.ShellToolset.PreservesTopLevelSyntax", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunShellCommandTopLevelSyntaxTest::RunTest(const FString& Parameters)
{
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunShellCommandForTest(TEXT("using namespace System.Text\n[CmdletBinding()]\nparam()\nWrite-Output ([Encoding]::UTF8.WebName)"));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunShellCommandResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), [](FAutomationTestBase& Test, const FShellExecutionResult& Value)
	{
		Test.TestEqual(TEXT("Exit code"), Value.ExitCode, 0);
		Test.TestEqual(TEXT("Top-level syntax output"), Value.StandardOutput.TrimStartAndEnd(), FString(TEXT("utf-8")));
	}}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunShellCommandScriptContextTest, "AIAssistant.Toolsets.ShellToolset.PreservesScriptContext", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunShellCommandScriptContextTest::RunTest(const FString& Parameters)
{
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunShellCommandForTest(TEXT("Write-Output ((Split-Path $PSCommandPath) -eq $PSScriptRoot); Write-Output ($MyInvocation.MyCommand.Path -eq $PSCommandPath); Write-Output ((Split-Path $MyInvocation.MyCommand.Definition) -eq $PSScriptRoot); Write-Output ($MyInvocation.MyCommand.Name -eq (Split-Path -Leaf $PSCommandPath))"));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunShellCommandResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), [](FAutomationTestBase& Test, const FShellExecutionResult& Value)
	{
		Test.TestEqual(TEXT("Exit code"), Value.ExitCode, 0);
		Test.TestTrue(TEXT("No standard error"), Value.StandardError.IsEmpty());
		Test.TestEqual(TEXT("Script context"), Value.StandardOutput.Replace(TEXT("\r"), TEXT("")).TrimStartAndEnd(), FString(TEXT("True\nTrue\nTrue\nTrue")));
	}}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunShellCommandRequiresTest, "AIAssistant.Toolsets.ShellToolset.EnforcesRequiresStatements", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunShellCommandRequiresTest::RunTest(const FString& Parameters)
{
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunShellCommandForTest(TEXT("#Requires -Version 7\nWrite-Output 'unexpected'"));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunShellCommandResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), [](FAutomationTestBase& Test, const FShellExecutionResult& Value)
	{
		Test.TestEqual(TEXT("Exit code"), Value.ExitCode, 1);
		Test.TestTrue(TEXT("No command output"), Value.StandardOutput.IsEmpty());
		Test.TestTrue(TEXT("Required version error"), Value.StandardError.Contains(TEXT("#requires")) && Value.StandardError.Contains(TEXT("PowerShell 7.0")));
	}}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunShellCommandWorkingDirectoryTest, "AIAssistant.Toolsets.ShellToolset.UsesShellWorkingDirectory", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunShellCommandWorkingDirectoryTest::RunTest(const FString& Parameters)
{
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunShellCommandForTest(TEXT("(Get-Location).Path"));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunShellCommandResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), [](FAutomationTestBase& Test, const FShellExecutionResult& Value)
	{
		FString ProjectDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
		FPaths::NormalizeDirectoryName(ProjectDirectory);
		Test.TestEqual(TEXT("Exit code"), Value.ExitCode, 0);
		Test.TestTrue(TEXT("Project working directory"), FPaths::IsSamePath(Value.StandardOutput.TrimStartAndEnd(), ProjectDirectory));
	}}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunShellCommandExitCodeTest, "AIAssistant.Toolsets.ShellToolset.ReturnsShellExitCode", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunShellCommandExitCodeTest::RunTest(const FString& Parameters)
{
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunShellCommandForTest(TEXT("exit 7"));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunShellCommandResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), [](FAutomationTestBase& Test, const FShellExecutionResult& Value)
	{
		Test.TestEqual(TEXT("Exit code"), Value.ExitCode, 7);
		Test.TestFalse(TEXT("Did not time out"), Value.bTimedOut);
	}}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunShellCommandNonTerminatingErrorExitCodeTest, "AIAssistant.Toolsets.ShellToolset.PreservesNonTerminatingErrorExitCode", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunShellCommandNonTerminatingErrorExitCodeTest::RunTest(const FString& Parameters)
{
	for (const FString& Command : { FString(TEXT("Write-Error 'expected error'")), FString(TEXT("Write-Error 'expected error' -Category ResourceUnavailable")), FString(TEXT("Write-Error 'expected error' -Category ParserError")), FString(TEXT("cmd.exe /c exit 7; Write-Error 'expected error'")), FString(TEXT("Import-Module '__MissingShellToolsetModule__'")) })
	{
		UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunShellCommandForTest(Command);
		ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunShellCommandResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), [](FAutomationTestBase& Test, const FShellExecutionResult& Value)
		{
			Test.TestEqual(TEXT("Exit code"), Value.ExitCode, 0);
			Test.TestFalse(TEXT("Standard error"), Value.StandardError.IsEmpty());
		}}));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunShellCommandStatementTerminatingErrorTest, "AIAssistant.Toolsets.ShellToolset.PreservesStatementTerminatingErrorBehavior", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunShellCommandStatementTerminatingErrorTest::RunTest(const FString& Parameters)
{
	for (const FString& Command : { FString(TEXT("[int]::Parse('x'); Write-Output 'continued'")), FString(TEXT("[IO.File]::ReadAllText([IO.Path]::Combine($PSScriptRoot, '__MissingShellToolsetFile__')); Write-Output 'continued'")), FString(TEXT("New-Object '__MissingShellToolsetType__'; Write-Output 'continued'")) })
	{
		UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunShellCommandForTest(Command);
		ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunShellCommandResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), [](FAutomationTestBase& Test, const FShellExecutionResult& Value)
		{
			Test.TestEqual(TEXT("Exit code"), Value.ExitCode, 0);
			Test.TestEqual(TEXT("Output after failed statement"), Value.StandardOutput.TrimStartAndEnd(), FString(TEXT("continued")));
			Test.TestFalse(TEXT("Statement error"), Value.StandardError.IsEmpty());
		}}));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunShellCommandTerminatingErrorTest, "AIAssistant.Toolsets.ShellToolset.PreservesTerminatingErrorBehavior", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunShellCommandTerminatingErrorTest::RunTest(const FString& Parameters)
{
	for (const FString& Command : { FString(TEXT("throw 'expected error'; Write-Output 'unexpected'")), FString(TEXT("$ErrorActionPreference = 'Stop'; Write-Error 'expected error'; Write-Output 'unexpected'")), FString(TEXT("if (")) })
	{
		UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunShellCommandForTest(Command);
		ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunShellCommandResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), [](FAutomationTestBase& Test, const FShellExecutionResult& Value)
		{
			Test.TestEqual(TEXT("Exit code"), Value.ExitCode, 1);
			Test.TestTrue(TEXT("No command output"), Value.StandardOutput.IsEmpty());
			Test.TestFalse(TEXT("Terminating error"), Value.StandardError.IsEmpty());
		}}));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunShellCommandEarlyExitTest, "AIAssistant.Toolsets.ShellToolset.HandlesEarlyExitInLargeShellScript", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunShellCommandEarlyExitTest::RunTest(const FString& Parameters)
{
	const FString Command = FString(TEXT("exit 0\n")) + FString::ChrN(1024 * 1024, TEXT('#'));
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunShellCommandForTest(Command);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunShellCommandResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), [](FAutomationTestBase& Test, const FShellExecutionResult& Value)
	{
		Test.TestEqual(TEXT("Exit code"), Value.ExitCode, 0);
	}}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunShellCommandHereStringTest, "AIAssistant.Toolsets.ShellToolset.RunsHereStringInShellCommand", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunShellCommandHereStringTest::RunTest(const FString& Parameters)
{
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunShellCommandForTest(TEXT("$value = @\"\nhello\n\"@\nWrite-Output $value"));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunShellCommandResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), [](FAutomationTestBase& Test, const FShellExecutionResult& Value)
	{
		Test.TestEqual(TEXT("Exit code"), Value.ExitCode, 0);
		Test.TestTrue(TEXT("Here string output"), Value.StandardOutput.Contains(TEXT("hello")));
	}}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunShellCommandMultiLineBlockTest, "AIAssistant.Toolsets.ShellToolset.RunsMultiLineBlockInShellCommand", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunShellCommandMultiLineBlockTest::RunTest(const FString& Parameters)
{
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunShellCommandForTest(TEXT("foreach ($index in 1..3)\n{\n\tWrite-Output \"line$index\"\n}"));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunShellCommandResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), [](FAutomationTestBase& Test, const FShellExecutionResult& Value)
	{
		Test.TestEqual(TEXT("Exit code"), Value.ExitCode, 0);
		Test.TestTrue(TEXT("First iteration"), Value.StandardOutput.Contains(TEXT("line1")));
		Test.TestTrue(TEXT("Last iteration"), Value.StandardOutput.Contains(TEXT("line3")));
	}}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunShellCommandFunctionTest, "AIAssistant.Toolsets.ShellToolset.RunsFunctionDefinitionInShellCommand", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunShellCommandFunctionTest::RunTest(const FString& Parameters)
{
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunShellCommandForTest(TEXT("function Get-Greeting\n{\n\treturn 'greetings'\n}\nWrite-Output (Get-Greeting)"));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunShellCommandResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), [](FAutomationTestBase& Test, const FShellExecutionResult& Value)
	{
		Test.TestEqual(TEXT("Exit code"), Value.ExitCode, 0);
		Test.TestTrue(TEXT("Function output"), Value.StandardOutput.Contains(TEXT("greetings")));
	}}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunShellCommandTimeoutTest, "AIAssistant.Toolsets.ShellToolset.TimesOutShellCommand", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunShellCommandTimeoutTest::RunTest(const FString& Parameters)
{
	constexpr int32 TimeoutMilliseconds = 3000;
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunShellCommandForTest(TEXT("[Console]::Out.Write('before-timeout'); [Console]::Out.Flush(); [Console]::Error.Write('before-timeout-error'); [Console]::Error.Flush(); Start-Sleep -Seconds 10"), TEXT(""), TimeoutMilliseconds);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunShellCommandResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), {}, [](FAutomationTestBase& Test, const FString& Error) { UE::ShellToolset::Tests::ValidateTimeoutError(Test, Error, TimeoutMilliseconds); }}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunShellCommandOutputLimitTest, "AIAssistant.Toolsets.ShellToolset.TruncatesShellOutput", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunShellCommandOutputLimitTest::RunTest(const FString& Parameters)
{
	UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunShellCommandForTest(TEXT("[Console]::Out.Write('x' * 1048577)"));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForRunShellCommandResult({TStrongObjectPtr<UToolCallAsyncResultShellExecution>(Result), this, FPlatformTime::Seconds(), [](FAutomationTestBase& Test, const FShellExecutionResult& Value)
	{
		Test.TestEqual(TEXT("Exit code"), Value.ExitCode, 0);
		Test.TestTrue(TEXT("Output was truncated"), Value.bStandardOutputTruncated);
		Test.TestEqual(TEXT("Captured character count"), Value.StandardOutput.Len(), 1024 * 1024);
	}}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunShellCommandEmptyCommandTest, "AIAssistant.Toolsets.ShellToolset.RejectsEmptyShellCommand", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunShellCommandEmptyCommandTest::RunTest(const FString& Parameters)
{
	const UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunShellCommandForTest(TEXT(""));
	TestTrue(TEXT("Result is complete"), Result->bIsComplete);
	TestEqual(TEXT("Error"), Result->Error, FString(TEXT("Command must not be empty.")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunShellCommandInvalidTimeoutTest, "AIAssistant.Toolsets.ShellToolset.RejectsInvalidShellTimeout", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunShellCommandInvalidTimeoutTest::RunTest(const FString& Parameters)
{
	const UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunShellCommandForTest(TEXT("echo valid"), TEXT(""), 0);
	TestTrue(TEXT("Result is complete"), Result->bIsComplete);
	TestEqual(TEXT("Error"), Result->Error, FString(TEXT("TimeoutMilliseconds must be greater than zero.")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellToolsetRunShellCommandMissingWorkingDirectoryTest, "AIAssistant.Toolsets.ShellToolset.RejectsMissingShellWorkingDirectory", UE::ShellToolset::Tests::TestFlags)

bool FShellToolsetRunShellCommandMissingWorkingDirectoryTest::RunTest(const FString& Parameters)
{
	const FString MissingDirectory(TEXT("__ShellToolsetMissingShellWorkingDirectory__"));
	const FString FullMissingDirectory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), MissingDirectory));
	const UToolCallAsyncResultShellExecution* Result = UE::ShellToolset::Tests::RunShellCommandForTest(TEXT("echo valid"), MissingDirectory);
	TestTrue(TEXT("Result is complete"), Result->bIsComplete);
	TestEqual(TEXT("Error"), Result->Error, FString::Printf(TEXT("Working directory '%s' does not exist."), *FullMissingDirectory));
	return true;
}

#endif
