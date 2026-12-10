// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Math/NumericLimits.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Optional.h"
#include "Misc/Paths.h"
#include "Misc/ScopedTemporaryDirectory.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <shellapi.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

#include "AIAssistantAgentProcess.h"
#include "AIAssistantConfig.h"
#include "Tests/AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::AIAssistant;

namespace
{
	const FString ReadyMarker(TEXT("agent-ready"));
	const FString ErrorMarker(TEXT("agent-noise"));

	// Allow time for child processes to start on a busy build machine.
	constexpr double WaitTimeoutInSeconds = 30.0;
	constexpr float WaitPollInSeconds = 0.005f;

	// The shell supplies predictable child-process behavior without an installed agent.
	FAgentConfig MakeShellAgentConfig(const FString& ShellText)
	{
		FAgentConfig AgentConfig;
#if PLATFORM_WINDOWS
		AgentConfig.Command = TEXT("cmd.exe");
		AgentConfig.Arguments = {TEXT("/c"), ShellText};
#else
		AgentConfig.Command = TEXT("/bin/sh");
		AgentConfig.Arguments = {TEXT("-c"), ShellText};
#endif
		return AgentConfig;
	}

	// Collect the agent's output until it reports an exit or the wait times out.
	TOptional<int32> ReadUntilExit(IAgentProcess& Agent, FString& OutOutput)
	{
		TArray<uint8> OutputBytes;
		TOptional<int32> ReturnCode;
		const double Deadline = FPlatformTime::Seconds() + WaitTimeoutInSeconds;
		while (!ReturnCode.IsSet() && FPlatformTime::Seconds() < Deadline)
		{
			ReturnCode = Agent.ReadOutput(TNumericLimits<int32>::Max(), OutputBytes);
			FPlatformProcess::Sleep(WaitPollInSeconds);
		}
		OutOutput = FString::ConstructFromPtrSize(
			reinterpret_cast<const UTF8CHAR*>(OutputBytes.GetData()), OutputBytes.Num());
		return ReturnCode;
	}
}

BEGIN_DEFINE_SPEC(FAIAssistantAgentProcessTest,
	"AIAssistant.Assistant.AgentProcess",
	AIAssistantTest::Flags)
END_DEFINE_SPEC(FAIAssistantAgentProcessTest)

void FAIAssistantAgentProcessTest::Define()
{
	Describe(TEXT("LaunchAgentProcess"), [this]() -> void
	{
		It(TEXT("Keeps standard error out of the output"), [this]() -> void
		{
			// Standard error in the output would corrupt the agent's protocol stream.
			TValueOrError<TSharedRef<IAgentProcess>, FString> Launched = LaunchAgentProcess(
				MakeShellAgentConfig(FString::Printf(
#if PLATFORM_WINDOWS
					TEXT("echo %s 1>&2 & echo %s"),
#else
					TEXT("echo %s 1>&2; echo %s"),
#endif
					*ErrorMarker, *ReadyMarker)));
			if (!TestTrue(TEXT("Started"), Launched.HasValue()))
			{
				return;
			}

			FString Output;
			const TOptional<int32> ReturnCode = ReadUntilExit(*Launched.GetValue(), Output);
			if (TestTrue(TEXT("Exited"), ReturnCode.IsSet()))
			{
				TestTrue(TEXT("OutputArrived"), Output.Contains(ReadyMarker));
				TestFalse(TEXT("ErrorKeptOut"), Output.Contains(ErrorMarker));
				TestEqual(TEXT("ReturnCode"), ReturnCode.GetValue(), 0);
			}
		});

		It(TEXT("Keeps the last standard error lines of an agent that exits"), [this]() -> void
		{
			// One line past the limit shows that the tail drops the oldest line, and that every
			// line has arrived when ReadOutput returns the exit code.
			const int32 NumLines = FStandardErrorTail::MaxLines + 1;
			TValueOrError<TSharedRef<IAgentProcess>, FString> Launched = LaunchAgentProcess(
				MakeShellAgentConfig(FString::Printf(
#if PLATFORM_WINDOWS
					TEXT("(for /L %%i in (1,1,%d) do @echo %s-%%i 1>&2) & exit 3"),
#else
					TEXT("i=1; while [ $i -le %d ]; do echo %s-$i 1>&2; i=$((i+1)); done; exit 3"),
#endif
					NumLines, *ErrorMarker)));
			if (!TestTrue(TEXT("Started"), Launched.HasValue()))
			{
				return;
			}

			FString Output;
			const TOptional<int32> ReturnCode = ReadUntilExit(*Launched.GetValue(), Output);
			if (!TestTrue(TEXT("Exited"), ReturnCode.IsSet()))
			{
				return;
			}
			TestEqual(TEXT("ReturnCode"), ReturnCode.GetValue(), 3);
			TArray<FString> Lines;
			Launched.GetValue()->GetStandardErrorTail().ParseIntoArrayLines(Lines);
			if (TestEqual(TEXT("NumLines"), Lines.Num(), FStandardErrorTail::MaxLines))
			{
				// cmd.exe echoes the space that precedes the redirection.
				TestEqual(
					TEXT("OldestLine"),
					Lines[0].TrimEnd(), FString::Printf(TEXT("%s-2"), *ErrorMarker));
				TestEqual(
					TEXT("NewestLine"),
					Lines.Last().TrimEnd(), FString::Printf(TEXT("%s-%d"), *ErrorMarker, NumLines));
			}
		});

		It(TEXT("Ends an agent that is still running when closed"), [this]() -> void
		{
			// The agent waits for a line of input that never comes.
			TValueOrError<TSharedRef<IAgentProcess>, FString> Launched = LaunchAgentProcess(
#if PLATFORM_WINDOWS
				MakeShellAgentConfig(TEXT("set /p Line=")));
#else
				MakeShellAgentConfig(TEXT("read Line")));
#endif
			if (!TestTrue(TEXT("Started"), Launched.HasValue()))
			{
				return;
			}

			Launched.GetValue()->Close();

			FString Output;
			const TOptional<int32> ReturnCode = ReadUntilExit(*Launched.GetValue(), Output);
			if (TestTrue(TEXT("Exited"), ReturnCode.IsSet()))
			{
				TestEqual(TEXT("ReturnCode"), ReturnCode.GetValue(), -1);
			}
		});

#if PLATFORM_WINDOWS
		It(TEXT("Passes arguments with spaces to a batch file"), [this]() -> void
		{
			// npm installs agents as .cmd launchers, which cmd.exe parses again.
			const UE::FScopedTemporaryDirectory TemporaryDirectory;
			FAgentConfig AgentConfig;
			AgentConfig.Command = FPaths::ConvertRelativePathToFull(
				FPaths::Combine(TemporaryDirectory.GetPath(), TEXT("agent.cmd")));
			FPaths::MakePlatformFilename(AgentConfig.Command);
			AgentConfig.Arguments = {TEXT("agent ready")};
			if (!TestTrue(
					TEXT("WroteBatchFile"),
					FFileHelper::SaveStringToFile(
						TEXT("@echo off\r\necho [%~1]\r\n"), *AgentConfig.Command)))
			{
				return;
			}

			TValueOrError<TSharedRef<IAgentProcess>, FString> Launched =
				LaunchAgentProcess(AgentConfig);
			if (!TestTrue(TEXT("Started"), Launched.HasValue()))
			{
				return;
			}

			FString Output;
			if (TestTrue(TEXT("Exited"), ReadUntilExit(*Launched.GetValue(), Output).IsSet()))
			{
				TestTrue(TEXT("ArgumentIntact"), Output.Contains(TEXT("[agent ready]")));
			}
		});

		It(TEXT("Refuses an argument that cmd.exe would interpret for a batch file"), [this]() -> void
		{
			// cmd.exe would end the argument at the ampersand and run the rest as a command.
			FAgentConfig AgentConfig;
			AgentConfig.Command = TEXT("C:\\Agents\\agent.CMD");
			AgentConfig.Arguments = {TEXT("--serve"), TEXT("--url=https://localhost/?a=1&b=2")};

			TValueOrError<TSharedRef<IAgentProcess>, FString> Launched =
				LaunchAgentProcess(AgentConfig);

			if (TestTrue(TEXT("Refused"), Launched.HasError()))
			{
				TestTrue(
					TEXT("LaunchErrorNamesTheArgument"),
					Launched.GetError().Contains(TEXT("Argument 2")));
			}
		});

		It(TEXT("Ends a descendant whose parent has exited when closed"), [this]() -> void
		{
			// The middle shell exits at once, so only the job can find the grandchild. The first
			// ping lets the job take the agent before it starts anything.
			TValueOrError<TSharedRef<IAgentProcess>, FString> Launched = LaunchAgentProcess(
				MakeShellAgentConfig(TEXT("ping -n 2 127.0.0.1 > nul & ")
					TEXT("start /b cmd /c start /b ")
					TEXT("powershell -NoProfile -Command $PID; Start-Sleep 45 & ")
					TEXT("ping -n 60 127.0.0.1 > nul")));
			if (!TestTrue(TEXT("Started"), Launched.HasValue()))
			{
				return;
			}

			TArray<uint8> OutputBytes;
			FString Output;
			const double Deadline = FPlatformTime::Seconds() + WaitTimeoutInSeconds;
			while (!Output.Contains(TEXT("\n")) && FPlatformTime::Seconds() < Deadline)
			{
				Launched.GetValue()->ReadOutput(TNumericLimits<int32>::Max(), OutputBytes);
				Output = FString::ConstructFromPtrSize(
					reinterpret_cast<const UTF8CHAR*>(OutputBytes.GetData()), OutputBytes.Num());
				FPlatformProcess::Sleep(WaitPollInSeconds);
			}
			const uint32 GrandchildId = FCString::Atoi(*Output.TrimStartAndEnd());
			if (!TestNotEqual(TEXT("GrandchildId"), GrandchildId, 0u))
			{
				return;
			}

			Launched.GetValue()->Close();

			const double EndDeadline = FPlatformTime::Seconds() + WaitTimeoutInSeconds;
			while (FPlatformProcess::IsApplicationRunning(GrandchildId) &&
				FPlatformTime::Seconds() < EndDeadline)
			{
				FPlatformProcess::Sleep(WaitPollInSeconds);
			}
			if (!TestFalse(
					TEXT("GrandchildEnded"), FPlatformProcess::IsApplicationRunning(GrandchildId)))
			{
				// Without the job the grandchild outlives the test.
				FProcHandle Grandchild = FPlatformProcess::OpenProcess(GrandchildId);
				FPlatformProcess::TerminateProc(Grandchild);
				FPlatformProcess::CloseProc(Grandchild);
			}
		});
#else
		It(TEXT("Refuses an argument holding a double quote"), [this]() -> void
		{
			TValueOrError<TSharedRef<IAgentProcess>, FString> Launched =
				LaunchAgentProcess(MakeShellAgentConfig(TEXT("echo \"x\"")));

			if (TestTrue(TEXT("Refused"), Launched.HasError()))
			{
				TestTrue(
					TEXT("LaunchErrorNamesTheArgument"),
					Launched.GetError().Contains(TEXT("Argument 2")));
			}
		});
#endif
	});

	Describe(TEXT("FStandardErrorTail"), [this]() -> void
	{
		It(TEXT("Drops the oldest lines past the character limit and keeps the newest line"), [this]() -> void
		{
			FStandardErrorTail Tail;
			const FString HalfLimit =
				FString::ChrN(FStandardErrorTail::MaxCharacters / 2, TEXT('a'));
			Tail.Add(TEXT("oldest"));
			Tail.Add(HalfLimit);
			Tail.Add(HalfLimit);
			TestEqual(TEXT("LinesAtTheLimit"), Tail.ToString(), HalfLimit + TEXT("\n") + HalfLimit);

			const FString OverLimit =
				FString::ChrN(FStandardErrorTail::MaxCharacters + 1, TEXT('b'));
			Tail.Add(OverLimit);
			TestEqual(TEXT("NewestLineAlone"), Tail.ToString(), OverLimit);
		});
	});

#if PLATFORM_WINDOWS
	Describe(TEXT("BuildQuotedCommandLine"), [this]() -> void
	{
		It(TEXT("Splits back into the same arguments under the Windows parser"), [this]() -> void
		{
			const TArray<FString> Arguments = {
				TEXT("plain"),
				TEXT(""),
				TEXT("with space"),
				TEXT("tab\there"),
				TEXT("trailing\\"),
				TEXT("a\\\"b"),
				TEXT("quote\"inside"),
				TEXT("C:\\Program Files\\Server\\"),
				TEXT("\\\\server\\share"),
			};
			// CreateProc puts the quoted program ahead of the parameters.
			const FString CommandLine =
				TEXT("\"server.exe\" ") + BuildQuotedCommandLine(Arguments);
			int32 NumParsed = 0;
			LPWSTR* Parsed = ::CommandLineToArgvW(*CommandLine, &NumParsed);
			if (!TestNotNull(TEXT("Parsed"), Parsed))
			{
				return;
			}
			TArray<FString> Actual;
			for (int32 Index = 1; Index < NumParsed; ++Index)
			{
				Actual.Add(Parsed[Index]);
			}
			::LocalFree(Parsed);

			TestEqual(TEXT("Arguments"), Actual, Arguments);
		});
	});
#endif
}

#endif  // WITH_DEV_AUTOMATION_TESTS
