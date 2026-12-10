// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/IConsoleManager.h"
#include "UnrealCanvasConsoleVariableTools.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace UE::UnrealCanvasBridge::Tests::ConsoleVariables
{
	const TCHAR* const IntName = TEXT("UnrealCanvas.Test.ConsoleTools.Frames");
	const TCHAR* const ReadOnlyName = TEXT("UnrealCanvas.Test.ConsoleTools.Locked");
	const TCHAR* const CommandName = TEXT("UnrealCanvas.Test.ConsoleTools.Reset");
	const TCHAR* const ShowFlagName = TEXT("UnrealCanvas.Test.ShowFlag.Bits");
	const TCHAR* const FloatName = TEXT("UnrealCanvas.Test.ConsoleScale");

	TSharedPtr<FJsonObject> Json(const FString& Text)
	{
		TSharedPtr<FJsonObject> Object;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Object);
		return Object;
	}

	/** A tool's answer: its text, and whether it is an error. */
	struct FAnswer
	{
		FString Text;
		bool bError = false;

		/** The answer's JSON. A refusal is plain text and reads as an empty object, so the checks after an unexpected
		 *  refusal fail instead of crashing the run. */
		TSharedRef<FJsonObject> Object() const
		{
			const TSharedPtr<FJsonObject> Parsed = Json(Text);
			return Parsed.IsValid() ? Parsed.ToSharedRef() : MakeShared<FJsonObject>();
		}
	};

	FAnswer Run(IModelContextProtocolTool& Tool, const FString& Params)
	{
		const FModelContextProtocolToolResult Result = Tool.Run(Json(Params));
		FAnswer Answer;
		Result.JsonObject->TryGetBoolField(TEXT("isError"), Answer.bError);
		const TArray<TSharedPtr<FJsonValue>>* Content = nullptr;
		if (Result.JsonObject->TryGetArrayField(TEXT("content"), Content) && Content->Num() > 0)
		{
			(*Content)[0]->AsObject()->TryGetStringField(TEXT("text"), Answer.Text);
		}
		return Answer;
	}

	/** The names in a SearchConsoleVariables answer, in order. */
	TArray<FString> MatchNames(const FAnswer& Answer)
	{
		TArray<FString> Names;
		// Held: Matches points into it.
		const TSharedRef<FJsonObject> Object = Answer.Object();
		const TArray<TSharedPtr<FJsonValue>>* Matches = nullptr;
		if (Object->TryGetArrayField(TEXT("matches"), Matches))
		{
			for (const TSharedPtr<FJsonValue>& Match : *Matches)
			{
				Names.Add(Match->AsObject()->GetStringField(TEXT("name")));
			}
		}
		return Names;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasConsoleVariablesRankNames,
	"UnrealCanvas.ConsoleVariables.RankNames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasConsoleVariablesRankNames::RunTest(const FString& Parameters)
{
	using UE::UnrealCanvasBridge::ConsoleVariables::RankNames;

	const TArray<FString> Names = {TEXT("r.ScreenPercentage"), TEXT("t.MaxFPS"), TEXT("r.MaxAnisotropy"), TEXT("t.MaxFPSInEditor"), TEXT("stat")};
	TestEqual(TEXT("names starting with the text come first, then those containing it, each in order, ignoring case"),
		RankNames(Names, TEXT("t.max")), TArray<FString>({TEXT("t.MaxFPS"), TEXT("t.MaxFPSInEditor")}));
	TestEqual(TEXT("a part in the middle of a name matches too"),
		RankNames(Names, TEXT("max")), TArray<FString>({TEXT("r.MaxAnisotropy"), TEXT("t.MaxFPS"), TEXT("t.MaxFPSInEditor")}));
	TestEqual(TEXT("starting names before containing ones"),
		RankNames({TEXT("a.Stat"), TEXT("stat"), TEXT("Stats.Unit")}, TEXT("stat")), TArray<FString>({TEXT("stat"), TEXT("Stats.Unit"), TEXT("a.Stat")}));
	TestEqual(TEXT("an empty text matches every name, in order"), RankNames(Names, FString()).Num(), Names.Num());
	TestTrue(TEXT("a text no name holds matches none"), RankNames(Names, TEXT("nothing")).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasConsoleVariablesTools,
	"UnrealCanvas.ConsoleVariables.Tools",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasConsoleVariablesTools::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::ConsoleVariables;

	IConsoleManager& Console = IConsoleManager::Get();
	uint8 ForceOffMask = 0;
	uint8 ForceOnMask = 0;
	Console.RegisterConsoleVariable(IntName, 30, TEXT("Frames the test asks for.\nA second line of help."), ECVF_Default);
	Console.RegisterConsoleVariable(ReadOnlyName, 1, TEXT("Set only at startup."), ECVF_ReadOnly);
	Console.RegisterConsoleCommand(CommandName, TEXT("Resets the test."), ECVF_Default);
	Console.RegisterConsoleVariableBitRef(ShowFlagName, TEXT("Bits"), 0, &ForceOffMask, &ForceOnMask, TEXT("A show flag."), ECVF_Default);
	Console.RegisterConsoleVariable(FloatName, 1.0f, TEXT("A scale."), ECVF_Default);
	ON_SCOPE_EXIT
	{
		IConsoleManager::Get().UnregisterConsoleObject(IntName, false);
		IConsoleManager::Get().UnregisterConsoleObject(ReadOnlyName, false);
		IConsoleManager::Get().UnregisterConsoleObject(CommandName, false);
		IConsoleManager::Get().UnregisterConsoleObject(ShowFlagName, false);
		IConsoleManager::Get().UnregisterConsoleObject(FloatName, false);
	};

	FUnrealCanvasSearchConsoleVariablesTool Search;
	FUnrealCanvasGetConsoleVariableTool Get;
	FUnrealCanvasSetConsoleVariableTool Set;

	const FAnswer Found = Run(Search, TEXT("{\"query\": \"unrealcanvas.test.consoletools\"}"));
	TestFalse(TEXT("a search answers"), Found.bError);
	TestEqual(TEXT("it finds the variables and the command, in order"), MatchNames(Found),
		TArray<FString>({IntName, ReadOnlyName, CommandName}));
	TestEqual(TEXT("without commands it finds the variables alone"),
		MatchNames(Run(Search, TEXT("{\"query\": \"unrealcanvas.test.consoletools\", \"include_commands\": false}"))),
		TArray<FString>({IntName, ReadOnlyName}));
	const FAnswer Limited = Run(Search, TEXT("{\"query\": \"unrealcanvas.test.consoletools\", \"limit\": 1}"));
	TestEqual(TEXT("limit cuts the list"), MatchNames(Limited).Num(), 1);
	TestTrue(TEXT("and says so"), Limited.Object()->GetBoolField(TEXT("truncated")));
	TestEqual(TEXT("total counts every match"), static_cast<int32>(Limited.Object()->GetNumberField(TEXT("total"))), 3);

	const FAnswer Read = Run(Get, FString::Printf(TEXT("{\"name\": \"%s\"}"), *FString(IntName).ToLower()));
	TestFalse(TEXT("a variable reads, whatever case it is named in"), Read.bError);
	TestEqual(TEXT("under the name the editor spells"), Read.Object()->GetStringField(TEXT("name")), FString(IntName));
	TestEqual(TEXT("with its value"), Read.Object()->GetStringField(TEXT("value")), FString(TEXT("30")));
	TestEqual(TEXT("type"), Read.Object()->GetStringField(TEXT("type")), FString(TEXT("int")));
	TestEqual(TEXT("default"), Read.Object()->GetStringField(TEXT("default")), FString(TEXT("30")));
	TestTrue(TEXT("and its whole help"), Read.Object()->GetStringField(TEXT("help")).Contains(TEXT("A second line")));

	const FAnswer Changed = Run(Set, FString::Printf(TEXT("{\"name\": \"%s\", \"value\": 60}"), IntName));
	TestFalse(TEXT("a variable sets"), Changed.bError);
	TestEqual(TEXT("it says what it was"), Changed.Object()->GetStringField(TEXT("previous")), FString(TEXT("30")));
	TestEqual(TEXT("and reads back the new value"), Changed.Object()->GetStringField(TEXT("value")), FString(TEXT("60")));
	TestEqual(TEXT("set by the console"), Changed.Object()->GetStringField(TEXT("setBy")), FString(TEXT("Console")));
	TestFalse(TEXT("with no note when it holds what was asked"), Changed.Object()->HasField(TEXT("note")));
	TestEqual(TEXT("the editor holds it"), Console.FindConsoleVariable(IntName)->GetInt(), 60);

	const FAnswer Rounded = Run(Set, FString::Printf(TEXT("{\"name\": \"%s\", \"value\": 2.5}"), IntName));
	TestTrue(TEXT("a value the variable's type changes is noted"), Rounded.Object()->HasField(TEXT("note")));

	const FAnswer Flag = Run(Get, FString::Printf(TEXT("{\"name\": \"%s\"}"), ShowFlagName));
	TestEqual(TEXT("a show flag, which reports no type of its own, reads as the int it holds"), Flag.Object()->GetStringField(TEXT("type")), FString(TEXT("int")));
	TestEqual(TEXT("2 while it is not enforced"), Flag.Object()->GetStringField(TEXT("value")), FString(TEXT("2")));
	const FAnswer FlagOn = Run(Set, FString::Printf(TEXT("{\"name\": \"%s\", \"value\": true}"), ShowFlagName));
	TestEqual(TEXT("and sets as an int"), FlagOn.Object()->GetStringField(TEXT("value")), FString(TEXT("1")));
	TestFalse(TEXT("with no note"), FlagOn.Object()->HasField(TEXT("note")));
	TestTrue(TEXT("forcing the flag on"), (ForceOnMask & 1) != 0);

	const FAnswer Small = Run(Set, FString::Printf(TEXT("{\"name\": \"%s\", \"value\": 0.0000001}"), FloatName));
	TestFalse(TEXT("a small number keeps its digits"), Small.Object()->HasField(TEXT("note")));
	TestTrue(TEXT("and the variable holds it"), FMath::IsNearlyEqual(Console.FindConsoleVariable(FloatName)->GetFloat(), 1.0e-7f, 1.0e-9f));
	Run(Set, FString::Printf(TEXT("{\"name\": \"%s\", \"value\": 0.3333333}"), FloatName));
	TestTrue(TEXT("and a fraction all the digits a float holds"), FMath::IsNearlyEqual(Console.FindConsoleVariable(FloatName)->GetFloat(), 0.3333333f, 1.0e-7f));

	const FString LongName = FString::ChrN(5000, TEXT('x'));
	const FAnswer Long = Run(Get, FString::Printf(TEXT("{\"name\": \"%s\"}"), *LongName));
	TestTrue(TEXT("a very long unknown name is refused"), Long.bError);
	TestFalse(TEXT("without a spelling search"), Long.Text.Contains(TEXT("Did you mean")));

	const FAnswer Locked = Run(Set, FString::Printf(TEXT("{\"name\": \"%s\", \"value\": 0}"), ReadOnlyName));
	TestTrue(TEXT("a read-only variable is refused"), Locked.bError && Locked.Text.Contains(TEXT("read-only")));
	TestEqual(TEXT("and keeps its value"), Console.FindConsoleVariable(ReadOnlyName)->GetInt(), 1);

	const FAnswer Unknown = Run(Get, TEXT("{\"name\": \"UnrealCanvas.Test.ConsoleTools.Frame\"}"));
	TestTrue(TEXT("an unknown name is refused"), Unknown.bError);
	TestTrue(TEXT("with the names like it"), Unknown.Text.Contains(IntName));
	const FAnswer Misspelled = Run(Get, TEXT("{\"name\": \"UnrealCanvas.Test.ConsoleTools.Frmaes\"}"));
	TestTrue(TEXT("a misspelled name is answered with the name closest in spelling"), Misspelled.bError && Misspelled.Text.Contains(IntName));

	const FAnswer Command = Run(Set, FString::Printf(TEXT("{\"name\": \"%s\", \"value\": 1}"), CommandName));
	TestTrue(TEXT("a command has no value to set"), Command.bError && Command.Text.Contains(TEXT("console command")));

	TestTrue(TEXT("a call naming nothing is refused"), Run(Get, TEXT("{}")).bError);
	TestTrue(TEXT("and one setting no value"), Run(Set, FString::Printf(TEXT("{\"name\": \"%s\"}"), IntName)).bError);
	return true;
}

#endif // WITH_AUTOMATION_TESTS
