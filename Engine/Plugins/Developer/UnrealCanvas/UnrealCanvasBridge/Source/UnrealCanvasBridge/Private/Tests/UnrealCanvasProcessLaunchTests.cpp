// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Dom/JsonValue.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Install/UnrealCanvasInstaller.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UnrealCanvasProcessLaunch.h"

namespace UE::UnrealCanvasBridge::Tests::ProcessLaunch
{
	/** Arguments the server launch passes, and the ones quoting got wrong on some platform. */
	TArray<FString> HardArguments()
	{
		return {
			TEXT("--port"),
			TEXT("0"),
			TEXT("https://artifacts.example.com/artifactory/catalog"),
			TEXT("C:\\Users\\Jane Doe\\Catalog\\"),
			TEXT("C:\\Catalog\\"),
			TEXT("/Users/jane/My  Catalog"),
			TEXT("a\"b"),
			TEXT("a\\\"b"),
			TEXT(" leading space"),
			TEXT("it's"),
			TEXT(""),
		};
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasProcessLaunchWindowsQuoting,
	"UnrealCanvas.ProcessLaunch.WindowsQuoting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasProcessLaunchWindowsQuoting::RunTest(const FString& Parameters)
{
	using UE::UnrealCanvasBridge::Private::QuoteWindowsArgument;

	TestEqualSensitive(TEXT("a plain word stays bare"), QuoteWindowsArgument(TEXT("--port")), TEXT("--port"));
	TestEqualSensitive(TEXT("a backslash is literal outside quotes"), QuoteWindowsArgument(TEXT("C:\\Catalog\\")), TEXT("C:\\Catalog\\"));
	TestEqualSensitive(TEXT("a space quotes it"), QuoteWindowsArgument(TEXT("C:\\Jane Doe")), TEXT("\"C:\\Jane Doe\""));
	TestEqualSensitive(TEXT("a trailing backslash is doubled before the closing quote"),
		QuoteWindowsArgument(TEXT("C:\\Jane Doe\\")), TEXT("\"C:\\Jane Doe\\\\\""));
	TestEqualSensitive(TEXT("a quote is escaped"), QuoteWindowsArgument(TEXT("a\"b")), TEXT("\"a\\\"b\""));
	TestEqualSensitive(TEXT("backslashes before a quote are doubled, then the quote escaped"),
		QuoteWindowsArgument(TEXT("a\\\"b")), TEXT("\"a\\\\\\\"b\""));
	TestEqualSensitive(TEXT("empty is a pair of quotes"), QuoteWindowsArgument(TEXT("")), TEXT("\"\""));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasProcessLaunchPosixSurvival,
	"UnrealCanvas.ProcessLaunch.PosixSurvival",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasProcessLaunchPosixSurvival::RunTest(const FString& Parameters)
{
	using UE::UnrealCanvasBridge::Private::SurvivesPosixCommandLine;

	TestTrue(TEXT("a URL"), SurvivesPosixCommandLine(TEXT("https://artifacts.example.com/artifactory/catalog")));
	TestTrue(TEXT("single spaces"), SurvivesPosixCommandLine(TEXT("/Users/jane/Unreal Projects/Game")));
	TestTrue(TEXT("empty"), SurvivesPosixCommandLine(TEXT("")));
	TestFalse(TEXT("two spaces in a row"), SurvivesPosixCommandLine(TEXT("/Users/jane/My  Catalog")));
	TestFalse(TEXT("a quote"), SurvivesPosixCommandLine(TEXT("a\"b")));
	TestFalse(TEXT("a leading space"), SurvivesPosixCommandLine(TEXT(" a")));
	TestFalse(TEXT("a trailing space"), SurvivesPosixCommandLine(TEXT("a ")));
	TestFalse(TEXT("a tab"), SurvivesPosixCommandLine(TEXT("a\tb")));
	TestFalse(TEXT("a newline"), SurvivesPosixCommandLine(TEXT("a\nb")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasProcessLaunchPosixScript,
	"UnrealCanvas.ProcessLaunch.PosixScript",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasProcessLaunchPosixScript::RunTest(const FString& Parameters)
{
	const TArray<FString> Arguments = { TEXT("--plugins-catalog"), TEXT("/Users/jane/My  Catalog"), TEXT("it's"), TEXT("") };
	TestEqualSensitive(TEXT("the script runs the server in the shell's process with every word single-quoted"),
		UE::UnrealCanvasBridge::Private::MakePosixLaunchScript(TEXT("/opt/Canvas Server"), Arguments),
		TEXT("exec '/opt/Canvas Server' '--plugins-catalog' '/Users/jane/My  Catalog' 'it'\\''s' ''\n"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasProcessLaunchArgumentsArriveAsWritten,
	"UnrealCanvas.ProcessLaunch.ArgumentsArriveAsWritten",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasProcessLaunchArgumentsArriveAsWritten::RunTest(const FString& Parameters)
{
	// A real child reads them with its own platform's rules: the MSVC runtime on Windows, the
	// argv the launch script execs with on Mac and Linux.
	const FString Python = UE::UnrealCanvasBridge::FUnrealCanvasInstaller::GetBundledPythonPath();
	if (Python.IsEmpty())
	{
		AddInfo(TEXT("Skipped: this engine has no bundled Python to read the arguments back."));
		return true;
	}

	const TArray<FString> Expected = UE::UnrealCanvasBridge::Tests::ProcessLaunch::HardArguments();
	TArray<FString> Arguments = { TEXT("-c"), TEXT("import json,sys;print(json.dumps(sys.argv[1:]))") };
	Arguments.Append(Expected);

	void* ReadPipe = nullptr;
	void* WritePipe = nullptr;
	if (!TestTrue(TEXT("pipe created"), FPlatformProcess::CreatePipe(ReadPipe, WritePipe)))
	{
		return false;
	}

	FProcHandle Process = UE::UnrealCanvasBridge::Private::CreateProcWithArguments(
		Python, Arguments, nullptr, WritePipe, WritePipe);
	if (!TestTrue(TEXT("child launched"), Process.IsValid()))
	{
		FPlatformProcess::ClosePipe(ReadPipe, WritePipe);
		return false;
	}

	FString Output;
	const double Deadline = FPlatformTime::Seconds() + 30.0;
	while (FPlatformProcess::IsProcRunning(Process) && FPlatformTime::Seconds() < Deadline)
	{
		Output += FPlatformProcess::ReadPipe(ReadPipe);
		FPlatformProcess::Sleep(0.01f);
	}
	if (FPlatformProcess::IsProcRunning(Process))
	{
		FPlatformProcess::TerminateProc(Process);
	}
	Output += FPlatformProcess::ReadPipe(ReadPipe);
	FPlatformProcess::CloseProc(Process);
	FPlatformProcess::ClosePipe(ReadPipe, WritePipe);

	TArray<TSharedPtr<FJsonValue>> Received;
	if (!TestTrue(FString::Printf(TEXT("the child printed its arguments as JSON: %s"), *Output),
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Output), Received)))
	{
		return false;
	}

	if (TestEqual(TEXT("as many arguments as were passed"), Received.Num(), Expected.Num()))
	{
		for (int32 Index = 0; Index < Expected.Num(); ++Index)
		{
			TestEqualSensitive(FString::Printf(TEXT("argument %d"), Index), Received[Index]->AsString(), Expected[Index]);
		}
	}
	return true;
}

#endif
