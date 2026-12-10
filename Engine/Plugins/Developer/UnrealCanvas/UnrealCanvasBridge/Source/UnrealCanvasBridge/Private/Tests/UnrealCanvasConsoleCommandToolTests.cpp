// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "HAL/IConsoleManager.h"
#include "UnrealCanvasBridgeModule.h"
#include "UnrealCanvasConsoleCommandTool.h"
#include "Misc/OutputDevice.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace UE::UnrealCanvasBridge::Tests::ConsoleCommands
{
	const TCHAR* const PrintsName = TEXT("UnrealCanvas.Test.ConsoleCommand.Prints");

	/** A RunConsoleCommand answer: its JSON (empty for a refusal, which is plain text) and whether it is an error. */
	struct FCommandAnswer
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		bool bError = false;
	};

	FCommandAnswer RunCommand(const FString& Params)
	{
		TSharedPtr<FJsonObject> Request;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Params), Request);
		FUnrealCanvasRunConsoleCommandTool Tool;
		const FModelContextProtocolToolResult Result = Tool.Run(Request);
		FCommandAnswer Answer;
		Result.JsonObject->TryGetBoolField(TEXT("isError"), Answer.bError);
		const TArray<TSharedPtr<FJsonValue>>* Content = nullptr;
		FString Text;
		if (Result.JsonObject->TryGetArrayField(TEXT("content"), Content) && Content->Num() > 0)
		{
			(*Content)[0]->AsObject()->TryGetStringField(TEXT("text"), Text);
		}
		TSharedPtr<FJsonObject> Parsed;
		if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Parsed) && Parsed.IsValid())
		{
			Answer.Object = Parsed.ToSharedRef();
		}
		return Answer;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasConsoleCommandToolTest,
	"UnrealCanvas.ConsoleCommands.Run",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasConsoleCommandToolTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::ConsoleCommands;

	IConsoleManager::Get().RegisterConsoleCommand(PrintsName, TEXT("Prints its argument and logs a line."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda(
			[](const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
			{
				Ar.Log(FString::Printf(TEXT("printed %s"), Args.Num() > 0 ? *Args[0] : TEXT("nothing")));
				UE_LOGF(LogUnrealCanvasBridge, Display, "logged by the test command");
			}),
		ECVF_Default);
	ON_SCOPE_EXIT
	{
		IConsoleManager::Get().UnregisterConsoleObject(PrintsName, false);
	};

	const FCommandAnswer Ran = RunCommand(FString::Printf(TEXT("{\"command\": \"  %s hello  \"}"), PrintsName));
	TestFalse(TEXT("a command runs"), Ran.bError);
	TestTrue(TEXT("the editor recognizes it"), Ran.Object->GetBoolField(TEXT("handled")));
	TestEqual(TEXT("under the text it was asked with, trimmed"), Ran.Object->GetStringField(TEXT("command")), FString::Printf(TEXT("%s hello"), PrintsName));
	const FString Output = Ran.Object->GetStringField(TEXT("output"));
	TestTrue(TEXT("what it printed comes back"), Output.Contains(TEXT("printed hello")));
	TestTrue(TEXT("and what it logged, with its category"), Output.Contains(TEXT("LogUnrealCanvasBridge: logged by the test command")));

	const FCommandAnswer Unknown = RunCommand(TEXT("{\"command\": \"UnrealCanvas.Test.NoSuchCommand 1\"}"));
	TestFalse(TEXT("an unknown command is no error"), Unknown.bError);
	TestFalse(TEXT("but says the editor did not recognize it"), Unknown.Object->GetBoolField(TEXT("handled")));

	TestTrue(TEXT("a call with no command is refused"), RunCommand(TEXT("{}")).bError);
	TestTrue(TEXT("and one with two lines"), RunCommand(FString::Printf(TEXT("{\"command\": \"%s 1\\nstat fps\"}"), PrintsName)).bError);
	TestTrue(TEXT("and one with two commands split by |"), RunCommand(FString::Printf(TEXT("{\"command\": \"%s 1 | stat fps\"}"), PrintsName)).bError);
	TestFalse(TEXT("but a | inside quotes is part of the command"), RunCommand(FString::Printf(TEXT("{\"command\": \"%s \\\"a|b\\\"\"}"), PrintsName)).bError);
	return true;
}

#endif // WITH_AUTOMATION_TESTS
