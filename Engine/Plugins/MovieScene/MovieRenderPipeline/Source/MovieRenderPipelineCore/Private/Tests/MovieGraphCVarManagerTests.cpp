// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Graph/MovieGraphCVarManager.h"

#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "MoviePipelineConsoleVariableUtils.h"
#include "MoviePipelineQueue.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphTypedCVarManagerTest, "VirtualProduction.MovieGraph.TypedCVarManager",
	(EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));

bool FMovieGraphTypedCVarManagerTest::RunTest(const FString& Parameters)
{
	static constexpr TCHAR FloatName[] = TEXT("MovieGraph.Test.TypedCVar.Float");
	static constexpr TCHAR IntName[] = TEXT("MovieGraph.Test.TypedCVar.Int");
	static constexpr TCHAR BoolName[] = TEXT("MovieGraph.Test.TypedCVar.Bool");
	static constexpr TCHAR StringName[] = TEXT("MovieGraph.Test.TypedCVar.String");
	static constexpr TCHAR LegacyFloatToIntName[] = TEXT("MovieGraph.Test.TypedCVar.LegacyFloatToInt");
	static constexpr TCHAR LegacyFloatToBoolName[] = TEXT("MovieGraph.Test.TypedCVar.LegacyFloatToBool");

	IConsoleManager& ConsoleManager = IConsoleManager::Get();
	IConsoleVariable* FloatCVar = ConsoleManager.RegisterConsoleVariable(FloatName, 3.25f, TEXT("MovieGraph typed CVar test"));
	IConsoleVariable* IntCVar = ConsoleManager.RegisterConsoleVariable(IntName, 17, TEXT("MovieGraph typed CVar test"));
	IConsoleVariable* BoolCVar = ConsoleManager.RegisterConsoleVariable(BoolName, false, TEXT("MovieGraph typed CVar test"));
	IConsoleVariable* StringCVar = ConsoleManager.RegisterConsoleVariable(StringName, TEXT("original value"), TEXT("MovieGraph typed CVar test"));
	IConsoleVariable* LegacyIntCVar = ConsoleManager.RegisterConsoleVariable(LegacyFloatToIntName, 11, TEXT("MovieGraph typed CVar test"));
	IConsoleVariable* LegacyBoolCVar = ConsoleManager.RegisterConsoleVariable(LegacyFloatToBoolName, false, TEXT("MovieGraph typed CVar test"));

	auto TestInferredType = [this](const TCHAR* InWhat, const FString& InName, const EMoviePipelineConsoleVariableType InExpectedType)
	{
		const TOptional<EMoviePipelineConsoleVariableType> InferredType =
			UE::MovieRenderPipeline::FindConsoleVariableType(InName);
		TestTrue(InWhat, InferredType.IsSet());
		if (InferredType.IsSet())
		{
			TestEqual(InWhat, InferredType.GetValue(), InExpectedType);
		}
	};

	TestInferredType(TEXT("Float CVar type is inferred"), FloatName, EMoviePipelineConsoleVariableType::Float);
	TestInferredType(TEXT("Int CVar type is inferred"), IntName, EMoviePipelineConsoleVariableType::Int);
	TestInferredType(TEXT("Bool CVar type is inferred"), BoolName, EMoviePipelineConsoleVariableType::Bool);
	TestInferredType(TEXT("String CVar type is inferred"), StringName, EMoviePipelineConsoleVariableType::String);
	TestInferredType(TEXT("Unregistered show flags use the integer fallback"),
		TEXT("ShowFlag.MovieGraphTest.Unregistered"), EMoviePipelineConsoleVariableType::Int);
	TestFalse(TEXT("An unregistered non-show-flag CVar has no inferred type"),
		UE::MovieRenderPipeline::FindConsoleVariableType(TEXT("MovieGraph.Test.TypedCVar.Unregistered")).IsSet());

	UE::MovieGraph::Private::FMovieGraphCVarManager CVarManager;
	CVarManager.AddCVar(FloatName, 8.5f);

	FMoviePipelineConsoleVariableEntry IntEntry(IntName, 0.f);
	IntEntry.ValueType = EMoviePipelineConsoleVariableType::Int;
	IntEntry.IntValue = MAX_int32;
	CVarManager.AddCVar(IntEntry);

	FMoviePipelineConsoleVariableEntry BoolEntry(BoolName, 0.f);
	BoolEntry.ValueType = EMoviePipelineConsoleVariableType::Bool;
	BoolEntry.bBoolValue = true;
	CVarManager.AddCVar(BoolEntry);

	FMoviePipelineConsoleVariableEntry StringEntry(StringName, 0.f);
	StringEntry.ValueType = EMoviePipelineConsoleVariableType::String;
	StringEntry.StringValue = TEXT("job value");

	UMoviePipelineExecutorJob* Job = NewObject<UMoviePipelineExecutorJob>();
	UMoviePipelineExecutorShot* Shot = NewObject<UMoviePipelineExecutorShot>(Job);
	Job->ConsoleVariableOverrides.Add(IntEntry);
	Job->ConsoleVariableOverrides.Add(BoolEntry);
	Job->ConsoleVariableOverrides.Add(StringEntry);

	StringEntry.StringValue = TEXT("new value with spaces");
	Shot->ConsoleVariableOverrides.Add(StringEntry);
	CVarManager.AddShot(Shot);
	CVarManager.AddCVar(LegacyFloatToIntName, 23.75f);
	CVarManager.AddCVar(LegacyFloatToBoolName, -1.f);

	CVarManager.ApplyAllCVars();
	TestEqual(TEXT("Float CVar receives the float value"), FloatCVar->GetFloat(), 8.5f);
	TestEqual(TEXT("Int CVar preserves full int32 precision"), IntCVar->GetInt(), MAX_int32);
	TestTrue(TEXT("Bool CVar receives the bool value"), BoolCVar->GetBool());
	TestEqual(TEXT("String CVar receives the exact string"), StringCVar->GetString(), FString(TEXT("new value with spaces")));
	TestEqual(TEXT("Legacy float entry still drives an int CVar"), LegacyIntCVar->GetInt(), 23);
	TestTrue(TEXT("Legacy nonzero float entry still drives a bool CVar"), LegacyBoolCVar->GetBool());

	CVarManager.RevertAllCVars();
	TestEqual(TEXT("Float CVar restores its prior value"), FloatCVar->GetFloat(), 3.25f);
	TestEqual(TEXT("Int CVar restores its prior value"), IntCVar->GetInt(), 17);
	TestFalse(TEXT("Bool CVar restores its prior value"), BoolCVar->GetBool());
	TestEqual(TEXT("String CVar restores its prior value"), StringCVar->GetString(), FString(TEXT("original value")));
	TestEqual(TEXT("Legacy int CVar restores its prior value"), LegacyIntCVar->GetInt(), 11);
	TestFalse(TEXT("Legacy bool CVar restores its prior value"), LegacyBoolCVar->GetBool());

	ConsoleManager.UnregisterConsoleObject(FloatName, false);
	ConsoleManager.UnregisterConsoleObject(IntName, false);
	ConsoleManager.UnregisterConsoleObject(BoolName, false);
	ConsoleManager.UnregisterConsoleObject(StringName, false);
	ConsoleManager.UnregisterConsoleObject(LegacyFloatToIntName, false);
	ConsoleManager.UnregisterConsoleObject(LegacyFloatToBoolName, false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
