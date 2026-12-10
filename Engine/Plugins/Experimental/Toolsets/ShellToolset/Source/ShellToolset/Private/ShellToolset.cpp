// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ShellToolset.h"

#include "ShellToolsetProcess.h"

#include "Async/Async.h"
#include "Async/TaskGraphInterfaces.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "Containers/StringConv.h"
#include "Containers/Ticker.h"
#include "HAL/CriticalSection.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Templates/ValueOrError.h"
#include "ToolsetRegistry/RaiseScriptError.h"
#include "UObject/StrongObjectPtr.h"

#include "Windows/WindowsHWrapper.h"

#include <atomic>

DEFINE_LOG_CATEGORY_STATIC(LogShellToolset, Log, All);

namespace UE::ShellToolset::Private
{
	constexpr int32 MaximumCapturedOutputBytes = 1024 * 1024;
	constexpr int32 MaximumPipeDrainReadCount = 16;
	constexpr int32 TemporaryScriptDeleteAttemptCount = 3;
	constexpr float TemporaryScriptDeleteRetrySeconds = 0.01f;
	constexpr double ProcessTerminationTimeoutSeconds = 2.0;
	constexpr float ProcessCleanupTickSeconds = 0.1f;
	constexpr double ProcessTerminationRetrySeconds = 2.0;
	constexpr double AsyncShutdownTimeoutSeconds = 5.0;

	thread_local const FString* CurrentWorkingDirectory = nullptr;

	class FTrackedShellExecution final
	{
	public:
		~FTrackedShellExecution();
		bool IsCancellationRequested() const { return bCancellationRequested.load(); }
		void RequestCancellation() { bCancellationRequested.store(true); }

	private:
		std::atomic<bool> bCancellationRequested{false};
	};

	struct FProcessResources;

	struct FTrackedShellExecutionState
	{
		FCriticalSection Lock;
		TArray<TWeakPtr<FTrackedShellExecution, ESPMode::ThreadSafe>> ActiveExecutions;
		TArray<TSharedRef<FProcessResources>> PendingProcessCleanup;
		FTSTicker::FDelegateHandle ProcessCleanupTicker;
		bool bAcceptingExecutions = false;
	};

	FTrackedShellExecutionState& GetTrackedShellExecutionState()
	{
		static FTrackedShellExecutionState State;
		return State;
	}

	FTrackedShellExecution::~FTrackedShellExecution()
	{
		FTrackedShellExecutionState& State = GetTrackedShellExecutionState();
		FScopeLock Lock(&State.Lock);
		State.ActiveExecutions.RemoveAllSwap([](const TWeakPtr<FTrackedShellExecution, ESPMode::ThreadSafe>& Execution) { return !Execution.IsValid(); }, EAllowShrinking::No);
	}

	TSharedPtr<FTrackedShellExecution, ESPMode::ThreadSafe> BeginTrackedShellExecution()
	{
		FTrackedShellExecutionState& State = GetTrackedShellExecutionState();
		FScopeLock Lock(&State.Lock);
		if (!State.bAcceptingExecutions)
		{
			return nullptr;
		}
		TSharedPtr<FTrackedShellExecution, ESPMode::ThreadSafe> Execution = MakeShared<FTrackedShellExecution, ESPMode::ThreadSafe>();
		State.ActiveExecutions.Add(Execution);
		return Execution;
	}
}

namespace UE::ShellToolset
{
	void InitializeAsyncExecution()
	{
		UE::ShellToolset::Private::FTrackedShellExecutionState& State = UE::ShellToolset::Private::GetTrackedShellExecutionState();
		FScopeLock Lock(&State.Lock);
		check(State.ActiveExecutions.IsEmpty());
		check(State.PendingProcessCleanup.IsEmpty());
		State.bAcceptingExecutions = true;
		State.ProcessCleanupTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float) { UE::ShellToolset::Private::TickProcessCleanup(); return true; }), UE::ShellToolset::Private::ProcessCleanupTickSeconds);
	}

	void ShutdownAsyncExecution()
	{
		UE::ShellToolset::Private::FTrackedShellExecutionState& State = UE::ShellToolset::Private::GetTrackedShellExecutionState();
		FTSTicker::GetCoreTicker().RemoveTicker(State.ProcessCleanupTicker);
		State.ProcessCleanupTicker.Reset();
		TArray<TSharedPtr<UE::ShellToolset::Private::FTrackedShellExecution, ESPMode::ThreadSafe>> Executions;
		{
			FScopeLock Lock(&State.Lock);
			State.bAcceptingExecutions = false;
			for (const TWeakPtr<UE::ShellToolset::Private::FTrackedShellExecution, ESPMode::ThreadSafe>& WeakExecution : State.ActiveExecutions)
			{
				if (const TSharedPtr<UE::ShellToolset::Private::FTrackedShellExecution, ESPMode::ThreadSafe> Execution = WeakExecution.Pin())
				{
					Executions.Add(Execution);
				}
			}
		}
		for (const TSharedPtr<UE::ShellToolset::Private::FTrackedShellExecution, ESPMode::ThreadSafe>& Execution : Executions)
		{
			Execution->RequestCancellation();
		}
		Executions.Reset();
		const double Deadline = FPlatformTime::Seconds() + UE::ShellToolset::Private::AsyncShutdownTimeoutSeconds;
		for (;;)
		{
			UE::ShellToolset::Private::TickProcessCleanup();
			{
				FScopeLock Lock(&State.Lock);
				if (State.ActiveExecutions.IsEmpty() && State.PendingProcessCleanup.IsEmpty())
				{
					return;
				}
			}
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			if (FPlatformTime::Seconds() >= Deadline)
			{
				UE_LOGF(LogShellToolset, Fatal, "Shell execution did not stop within %.1f seconds.", UE::ShellToolset::Private::AsyncShutdownTimeoutSeconds);
			}
			FPlatformProcess::SleepNoStats(0.001f);
		}
	}

	FScopedWorkingDirectory::FScopedWorkingDirectory(const FString& WorkingDirectory) : ScopedWorkingDirectory(WorkingDirectory), PreviousWorkingDirectory(UE::ShellToolset::Private::CurrentWorkingDirectory)
	{
		UE::ShellToolset::Private::CurrentWorkingDirectory = &ScopedWorkingDirectory;
	}

	FScopedWorkingDirectory::~FScopedWorkingDirectory()
	{
		UE::ShellToolset::Private::CurrentWorkingDirectory = PreviousWorkingDirectory;
	}

}

namespace UE::ShellToolset::Private
{
	FString GetWorkingDirectory()
	{
		return CurrentWorkingDirectory && !CurrentWorkingDirectory->IsEmpty() ? FPaths::ConvertRelativePathToFull(*CurrentWorkingDirectory) : FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	}

	FString QuoteProcessArgument(const FString& Argument)
	{
		FString Quoted(TEXT("\""));
		int32 BackslashCount = 0;
		for (const TCHAR Character : Argument)
		{
			if (Character == TEXT('\\'))
			{
				++BackslashCount;
				continue;
			}
			if (Character == TEXT('"'))
			{
				Quoted.Append(FString::ChrN(BackslashCount * 2 + 1, TEXT('\\')));
				Quoted.AppendChar(Character);
				BackslashCount = 0;
				continue;
			}
			Quoted.Append(FString::ChrN(BackslashCount, TEXT('\\')));
			BackslashCount = 0;
			Quoted.AppendChar(Character);
		}
		Quoted.Append(FString::ChrN(BackslashCount * 2, TEXT('\\')));
		Quoted.AppendChar(TEXT('"'));
		return Quoted;
	}

	FString BuildProcessArguments(const TArray<FString>& Arguments)
	{
		TArray<FString> QuotedArguments;
		QuotedArguments.Reserve(Arguments.Num());
		for (const FString& Argument : Arguments)
		{
			QuotedArguments.Add(QuoteProcessArgument(Argument));
		}
		return FString::Join(QuotedArguments, TEXT(" "));
	}

	FString MakeTimeoutError(const FShellExecutionResult& Result, int32 TimeoutMilliseconds)
	{
		return FString::Printf(TEXT("Shell execution timed out after %d ms.\nExit code: %d\nStandard output truncated: %s\nStandard error truncated: %s\nStandard output:\n%s\nStandard error:\n%s"), TimeoutMilliseconds, Result.ExitCode, Result.bStandardOutputTruncated ? TEXT("true") : TEXT("false"), Result.bStandardErrorTruncated ? TEXT("true") : TEXT("false"), *Result.StandardOutput, *Result.StandardError);
	}

	// Windows PowerShell needs a byte order mark to decode non-ASCII commands as UTF-8.
	bool TryWriteTemporaryScript(const FString& Command, FString& OutScriptPath, FString& OutError)
	{
		const FString FileName = FString::Printf(TEXT("ShellToolset-%s.ps1"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		OutScriptPath = FPaths::Combine(FPlatformProcess::UserTempDir(), FileName);
		const FTCHARToUTF8 UTF8Command(*Command);
		TArray<uint8> Bytes;
		Bytes.Reserve(UTF8Command.Length() + 3);
		Bytes.Add(0xEF);
		Bytes.Add(0xBB);
		Bytes.Add(0xBF);
		Bytes.Append(reinterpret_cast<const uint8*>(UTF8Command.Get()), UTF8Command.Length());
		if (!FFileHelper::SaveArrayToFile(Bytes, *OutScriptPath))
		{
			IFileManager::Get().Delete(*OutScriptPath, false, true, true);
			OutError = FString::Printf(TEXT("Could not write the temporary script file '%s'."), *OutScriptPath);
			return false;
		}
		return true;
	}
	struct FProcessPipe
	{
		FProcessPipe() = default;
		~FProcessPipe()
		{
			Close();
		}
		FProcessPipe(const FProcessPipe&) = delete;
		FProcessPipe& operator=(const FProcessPipe&) = delete;

		bool Create(bool bWritePipeLocal)
		{
			return FPlatformProcess::CreatePipe(Read, Write, bWritePipeLocal);
		}

		void Close()
		{
			if (Read != nullptr || Write != nullptr)
			{
				FPlatformProcess::ClosePipe(Read, Write);
				Read = nullptr;
				Write = nullptr;
			}
		}

		void* Read = nullptr;
		void* Write = nullptr;
	};

	struct FProcessResources
	{
		~FProcessResources()
		{
			if (ProcessHandle.IsValid())
			{
				FPlatformProcess::CloseProc(ProcessHandle);
			}
			if (ScriptPath.IsEmpty())
			{
				return;
			}
			bool bScriptDeleted = false;
			for (int32 Attempt = 0; Attempt < TemporaryScriptDeleteAttemptCount && !bScriptDeleted; ++Attempt)
			{
				bScriptDeleted = IFileManager::Get().Delete(*ScriptPath, false, true, true);
				if (!bScriptDeleted && Attempt + 1 < TemporaryScriptDeleteAttemptCount)
				{
					FPlatformProcess::SleepNoStats(TemporaryScriptDeleteRetrySeconds);
				}
			}
			if (!bScriptDeleted)
			{
				UE_LOGF(LogShellToolset, Warning, "Could not delete the temporary script file '%ls'.", *ScriptPath);
			}
		}

		FProcHandle ProcessHandle;
		FProcessPipe StandardOutputPipe;
		FProcessPipe StandardErrorPipe;
		FString ScriptPath;
		double NextTerminationAttempt = 0.0;
	};

	void TickProcessCleanup()
	{
		FTrackedShellExecutionState& State = GetTrackedShellExecutionState();
		TArray<TSharedRef<FProcessResources>> Processes;
		{
			FScopeLock Lock(&State.Lock);
			Swap(Processes, State.PendingProcessCleanup);
		}
		Processes.RemoveAllSwap([](const TSharedRef<FProcessResources>& Process)
		{
			if (!FPlatformProcess::IsProcRunning(Process->ProcessHandle))
			{
				return true;
			}
			const double Now = FPlatformTime::Seconds();
			if (Now >= Process->NextTerminationAttempt)
			{
				FPlatformProcess::TerminateProc(Process->ProcessHandle, true);
				Process->NextTerminationAttempt = Now + ProcessTerminationRetrySeconds;
			}
			return !FPlatformProcess::IsProcRunning(Process->ProcessHandle);
		}, EAllowShrinking::No);
		{
			FScopeLock Lock(&State.Lock);
			State.PendingProcessCleanup.Append(MoveTemp(Processes));
		}
	}

	void AppendCapturedOutput(TArray<uint8>& InOutOutput, const TArray<uint8>& NewBytes, bool& bInOutOutputTruncated)
	{
		const int32 RemainingBytes = MaximumCapturedOutputBytes - InOutOutput.Num();
		if (NewBytes.Num() > RemainingBytes)
		{
			bInOutOutputTruncated = true;
		}
		if (RemainingBytes > 0)
		{
			InOutOutput.Append(NewBytes.GetData(), FMath::Min(NewBytes.Num(), RemainingBytes));
		}
	}

	bool DrainProcessPipe(void* ReadPipe, TArray<uint8>& InOutOutput, bool& bInOutOutputTruncated)
	{
		bool bReadOutput = false;
		for (int32 ReadIndex = 0; ReadIndex < MaximumPipeDrainReadCount; ++ReadIndex)
		{
			TArray<uint8> NewBytes;
			if (!FPlatformProcess::ReadPipeToArray(ReadPipe, NewBytes) || NewBytes.IsEmpty())
			{
				return bReadOutput;
			}
			bReadOutput = true;
			AppendCapturedOutput(InOutOutput, NewBytes, bInOutOutputTruncated);
		}
		return bReadOutput;
	}

	FString DecodeProcessOutput(const TArray<uint8>& Output, bool bOutputTruncated)
	{
		if (Output.IsEmpty())
		{
			return {};
		}
		int32 UTF8ByteCount = Output.Num();
		int32 CharacterCount = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, reinterpret_cast<const ANSICHAR*>(Output.GetData()), UTF8ByteCount, nullptr, 0);
		if (bOutputTruncated)
		{
			for (int32 RemovedByteCount = 1; CharacterCount == 0 && RemovedByteCount <= 3 && RemovedByteCount < Output.Num(); ++RemovedByteCount)
			{
				UTF8ByteCount = Output.Num() - RemovedByteCount;
				CharacterCount = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, reinterpret_cast<const ANSICHAR*>(Output.GetData()), UTF8ByteCount, nullptr, 0);
			}
		}
		const uint32 CodePage = CharacterCount > 0 ? CP_UTF8 : CP_OEMCP;
		const uint32 Flags = CodePage == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0;
		const int32 ByteCount = CodePage == CP_UTF8 ? UTF8ByteCount : Output.Num();
		CharacterCount = MultiByteToWideChar(CodePage, Flags, reinterpret_cast<const ANSICHAR*>(Output.GetData()), ByteCount, nullptr, 0);
		if (CharacterCount <= 0)
		{
			return {};
		}
		FString Decoded;
		Decoded.GetCharArray().SetNumUninitialized(CharacterCount + 1);
		MultiByteToWideChar(CodePage, Flags, reinterpret_cast<const ANSICHAR*>(Output.GetData()), ByteCount, Decoded.GetCharArray().GetData(), CharacterCount);
		Decoded.GetCharArray()[CharacterCount] = TEXT('\0');
		return Decoded;
	}

	bool StopProcess(FProcHandle& ProcessHandle)
	{
		FPlatformProcess::TerminateProc(ProcessHandle, true);
		return FPlatformProcess::WaitForProcWithTimeout(ProcessHandle, ProcessTerminationTimeoutSeconds, 0.01) && !FPlatformProcess::IsProcRunning(ProcessHandle);
	}

	bool TryResolveWorkingDirectory(const FString& WorkingDirectory, FString& OutFullPath, FString& OutError)
	{
		if (!WorkingDirectory.IsEmpty() && !FPaths::IsRelative(WorkingDirectory))
		{
			OutFullPath = FPaths::ConvertRelativePathToFull(WorkingDirectory);
		}
		else
		{
			const FString DefaultWorkingDirectory = GetWorkingDirectory();
			OutFullPath = WorkingDirectory.IsEmpty() ? DefaultWorkingDirectory : FPaths::ConvertRelativePathToFull(DefaultWorkingDirectory, WorkingDirectory);
		}
		if (!IFileManager::Get().DirectoryExists(*OutFullPath))
		{
			OutError = FString::Printf(TEXT("Working directory '%s' does not exist."), *OutFullPath);
			return false;
		}
		return true;
	}

	TValueOrError<FShellExecutionResult, FString> ExecuteProcess(const FString& Executable, const FString& Arguments, const FString& WorkingDirectory, int32 TimeoutMilliseconds, TFunctionRef<bool()> IsCanceled, TFunctionRef<bool(FProcHandle&)> StopProcessFunction, FString ScriptPath)
	{
		TSharedRef<FProcessResources> Resources = MakeShared<FProcessResources>();
		Resources->ScriptPath = MoveTemp(ScriptPath);
		if (IsCanceled())
		{
			return MakeError(FString(TEXT("Process was canceled.")));
		}
		FProcessPipe& StandardOutputPipe = Resources->StandardOutputPipe;
		FProcessPipe& StandardErrorPipe = Resources->StandardErrorPipe;
		if (!StandardOutputPipe.Create(false) || !StandardErrorPipe.Create(false))
		{
			return MakeError(FString(TEXT("Could not create process pipes.")));
		}

		FProcHandle& ProcessHandle = Resources->ProcessHandle;
		ProcessHandle = FPlatformProcess::CreateProc(*Executable, *Arguments, false, true, true, nullptr, 0, *WorkingDirectory, StandardOutputPipe.Write, nullptr, StandardErrorPipe.Write);
		if (!ProcessHandle.IsValid())
		{
			return MakeError(FString::Printf(TEXT("Could not start executable '%s'."), *Executable));
		}
		FShellExecutionResult Result;
		TArray<uint8> StandardOutputBytes;
		TArray<uint8> StandardErrorBytes;
		const double Deadline = FPlatformTime::Seconds() + static_cast<double>(TimeoutMilliseconds) / 1000.0;
		bool bCanceled = false;
		bool bProcessStopped = true;
		while (FPlatformProcess::IsProcRunning(ProcessHandle))
		{
			if (IsCanceled())
			{
				bCanceled = true;
				bProcessStopped = StopProcessFunction(ProcessHandle);
				break;
			}
			DrainProcessPipe(StandardOutputPipe.Read, StandardOutputBytes, Result.bStandardOutputTruncated);
			DrainProcessPipe(StandardErrorPipe.Read, StandardErrorBytes, Result.bStandardErrorTruncated);
			if (FPlatformTime::Seconds() >= Deadline)
			{
				if (!FPlatformProcess::IsProcRunning(ProcessHandle))
				{
					break;
				}
				Result.bTimedOut = true;
				bProcessStopped = StopProcessFunction(ProcessHandle);
				break;
			}
			FPlatformProcess::Sleep(0.01f);
		}
		DrainProcessPipe(StandardOutputPipe.Read, StandardOutputBytes, Result.bStandardOutputTruncated);
		DrainProcessPipe(StandardErrorPipe.Read, StandardErrorBytes, Result.bStandardErrorTruncated);
		if (Result.bTimedOut || !bProcessStopped)
		{
			Result.ExitCode = -1;
		}
		else if (!FPlatformProcess::GetProcReturnCode(ProcessHandle, &Result.ExitCode))
		{
			Result.ExitCode = -1;
		}
		Result.StandardOutput = DecodeProcessOutput(StandardOutputBytes, Result.bStandardOutputTruncated);
		Result.StandardError = DecodeProcessOutput(StandardErrorBytes, Result.bStandardErrorTruncated);
		if (!bProcessStopped)
		{
			Resources->NextTerminationAttempt = FPlatformTime::Seconds() + ProcessTerminationRetrySeconds;
			FTrackedShellExecutionState& State = GetTrackedShellExecutionState();
			{
				FScopeLock Lock(&State.Lock);
				State.PendingProcessCleanup.Add(Resources);
			}
			if (Result.bTimedOut)
			{
				return MakeError(MakeTimeoutError(Result, TimeoutMilliseconds) + TEXT("\nTermination error: Process did not stop after termination was requested."));
			}
			return MakeError(FString(TEXT("Process did not stop after termination was requested.")));
		}
		if (bCanceled)
		{
			return MakeError(FString(TEXT("Process was canceled.")));
		}
		if (Result.bTimedOut)
		{
			return MakeError(MakeTimeoutError(Result, TimeoutMilliseconds));
		}
		return MakeValue(MoveTemp(Result));
	}

	TValueOrError<FShellExecutionResult, FString> ExecuteShellCommand(const FString& Command, const FString& WorkingDirectory, int32 TimeoutMilliseconds, TFunctionRef<bool()> IsCanceled)
	{
		const FString SystemRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("SystemRoot"));
		if (SystemRoot.IsEmpty())
		{
			return MakeError(FString(TEXT("Could not locate the Windows system directory.")));
		}
		const FString ShellExecutable = FPaths::Combine(SystemRoot, TEXT("System32"), TEXT("WindowsPowerShell"), TEXT("v1.0"), TEXT("powershell.exe"));
		FString ScriptPath;
		FString ScriptError;
		if (!TryWriteTemporaryScript(Command, ScriptPath, ScriptError))
		{
			return MakeError(MoveTemp(ScriptError));
		}
		// An enclosing try would abort scripts after statement-terminating errors.
		const FString ShellCommand = FString::Printf(TEXT("$PSDefaultParameterValues['Out-File:Encoding'] = 'utf8'; $global:LASTEXITCODE = $null; & (Get-Item -LiteralPath @'\n%s\n'@\n)\n$Succeeded = $?; if ($Succeeded) { exit 0 }; if ($Error.Count -gt 0 -and ($Error[0].Exception -is [System.Management.Automation.ParseException] -or $Error[0].Exception -is [System.Management.Automation.ScriptRequiresException])) { exit 1 }; exit $LASTEXITCODE"), *ScriptPath);
		const FString ShellArguments = BuildProcessArguments({TEXT("-NoLogo"), TEXT("-NoProfile"), TEXT("-NonInteractive"), TEXT("-ExecutionPolicy"), TEXT("Bypass"), TEXT("-Command"), ShellCommand});
		return ExecuteProcess(ShellExecutable, ShellArguments, WorkingDirectory, TimeoutMilliseconds, IsCanceled, StopProcess, MoveTemp(ScriptPath));
	}
}

bool UShellToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	return Provider->IsRestricted();
}

FString UShellToolset::GetWorkingDirectory()
{
	return UE::ShellToolset::Private::GetWorkingDirectory();
}

UToolCallAsyncResultShellExecution* UShellToolset::RunProcess(const FString& Executable, const TArray<FString>& Arguments, const FString& WorkingDirectory, int32 TimeoutMilliseconds)
{
	using namespace UE::AsyncFunctionResult;

	if (Executable.IsEmpty())
	{
		return MakeErrorResult<UToolCallAsyncResultShellExecution>(TEXT("Executable must not be empty."));
	}
	if (Executable.StartsWith(TEXT("\""), ESearchCase::CaseSensitive))
	{
		return MakeErrorResult<UToolCallAsyncResultShellExecution>(TEXT("Executable must not start with a quote."));
	}
	if (TimeoutMilliseconds <= 0)
	{
		return MakeErrorResult<UToolCallAsyncResultShellExecution>(TEXT("TimeoutMilliseconds must be greater than zero."));
	}

	FString FullWorkingDirectory;
	FString WorkingDirectoryError;
	if (!UE::ShellToolset::Private::TryResolveWorkingDirectory(WorkingDirectory, FullWorkingDirectory, WorkingDirectoryError))
	{
		return MakeErrorResult<UToolCallAsyncResultShellExecution>(WorkingDirectoryError);
	}
	TSharedPtr<UE::ShellToolset::Private::FTrackedShellExecution, ESPMode::ThreadSafe> TrackedExecution = UE::ShellToolset::Private::BeginTrackedShellExecution();
	if (!TrackedExecution.IsValid())
	{
		return MakeErrorResult<UToolCallAsyncResultShellExecution>(TEXT("Shell execution is shutting down."));
	}
	UToolCallAsyncResultShellExecution* Result = NewObject<UToolCallAsyncResultShellExecution>();
	TSharedRef<TStrongObjectPtr<UToolCallAsyncResultShellExecution>, ESPMode::ThreadSafe> StrongResult = MakeShared<TStrongObjectPtr<UToolCallAsyncResultShellExecution>, ESPMode::ThreadSafe>(Result);
	Async(EAsyncExecution::Thread, [StrongResult, TrackedExecution = MoveTemp(TrackedExecution), Executable, Arguments, FullWorkingDirectory, TimeoutMilliseconds]()
	{
		auto SetError = [StrongResult, TrackedExecution](FString Error) { AsyncTask(ENamedThreads::GameThread, [StrongResult, TrackedExecution, Error = MoveTemp(Error)]() { (*StrongResult)->SetError(Error); }); };
		const FString ProcessArguments = UE::ShellToolset::Private::BuildProcessArguments(Arguments);
		TValueOrError<FShellExecutionResult, FString> ExecutionResult = UE::ShellToolset::Private::ExecuteProcess(Executable, ProcessArguments, FullWorkingDirectory, TimeoutMilliseconds, [StrongResult, TrackedExecution]() { return (*StrongResult)->IsCanceled() || TrackedExecution->IsCancellationRequested(); });
		if (ExecutionResult.HasError())
		{
			SetError(ExecutionResult.GetError());
			return;
		}
		AsyncTask(ENamedThreads::GameThread, [StrongResult, TrackedExecution, Value = ExecutionResult.StealValue()]() { (*StrongResult)->SetValue(Value); });
	});
	return Result;
}

UToolCallAsyncResultShellExecution* UShellToolset::RunShellCommand(const FString& Command, const FString& WorkingDirectory, int32 TimeoutMilliseconds)
{
	using namespace UE::AsyncFunctionResult;

	if (Command.IsEmpty())
	{
		return MakeErrorResult<UToolCallAsyncResultShellExecution>(TEXT("Command must not be empty."));
	}
	if (TimeoutMilliseconds <= 0)
	{
		return MakeErrorResult<UToolCallAsyncResultShellExecution>(TEXT("TimeoutMilliseconds must be greater than zero."));
	}

	FString FullWorkingDirectory;
	FString WorkingDirectoryError;
	if (!UE::ShellToolset::Private::TryResolveWorkingDirectory(WorkingDirectory, FullWorkingDirectory, WorkingDirectoryError))
	{
		return MakeErrorResult<UToolCallAsyncResultShellExecution>(WorkingDirectoryError);
	}

	TSharedPtr<UE::ShellToolset::Private::FTrackedShellExecution, ESPMode::ThreadSafe> TrackedExecution = UE::ShellToolset::Private::BeginTrackedShellExecution();
	if (!TrackedExecution.IsValid())
	{
		return MakeErrorResult<UToolCallAsyncResultShellExecution>(TEXT("Shell execution is shutting down."));
	}
	UToolCallAsyncResultShellExecution* Result = NewObject<UToolCallAsyncResultShellExecution>();
	TSharedRef<TStrongObjectPtr<UToolCallAsyncResultShellExecution>, ESPMode::ThreadSafe> StrongResult = MakeShared<TStrongObjectPtr<UToolCallAsyncResultShellExecution>, ESPMode::ThreadSafe>(Result);
	Async(EAsyncExecution::Thread, [StrongResult, TrackedExecution = MoveTemp(TrackedExecution), Command, FullWorkingDirectory, TimeoutMilliseconds]()
	{
		TValueOrError<FShellExecutionResult, FString> ProcessResult = UE::ShellToolset::Private::ExecuteShellCommand(Command, FullWorkingDirectory, TimeoutMilliseconds, [StrongResult, TrackedExecution]() { return (*StrongResult)->IsCanceled() || TrackedExecution->IsCancellationRequested(); });
		if (ProcessResult.HasError())
		{
			AsyncTask(ENamedThreads::GameThread, [StrongResult, TrackedExecution, Error = ProcessResult.StealError()]() { (*StrongResult)->SetError(Error); });
			return;
		}
		AsyncTask(ENamedThreads::GameThread, [StrongResult, TrackedExecution, Value = ProcessResult.StealValue()]() { (*StrongResult)->SetValue(Value); });
	});
	return Result;
}
