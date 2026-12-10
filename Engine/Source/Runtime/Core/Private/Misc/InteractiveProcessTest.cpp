// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include <atomic>

#include "Async/Async.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/StringConv.h"
#include "Containers/UnrealString.h"
#include "HAL/CriticalSection.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Math/NumericLimits.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/InteractiveProcess.h"
#include "Misc/InteractiveProcessOutputQueue.h"
#include "Misc/Optional.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::Private::InteractiveProcessTest
{
	// Child processes need a desktop platform.
	const auto TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	const FString MissingProgram(TEXT("interactive-process-program-that-is-not-installed"));
	const FString ReadyMarker(TEXT("process-ready"));
	const FString ErrorMarker(TEXT("process-error"));
	const FString SecondErrorMarker(TEXT("process-error-2"));
	const FString EchoPrefix(TEXT("got:"));
	const FString WrittenLine(TEXT("ping-42"));
	const FString SecondWrittenLine(TEXT("pong-43"));
	const int32 ChosenReturnCode = 3;
	// Far more than a pipe buffers on any platform, so a write of this many bytes to a process
	// that is not reading blocks.
	const int32 MorePipeThanFits = 1024 * 1024;

	// Allow time for child processes to start on a busy build machine.
	constexpr double WaitTimeoutInSeconds = 30.0;
	constexpr float WaitPollInSeconds = 0.005f;

	// How long a test watches for something it expects never to arrive.
	constexpr float SettleInSeconds = 0.5f;

	// Use a small output limit to exercise backpressure during a short reader stall.
	constexpr int32 MaxBacklogBytes = 64 * 1024;
	constexpr float StallInSeconds = 1.0f;

	// The shell supplies predictable child-process behavior without an installed program.
	FString ShellCommand()
	{
#if PLATFORM_WINDOWS
		return TEXT("cmd.exe");
#else
		return TEXT("/bin/sh");
#endif
	}

	// ShellText must not contain double quotes. Windows delayed expansion reads variables set
	// earlier in the same command line.
	FString ShellParams(const FString& ShellText)
	{
#if PLATFORM_WINDOWS
		return FString::Printf(TEXT("/v:on /c \"%s\""), *ShellText);
#else
		return FString::Printf(TEXT("-c \"%s\""), *ShellText);
#endif
	}

	FString WriteTextWithoutNewlineThenExitShellText(const FString& Text, int32 ReturnCode)
	{
#if PLATFORM_WINDOWS
		return FString::Printf(TEXT("<nul set /p =%s& exit %d"), *Text, ReturnCode);
#else
		return FString::Printf(TEXT("printf %s; exit %d"), *Text, ReturnCode);
#endif
	}

	// Writes First, then Second about a second later, and ends.
	FString WriteTwoLinesApartShellText(const FString& First, const FString& Second)
	{
#if PLATFORM_WINDOWS
		return FString::Printf(TEXT("echo %s& ping -n 2 127.0.0.1 > nul & echo %s"), *First, *Second);
#else
		return FString::Printf(TEXT("echo %s; sleep 1; echo %s"), *First, *Second);
#endif
	}

	FString WriteTextThenExitShellText(const FString& Text, int32 ReturnCode)
	{
#if PLATFORM_WINDOWS
		return FString::Printf(TEXT("echo %s& exit %d"), *Text, ReturnCode);
#else
		return FString::Printf(TEXT("echo %s; exit %d"), *Text, ReturnCode);
#endif
	}

	// Reads one line from standard input and writes it back with EchoPrefix in front of it.
	FString EchoLineBackShellText()
	{
#if PLATFORM_WINDOWS
		return FString::Printf(TEXT("set /p Line= & echo %s!Line!"), *EchoPrefix);
#else
		return FString::Printf(TEXT("read Line; echo %s$Line"), *EchoPrefix);
#endif
	}

	// Announces itself, then waits on a line of input that the test never sends.
	FString WaitForeverShellText()
	{
#if PLATFORM_WINDOWS
		return FString::Printf(TEXT("echo %s & set /p Line="), *ReadyMarker);
#else
		return FString::Printf(TEXT("echo %s; read Line"), *ReadyMarker);
#endif
	}

	// Writes ErrorText to standard error, then Text to standard output, and ends.
	FString WriteErrorThenTextShellText(const FString& ErrorText, const FString& Text)
	{
#if PLATFORM_WINDOWS
		return FString::Printf(TEXT("echo %s 1>&2 & echo %s"), *ErrorText, *Text);
#else
		return FString::Printf(TEXT("echo %s 1>&2; echo %s"), *ErrorText, *Text);
#endif
	}

#if PLATFORM_UNIX
	// The shell loop ignores SIGTERM without leaving a separate sleep process to clean up.
	FString IgnoreTerminationShellText()
	{
		return FString::Printf(TEXT("trap '' TERM; echo %s; while :; do :; done"), *ReadyMarker);
	}
#endif

	FString WriteTwoErrorLinesShellText(const FString& First, const FString& Second)
	{
#if PLATFORM_WINDOWS
		return FString::Printf(TEXT("(echo %s& echo %s) 1>&2"), *First, *Second);
#else
		return FString::Printf(TEXT("echo %s 1>&2; echo %s 1>&2"), *First, *Second);
#endif
	}

	FString WriteWorkingDirectoryShellText()
	{
#if PLATFORM_WINDOWS
		return TEXT("cd");
#else
		return TEXT("pwd");
#endif
	}

	// Include the line ending and keep each command within cmd.exe's 8191-character limit.
	constexpr int32 LineLength = 8000;
#if PLATFORM_WINDOWS
	constexpr int32 LineBytes = LineLength + 2;
#else
	constexpr int32 LineBytes = LineLength + 1;
#endif

	constexpr int32 MaxErrorLineLength = 4 * 1024;

	// Long enough for WriteTwoLinesApartShellText to finish.
	constexpr float TwoLinesApartInSeconds = 3.0f;

	// Lines the stalled process writes, about 2 MiB.
	constexpr int32 NumBacklogLines = 256;

	FString WriteLinesShellText(int32 NumLines)
	{
		const FString Line = FString::ChrN(LineLength, TEXT('x'));
#if PLATFORM_WINDOWS
		return FString::Printf(TEXT("for /l %%i in (1,1,%d) do @echo %s"), NumLines, *Line);
#else
		return FString::Printf(
			TEXT("i=0; while [ $i -lt %d ]; do echo %s; i=$((i+1)); done"), NumLines, *Line);
#endif
	}

	// Announces itself, then runs for a minute without reading its input.
	FString IgnoreInputShellText()
	{
#if PLATFORM_WINDOWS
		return FString::Printf(TEXT("echo %s & ping -n 60 127.0.0.1 > nul"), *ReadyMarker);
#else
		return FString::Printf(TEXT("echo %s; sleep 60"), *ReadyMarker);
#endif
	}

#if PLATFORM_WINDOWS
	// Starts a grandchild that ignores its inherited input for 45 seconds. The grandchild's parent
	// exits at once, so a search by parent process ID cannot find the grandchild. The shell then
	// announces itself and waits.
	FString EscapedDescendantShellText()
	{
		return FString::Printf(
			TEXT("start /b cmd /c start /b ping -n 45 127.0.0.1 > nul & ping -n 2 127.0.0.1 > nul & ")
			TEXT("echo %s & ping -n 60 127.0.0.1 > nul"),
			*ReadyMarker);
	}
#endif

	FInteractiveProcessSettings QueuedSettings(int32 MaxQueuedOutputBytes = FInteractiveProcessSettings().MaxQueuedOutputBytes)
	{
		FInteractiveProcessSettings Settings;
		Settings.bQueueOutput = true;
		Settings.MaxQueuedOutputBytes = MaxQueuedOutputBytes;
		return Settings;
	}

	bool WaitFor(TFunctionRef<bool()> Condition)
	{
		const double Deadline = FPlatformTime::Seconds() + WaitTimeoutInSeconds;
		while (FPlatformTime::Seconds() < Deadline)
		{
			if (Condition())
			{
				return true;
			}
			FPlatformProcess::Sleep(WaitPollInSeconds);
		}
		return Condition();
	}

	// Destroy on a worker thread so a blocked destructor fails the test without blocking the runner.
	bool DestroyOffGameThread(TSharedPtr<FInteractiveProcess>&& Process)
	{
		const TSharedRef<std::atomic<bool>> bDestroyed = MakeShared<std::atomic<bool>>(false);
		Async(EAsyncExecution::Thread, [Process = MoveTemp(Process), bDestroyed]() mutable
		{
			Process.Reset();
			*bDestroyed = true;
		});
		return WaitFor([&bDestroyed]() -> bool { return bDestroyed->load(); });
	}

	// Collects what the reader thread passes to a callback, so it outlives the test body.
	struct FLines
	{
		FCriticalSection Mutex;
		TArray<FString> Lines;

		void Add(const FString& Line)
		{
			FScopeLock Lock(&Mutex);
			Lines.Add(Line);
		}

		TArray<FString> Get()
		{
			FScopeLock Lock(&Mutex);
			return Lines;
		}
	};

	class FLaunchedProcess
	{
	public:
		explicit FLaunchedProcess(const FString& ShellText, const FInteractiveProcessSettings& Settings = QueuedSettings())
			: FLaunchedProcess(ShellCommand(), ShellParams(ShellText), Settings)
		{
		}

		FLaunchedProcess(const FString& Program, const FString& Params, const FInteractiveProcessSettings& Settings)
			: Process(MakeShared<FInteractiveProcess>(Program, Params, Settings))
		{
			bLaunched = Process->Launch();
		}

		// Terminate the input line so the shell's line reader can return.
		bool WriteLine(const FString& Text)
		{
			const FString Line = Text + TEXT("\r\n");
			const auto LineUtf8 = StringCast<UTF8CHAR>(*Line, Line.Len());
			return Process->Write(TConstArrayView<uint8>(
				reinterpret_cast<const uint8*>(LineUtf8.Get()), LineUtf8.Length()));
		}

		// Send NumBytes bytes to the process, with no line ending.
		bool WriteBytes(int32 NumBytes)
		{
			TArray<uint8> Bytes;
			Bytes.Init('x', NumBytes);
			return Process->Write(Bytes);
		}

		FString OutputText()
		{
			ReadAll();
			if (OutputBytes.IsEmpty())
			{
				return FString();
			}
			return FString::ConstructFromPtrSize(
				reinterpret_cast<const UTF8CHAR*>(OutputBytes.GetData()), OutputBytes.Num());
		}

		// The process's return code, once it has ended and its output has been read.
		TOptional<int32> Exit()
		{
			ReadAll();
			return ReturnCode;
		}

		bool WaitForExit()
		{
			return WaitFor([this]() -> bool { return Exit().IsSet(); });
		}

		bool WaitUntilReady()
		{
			return WaitFor([this]() -> bool { return OutputText().Contains(ReadyMarker); });
		}

		void ReadAll()
		{
			const TOptional<int32> ReadReturnCode =
				Process->ReadOutput(TNumericLimits<int32>::Max(), OutputBytes);
			if (ReadReturnCode.IsSet())
			{
				ReturnCode = ReadReturnCode;
			}
		}

		TSharedPtr<FInteractiveProcess> Process;
		bool bLaunched = false;
		TArray<uint8> OutputBytes;
		TOptional<int32> ReturnCode;
	};

#if PLATFORM_WINDOWS
	// Has the shell write Bytes and the line ending of cmd.exe to standard error, and returns the
	// lines OnErrorLine received, joined by line feeds. Returns nothing when the shell did not run.
	FString WriteBytesToStandardError(const TArray<uint8>& Bytes)
	{
		TArray<uint8> FileBytes = Bytes;
		FileBytes.Append({'\r', '\n'});

		// The shell reads the bytes from its working directory, so its command line needs no quoted path.
		const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::Combine(
			FPaths::AutomationTransientDir(),
			FString::Printf(TEXT("InteractiveProcess-%s"), *FGuid::NewGuid().ToString())));
		const TSharedRef<FLines> ErrorLines = MakeShared<FLines>();
		FInteractiveProcessSettings Settings = QueuedSettings();
		Settings.WorkingDirectory = Directory;
		Settings.OnErrorLine = [ErrorLines](const FString& Line) -> void { ErrorLines->Add(Line); };
		bool bWritten = false;
		if (FFileHelper::SaveArrayToFile(FileBytes, *FPaths::Combine(Directory, TEXT("bytes.txt"))))
		{
			FLaunchedProcess Launched(TEXT("type bytes.txt 1>&2"), Settings);
			bWritten = Launched.bLaunched && Launched.WaitForExit();
		}
		IFileManager::Get().DeleteDirectory(*Directory, false, true);
		return bWritten ? FString::Join(ErrorLines->Get(), TEXT("\n")) : FString();
	}

	// Decodes Bytes with the OEM code page, whichever one the machine uses.
	FString DecodeWithOemCodePage(const TArray<uint8>& Bytes)
	{
		TArray<WIDECHAR> Characters;
		Characters.SetNumUninitialized(Bytes.Num());
		const int32 NumCharacters = ::MultiByteToWideChar(
			CP_OEMCP, 0, reinterpret_cast<const char*>(Bytes.GetData()), Bytes.Num(), Characters.GetData(), Characters.Num());
		return FString::ConstructFromPtrSize(Characters.GetData(), NumCharacters);
	}
#endif
}

BEGIN_DEFINE_SPEC(FInteractiveProcessTest, "System.Core.Misc.InteractiveProcess", UE::Private::InteractiveProcessTest::TestFlags)
END_DEFINE_SPEC(FInteractiveProcessTest)

void FInteractiveProcessTest::Define()
{
	using namespace UE::Private::InteractiveProcessTest;

	Describe(TEXT("Launch"), [this]() -> void
	{
		It(TEXT("Refuses a process with no program"), [this]() -> void
		{
			AddExpectedMessage(TEXT("no program"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
			FLaunchedProcess Launched{FString(), FString(), FInteractiveProcessSettings()};

			TestFalse(TEXT("Started"), Launched.bLaunched);
		});

		It(TEXT("Reports a program that does not run as an error"), [this]() -> void
		{
#if PLATFORM_UNIX
			// The engine logs the failed spawn as an error of its own on Linux.
			AddExpectedMessage(TEXT("posix_spawnp() failed"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
#endif
			AddExpectedMessage(FString::Printf(TEXT("Could not start \"%s\""), *MissingProgram), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
			FLaunchedProcess Launched(MissingProgram, FString(), FInteractiveProcessSettings());

			TestFalse(TEXT("Started"), Launched.bLaunched);
		});

		It(TEXT("Refuses a program in quotes"), [this]() -> void
		{
			AddExpectedMessage(TEXT("quotes"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
			FLaunchedProcess Launched(TEXT("\"") + ShellCommand() + TEXT("\""), FString(), FInteractiveProcessSettings());

			TestFalse(TEXT("Started"), Launched.bLaunched);
		});

		It(TEXT("Starts in the working directory it is given"), [this]() -> void
		{
			// A unique name shows up in the output whatever form of the path the shell prints.
			const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::Combine(
				FPaths::AutomationTransientDir(),
				FString::Printf(TEXT("InteractiveProcess-%s"), *FGuid::NewGuid().ToString())));
			if (!TestTrue(TEXT("Created"), IFileManager::Get().MakeDirectory(*Directory, true)))
			{
				return;
			}
			FInteractiveProcessSettings Settings = QueuedSettings();
			Settings.WorkingDirectory = Directory;
			FLaunchedProcess Launched(WriteWorkingDirectoryShellText(), Settings);
			if (TestTrue(TEXT("Started"), Launched.bLaunched) && TestTrue(TEXT("Exited"), Launched.WaitForExit()))
			{
				// FUnixPlatformProcess::CreateProc ignores the working directory, so Linux checks only the launch.
#if !PLATFORM_UNIX
				TestTrue(TEXT("StartedThere"), Launched.OutputText().Contains(FPaths::GetCleanFilename(Directory)));
#endif
			}
			IFileManager::Get().DeleteDirectory(*Directory, false, true);
		});
	});

	Describe(TEXT("OnOutput"), [this]() -> void
	{
		It(TEXT("Receives whole lines that span several pipe reads"), [this]() -> void
		{
			const TSharedRef<FLines> Lines = MakeShared<FLines>();
			const TSharedRef<std::atomic<int32>> ReturnCode = MakeShared<std::atomic<int32>>(TNumericLimits<int32>::Min());
			FInteractiveProcess Process(ShellCommand(), ShellParams(WriteLinesShellText(NumBacklogLines)), FInteractiveProcessSettings());
			Process.OnOutput().BindLambda([Lines](const FString& Line) -> void { Lines->Add(Line); });
			Process.OnCompleted().BindLambda([ReturnCode](int32 Code, bool) -> void { *ReturnCode = Code; });
			if (!TestTrue(TEXT("Started"), Process.Launch()) ||
				!TestTrue(TEXT("Completed"), WaitFor([&ReturnCode]() -> bool { return *ReturnCode != TNumericLimits<int32>::Min(); })))
			{
				return;
			}

			TestEqual(TEXT("ReturnCode"), ReturnCode->load(), 0);
			const TArray<FString> Received = Lines->Get();
			TestEqual(TEXT("NumLines"), Received.Num(), NumBacklogLines);
			for (const FString& Line : Received)
			{
				if (!TestEqual(TEXT("LineLength"), Line.Len(), LineLength))
				{
					break;
				}
			}
		});

		It(TEXT("Receives the output the process produced on its way out"), [this]() -> void
		{
			const TSharedRef<FLines> Lines = MakeShared<FLines>();
			const TSharedRef<std::atomic<bool>> bCompleted = MakeShared<std::atomic<bool>>(false);
			const TSharedRef<std::atomic<bool>> bRunningWhenCompleted = MakeShared<std::atomic<bool>>(true);
			FInteractiveProcess Process(ShellCommand(), ShellParams(WriteTextWithoutNewlineThenExitShellText(ReadyMarker, ChosenReturnCode)), FInteractiveProcessSettings());
			Process.OnOutput().BindLambda([Lines](const FString& Line) -> void { Lines->Add(Line); });
			Process.OnCompleted().BindLambda([&Process, bCompleted, bRunningWhenCompleted](int32, bool) -> void
			{
				*bRunningWhenCompleted = Process.IsRunning();
				*bCompleted = true;
			});
			if (!TestTrue(TEXT("Started"), Process.Launch()) ||
				!TestTrue(TEXT("Completed"), WaitFor([&bCompleted]() -> bool { return bCompleted->load(); })))
			{
				return;
			}

			TestEqual(TEXT("Lines"), Lines->Get(), TArray<FString>{ReadyMarker});
			TestEqual(TEXT("ReturnCode"), Process.GetReturnCode(), ChosenReturnCode);
			TestFalse(TEXT("RunningWhenCompleted"), bRunningWhenCompleted->load());
		});
	});

	Describe(TEXT("ReadOutput"), [this]() -> void
	{
		It(TEXT("Delivers output that waited for queue space when the process ended"), [this]() -> void
		{
			// The first line fills a one-byte queue, so the second stays in the pipe until a read.
			FLaunchedProcess Launched(WriteTwoLinesApartShellText(ReadyMarker, WrittenLine), QueuedSettings(1));
			if (!TestTrue(TEXT("Started"), Launched.bLaunched))
			{
				return;
			}
			FPlatformProcess::Sleep(TwoLinesApartInSeconds);

			if (TestTrue(TEXT("Exited"), Launched.WaitForExit()))
			{
				TestTrue(TEXT("LastLineArrived"), Launched.OutputText().Contains(WrittenLine));
			}
		});

		It(TEXT("Holds a process that is ahead of the caller, then delivers all of it"), [this]() -> void
		{
			// Pause reads while the shell writes more than the queue threshold, then consume output.
			FLaunchedProcess Launched(WriteLinesShellText(NumBacklogLines), QueuedSettings(MaxBacklogBytes));
			if (!TestTrue(TEXT("Started"), Launched.bLaunched))
			{
				return;
			}
			FPlatformProcess::Sleep(StallInSeconds);

			Launched.ReadAll();
			const int32 NumHeldBytes = Launched.OutputBytes.Num();
			TestTrue(TEXT("HeldSomething"), NumHeldBytes > 0);
			// A pipe read can exceed the queue threshold.
			TestTrue(TEXT("HeldNoMoreThanTheLimit"), NumHeldBytes <= MaxBacklogBytes * 2);

			if (!TestTrue(TEXT("Exited"), Launched.WaitForExit()))
			{
				return;
			}
			TestEqual(TEXT("ReturnCode"), Launched.Exit().GetValue(), 0);
			TestEqual(TEXT("NumBytes"), Launched.OutputBytes.Num(), NumBacklogLines * LineBytes);
		});
	});

	Describe(TEXT("Write"), [this]() -> void
	{
		It(TEXT("Reaches the process's standard input"), [this]() -> void
		{
			FLaunchedProcess Launched(EchoLineBackShellText());
			if (!TestTrue(TEXT("Started"), Launched.bLaunched) || !TestTrue(TEXT("Written"), Launched.WriteLine(WrittenLine)))
			{
				return;
			}

			const FString Expected = EchoPrefix + WrittenLine;
			TestTrue(TEXT("EchoedBack"), WaitFor([&Launched, &Expected]() -> bool { return Launched.OutputText().Contains(Expected); }));
		});

		It(TEXT("Delivers a message sent before the launch"), [this]() -> void
		{
			FInteractiveProcess Process(ShellCommand(), ShellParams(EchoLineBackShellText()), QueuedSettings());
			Process.SendWhenReady(WrittenLine);
			// Shows whether the first message ended its line.
			Process.SendWhenReady(SecondWrittenLine);
			if (!TestTrue(TEXT("Started"), Process.Launch()))
			{
				return;
			}

			const FString Expected = EchoPrefix + WrittenLine;
			TArray<uint8> Bytes;
			const bool bEchoed = WaitFor([&Process, &Bytes, &Expected]() -> bool
			{
				(void)Process.ReadOutput(TNumericLimits<int32>::Max(), Bytes);
				TArray<FString> Lines;
				if (!Bytes.IsEmpty())
				{
					FString::ConstructFromPtrSize(reinterpret_cast<const UTF8CHAR*>(Bytes.GetData()), Bytes.Num()).ParseIntoArrayLines(Lines);
				}
				return Lines.Contains(Expected);
			});
			TestTrue(TEXT("EchoedBack"), bEchoed);
		});

		It(TEXT("Cancels a process that stops reading its input once too many bytes are waiting"), [this]() -> void
		{
			FLaunchedProcess Launched(IgnoreInputShellText());
			if (!TestTrue(TEXT("Started"), Launched.bLaunched) || !TestTrue(TEXT("Running"), Launched.WaitUntilReady()))
			{
				return;
			}

			AddExpectedMessage(TEXT("would pass the limit"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
			const int32 NumWritesToOverflow = FInteractiveProcess::MaxPendingWriteBytes / MorePipeThanFits + 4;
			bool bRefused = false;
			int32 NumAcceptedBytes = 0;
			for (int32 Attempt = 0; Attempt < NumWritesToOverflow && !bRefused; ++Attempt)
			{
				bRefused = !Launched.WriteBytes(MorePipeThanFits);
				NumAcceptedBytes += bRefused ? 0 : MorePipeThanFits;
			}
			if (!TestTrue(TEXT("Refused"), bRefused))
			{
				return;
			}
			// The limit includes the bytes the writer is still sending.
			TestTrue(TEXT("AcceptedNoMoreThanTheLimit"), NumAcceptedBytes <= FInteractiveProcess::MaxPendingWriteBytes);

			if (TestTrue(TEXT("ExitReported"), Launched.WaitForExit()))
			{
				TestEqual(TEXT("ReturnCode"), Launched.Exit().GetValue(), -1);
			}
			TestTrue(TEXT("Destroyed"), DestroyOffGameThread(MoveTemp(Launched.Process)));
		});
	});

	Describe(TEXT("Exit"), [this]() -> void
	{
		It(TEXT("Reports the return code the process ended with"), [this]() -> void
		{
			FLaunchedProcess Launched(WriteTextThenExitShellText(ReadyMarker, ChosenReturnCode));
			if (!TestTrue(TEXT("Started"), Launched.bLaunched) || !TestTrue(TEXT("Exited"), Launched.WaitForExit()))
			{
				return;
			}

			TestTrue(TEXT("OutputArrived"), Launched.OutputText().Contains(ReadyMarker));
			TestEqual(TEXT("ReturnCode"), Launched.Exit().GetValue(), ChosenReturnCode);
			TestEqual(TEXT("GetReturnCode"), Launched.Process->GetReturnCode(), ChosenReturnCode);
			TestFalse(TEXT("AcceptsWrites"), Launched.WriteLine(WrittenLine));
		});
	});

	Describe(TEXT("Cancel"), [this]() -> void
	{
		for (const bool bEndDescendantsWithOwner : {true, false})
		{
			It(bEndDescendantsWithOwner ? TEXT("Ends a running process in a job") : TEXT("Ends a running process outside a job"),
				[this, bEndDescendantsWithOwner]() -> void
			{
				FInteractiveProcessSettings Settings = QueuedSettings();
				Settings.bEndDescendantsWithOwner = bEndDescendantsWithOwner;
				FLaunchedProcess Launched(WaitForeverShellText(), Settings);
				const TSharedRef<std::atomic<bool>> bCanceled = MakeShared<std::atomic<bool>>(false);
				Launched.Process->OnCanceled().BindLambda([bCanceled]() -> void { *bCanceled = true; });
				if (!TestTrue(TEXT("Started"), Launched.bLaunched) || !TestTrue(TEXT("Running"), Launched.WaitUntilReady()))
				{
					return;
				}

				Launched.Process->Cancel(true);

				TestFalse(TEXT("AcceptsWrites"), Launched.WriteLine(WrittenLine));
				if (!TestTrue(TEXT("Ended"), Launched.WaitForExit()))
				{
					return;
				}
				TestEqual(TEXT("ReturnCode"), Launched.Exit().GetValue(), -1);
				TestTrue(TEXT("OnCanceled"), WaitFor([&bCanceled]() -> bool { return bCanceled->load(); }));
				// Check the process only once the reader is done with its handle.
				FProcHandle Handle = Launched.Process->GetProcessHandle();
				TestTrue(TEXT("ProcessEnded"), WaitFor([&Launched, &Handle]() -> bool
				{
					return !Launched.Process->IsRunning() && !FPlatformProcess::IsProcRunning(Handle);
				}));
			});
		}

		It(TEXT("Lets the destructor return while a write to the process is blocked"), [this]() -> void
		{
			FLaunchedProcess Launched(IgnoreInputShellText());
			if (!TestTrue(TEXT("Started"), Launched.bLaunched) || !TestTrue(TEXT("Running"), Launched.WaitUntilReady()) ||
				!TestTrue(TEXT("Written"), Launched.WriteBytes(MorePipeThanFits)))
			{
				return;
			}
			FPlatformProcess::Sleep(SettleInSeconds);

			TestTrue(TEXT("Destroyed"), DestroyOffGameThread(MoveTemp(Launched.Process)));
		});

#if PLATFORM_WINDOWS
		It(TEXT("Lets the destructor return while a descendant outside the process tree blocks a write"), [this]() -> void
		{
			// The escaped grandchild keeps stdin open longer than DestroyOffGameThread waits.
			// This tests cancellation of the blocked write while that grandchild remains alive.
			FLaunchedProcess Launched(EscapedDescendantShellText());
			if (!TestTrue(TEXT("Started"), Launched.bLaunched) || !TestTrue(TEXT("Running"), Launched.WaitUntilReady()) ||
				!TestTrue(TEXT("Written"), Launched.WriteBytes(MorePipeThanFits)))
			{
				return;
			}
			FPlatformProcess::Sleep(SettleInSeconds);

			TestTrue(TEXT("Destroyed"), DestroyOffGameThread(MoveTemp(Launched.Process)));
		});
#endif

#if PLATFORM_UNIX
		It(TEXT("Lets the destructor return while the process ignores SIGTERM"), [this]() -> void
		{
			FLaunchedProcess Launched(IgnoreTerminationShellText());
			if (!TestTrue(TEXT("Started"), Launched.bLaunched) || !TestTrue(TEXT("Running"), Launched.WaitUntilReady()))
			{
				return;
			}

			TestTrue(TEXT("Destroyed"), DestroyOffGameThread(MoveTemp(Launched.Process)));
		});
#endif

		It(TEXT("Lets the destructor return while the process's output waits for a reader"), [this]() -> void
		{
			FLaunchedProcess Launched(WriteLinesShellText(NumBacklogLines), QueuedSettings(MaxBacklogBytes));
			if (!TestTrue(TEXT("Started"), Launched.bLaunched))
			{
				return;
			}
			FPlatformProcess::Sleep(StallInSeconds);

			TestTrue(TEXT("Destroyed"), DestroyOffGameThread(MoveTemp(Launched.Process)));
		});
	});

	Describe(TEXT("StandardError"), [this]() -> void
	{
		It(TEXT("Is kept out of the output"), [this]() -> void
		{
			FInteractiveProcessSettings Settings = QueuedSettings();
			Settings.OnErrorLine = [](const FString&) -> void {};
			FLaunchedProcess Launched(WriteErrorThenTextShellText(ErrorMarker, ReadyMarker), Settings);
			if (!TestTrue(TEXT("Started"), Launched.bLaunched) || !TestTrue(TEXT("Exited"), Launched.WaitForExit()))
			{
				return;
			}

			const FString Output = Launched.OutputText();
			TestTrue(TEXT("OutputArrived"), Output.Contains(ReadyMarker));
			TestFalse(TEXT("ErrorInOutput"), Output.Contains(ErrorMarker));
		});

		It(TEXT("Shares OnOutput with standard output when OnErrorLine is unset"), [this]() -> void
		{
			const TSharedRef<FLines> Lines = MakeShared<FLines>();
			const TSharedRef<std::atomic<bool>> bCompleted = MakeShared<std::atomic<bool>>(false);
			FInteractiveProcess Process(ShellCommand(), ShellParams(WriteErrorThenTextShellText(ErrorMarker, ReadyMarker)), true);
			Process.OnOutput().BindLambda([Lines](const FString& Line) -> void { Lines->Add(Line); });
			Process.OnCompleted().BindLambda([bCompleted](int32, bool) -> void { *bCompleted = true; });
			if (!TestTrue(TEXT("Started"), Process.Launch()) ||
				!TestTrue(TEXT("Completed"), WaitFor([&bCompleted]() -> bool { return bCompleted->load(); })))
			{
				return;
			}

			const FString Output = FString::Join(Lines->Get(), TEXT("\n"));
			TestTrue(TEXT("ErrorArrived"), Output.Contains(ErrorMarker));
			TestTrue(TEXT("OutputArrived"), Output.Contains(ReadyMarker));
		});

		It(TEXT("Cuts a long line at 4 KiB"), [this]() -> void
		{
			const TSharedRef<FLines> ErrorLines = MakeShared<FLines>();
			FInteractiveProcessSettings Settings = QueuedSettings();
			Settings.OnErrorLine = [ErrorLines](const FString& Line) -> void { ErrorLines->Add(Line); };
			FLaunchedProcess Launched(FString::Printf(TEXT("(%s) 1>&2"), *WriteLinesShellText(1)), Settings);
			if (!TestTrue(TEXT("Started"), Launched.bLaunched) || !TestTrue(TEXT("Exited"), Launched.WaitForExit()))
			{
				return;
			}

			TestEqual(TEXT("Lines"), ErrorLines->Get(), TArray<FString>{FString::ChrN(MaxErrorLineLength, TEXT('x'))});
		});

		It(TEXT("Reaches OnErrorLine one line at a time"), [this]() -> void
		{
			const TSharedRef<FLines> ErrorLines = MakeShared<FLines>();
			FInteractiveProcessSettings Settings = QueuedSettings();
			Settings.OnErrorLine = [ErrorLines](const FString& Line) -> void { ErrorLines->Add(Line); };
			FLaunchedProcess Launched(WriteTwoErrorLinesShellText(ErrorMarker, SecondErrorMarker), Settings);
			if (!TestTrue(TEXT("Started"), Launched.bLaunched) || !TestTrue(TEXT("Exited"), Launched.WaitForExit()))
			{
				return;
			}

			TestEqual(TEXT("Lines"), ErrorLines->Get(), TArray<FString>{ErrorMarker, SecondErrorMarker});
		});

#if PLATFORM_WINDOWS
		It(TEXT("Decodes a UTF-8 line as UTF-8"), [this]() -> void
		{
			const FString Line = WriteBytesToStandardError({'c', 'a', 'f', 0xC3, 0xA9});

			TestEqualSensitive(TEXT("Line"), Line, TEXT("caf\u00E9"));
		});

		It(TEXT("Decodes a line that is not UTF-8 with the OEM code page"), [this]() -> void
		{
			// The last two bytes continue a UTF-8 character that nothing starts. They are also
			// printable in the single-byte and the double-byte OEM code pages.
			const TArray<uint8> Bytes = {'c', 'a', 'f', 0xB0, 0xA1};

			const FString Line = WriteBytesToStandardError(Bytes);

			TestEqualSensitive(TEXT("Line"), Line, DecodeWithOemCodePage(Bytes));
		});

		It(TEXT("Decodes a line at the 4 KiB limit that is not UTF-8 with the OEM code page"), [this]() -> void
		{
			// The last two bytes continue a UTF-8 character that nothing starts, so the limit cut no character.
			TArray<uint8> Bytes;
			Bytes.Init('x', MaxErrorLineLength);
			Bytes[MaxErrorLineLength - 2] = 0xB0;
			Bytes[MaxErrorLineLength - 1] = 0xA1;

			const FString Line = WriteBytesToStandardError(Bytes);

			TestEqualSensitive(TEXT("Line"), Line, DecodeWithOemCodePage(Bytes));
		});

		It(TEXT("Decodes a UTF-8 line as UTF-8 when the 4 KiB limit cuts its last character"), [this]() -> void
		{
			// The line starts and ends with a two-byte character, and the limit falls between the
			// two bytes of the last one.
			TArray<uint8> Bytes;
			Bytes.Init('x', MaxErrorLineLength + 1);
			Bytes[0] = Bytes[MaxErrorLineLength - 1] = 0xC3;
			Bytes[1] = Bytes[MaxErrorLineLength] = 0xA9;

			const FString Line = WriteBytesToStandardError(Bytes);

			TestEqualSensitive(TEXT("LineStart"), Line.Left(2), TEXT("\u00E9x"));
		});
#endif
	});

	Describe(TEXT("OutputQueue"), [this]() -> void
	{
		using UE::Private::FInteractiveProcessOutputQueue;

		It(TEXT("Reads no more than asked for, oldest first"), [this]() -> void
		{
			FInteractiveProcessOutputQueue Queue(TNumericLimits<int32>::Max());
			Queue.Append(TArray<uint8>{'a', 'b', 'c'});
			Queue.Append(TArray<uint8>{'d'});

			TArray<uint8> First;
			Queue.Read(3, First);
			TArray<uint8> Second;
			Queue.Read(3, Second);

			TestTrue(TEXT("First"), First == TArray<uint8>{'a', 'b', 'c'});
			TestTrue(TEXT("Second"), Second == TArray<uint8>{'d'});
		});

		It(TEXT("Returns the exit only once everything queued has been read"), [this]() -> void
		{
			FInteractiveProcessOutputQueue Queue(TNumericLimits<int32>::Max());
			Queue.Append(TArray<uint8>{'a', 'b'});
			Queue.RecordExit(ChosenReturnCode);

			TArray<uint8> Bytes;
			TestFalse(TEXT("ExitedWithBytesLeft"), Queue.Read(1, Bytes).IsSet());
			const TOptional<int32> ExitCode = Queue.Read(1, Bytes);
			if (TestTrue(TEXT("ExitedOnceRead"), ExitCode.IsSet()))
			{
				TestEqual(TEXT("ExitCode"), ExitCode.GetValue(), ChosenReturnCode);
			}
		});

		It(TEXT("Has room until it holds the limit, and again once some is read"), [this]() -> void
		{
			FInteractiveProcessOutputQueue Queue(2);
			Queue.Append(TArray<uint8>{'x'});
			TestTrue(TEXT("RoomBelowLimit"), Queue.HasRoom());
			Queue.Append(TArray<uint8>{'y'});
			TestFalse(TEXT("RoomAtLimit"), Queue.HasRoom());

			TArray<uint8> Bytes;
			Queue.Read(1, Bytes);
			TestTrue(TEXT("RoomOnceRead"), Queue.HasRoom());
		});

		It(TEXT("Treats a limit below one as one"), [this]() -> void
		{
			FInteractiveProcessOutputQueue Queue(0);
			TestTrue(TEXT("RoomWhenEmpty"), Queue.HasRoom());
			Queue.Append(TArray<uint8>{'x'});
			TestFalse(TEXT("RoomAtOne"), Queue.HasRoom());
		});

		It(TEXT("Keeps order across reads that compact it"), [this]() -> void
		{
			// Reads of up to 3 bytes against appends of 2 trigger compaction with bytes still queued.
			FInteractiveProcessOutputQueue Queue(TNumericLimits<int32>::Max());
			TArray<uint8> Expected;
			TArray<uint8> Actual;
			for (uint8 Byte = 0; Byte < 200; ++Byte)
			{
				Queue.Append(TArray<uint8>{Byte, static_cast<uint8>(Byte + 1)});
				Expected.Append({Byte, static_cast<uint8>(Byte + 1)});
				Queue.Read(Byte % 4, Actual);
			}
			Queue.Read(TNumericLimits<int32>::Max(), Actual);

			TestTrue(TEXT("InOrder"), Actual == Expected);
		});

		It(TEXT("Reads nothing for a negative size"), [this]() -> void
		{
			FInteractiveProcessOutputQueue Queue(TNumericLimits<int32>::Max());
			Queue.Append(TArray<uint8>{'a', 'b'});

			TArray<uint8> Bytes;
			Queue.Read(-1, Bytes);
			Queue.Read(TNumericLimits<int32>::Max(), Bytes);

			TestTrue(TEXT("Unchanged"), Bytes == TArray<uint8>{'a', 'b'});
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
