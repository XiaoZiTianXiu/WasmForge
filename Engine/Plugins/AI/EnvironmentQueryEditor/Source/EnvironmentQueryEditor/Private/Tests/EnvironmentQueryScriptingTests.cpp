// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DataProviders/AIDataProvider_QueryParams.h"
#include "EdGraphSchema_EnvironmentQuery.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "EnvironmentQuery/EnvQuery.h"
#include "EnvironmentQuery/EnvQueryInstanceBlueprintWrapper.h"
#include "EnvironmentQuery/EnvQueryManager.h"
#include "EnvironmentQuery/EnvQueryOption.h"
#include "EnvironmentQuery/Generators/EnvQueryGenerator_Composite.h"
#include "EnvironmentQuery/Generators/EnvQueryGenerator_CurrentLocation.h"
#include "EnvironmentQuery/Generators/EnvQueryGenerator_OnCircle.h"
#include "EnvironmentQuery/Generators/EnvQueryGenerator_SimpleGrid.h"
#include "EnvironmentQuery/Items/EnvQueryItemType_Point.h"
#include "EnvironmentQuery/Tests/EnvQueryTest_Distance.h"
#include "EnvironmentQuery/Tests/EnvQueryTest_Dot.h"
#include "EnvironmentQueryEditorSubsystem.h"
#include "EnvironmentQueryGraph.h"
#include "EnvironmentQueryGraphNode_Option.h"
#include "EnvironmentQueryGraphNode_Root.h"
#include "EnvironmentQueryGraphNode_Test.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::EnvironmentQueryEditor::Tests
{
	UEnvQuery* CreateQuery()
	{
		UEnvQuery* Query = NewObject<UEnvQuery>(GetTransientPackage(), NAME_None, RF_Transactional);
		UEnvironmentQueryGraph* Graph = NewObject<UEnvironmentQueryGraph>(Query, NAME_None, RF_Transactional);
		Query->EdGraph = Graph;
		Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
		Graph->OnCreated();
		Graph->Initialize();
		return Query;
	}

	UEnvironmentQueryGraph& GetGraph(UEnvQuery& Query)
	{
		return *CastChecked<UEnvironmentQueryGraph>(Query.EdGraph);
	}

	/** Adds an option the way the Environment Query toolset does. */
	UEnvironmentQueryGraphNode_Option* AddOption(UEnvQuery& Query, TSubclassOf<UEnvQueryGenerator> GeneratorClass, int32 PosX)
	{
		UEnvironmentQueryGraph& Graph = GetGraph(Query);
		UEnvironmentQueryGraphNode_Root* Root = nullptr;
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			Root = Root ? Root : Cast<UEnvironmentQueryGraphNode_Root>(Node);
		}
		UEnvironmentQueryGraphNode_Option* Option = NewObject<UEnvironmentQueryGraphNode_Option>(&Graph, NAME_None, RF_Transactional);
		Option->ClassData = FGraphNodeClassData(*GeneratorClass, FString());
		Option->CreateNewGuid();
		Graph.AddNode(Option, false, false);
		Option->PostPlacedNewNode();
		Option->AllocateDefaultPins();
		Option->NodePosX = PosX;
		if (Root && Root->Pins.Num() > 0 && Option->Pins.Num() > 0)
		{
			Root->Pins[0]->MakeLinkTo(Option->Pins[0]);
		}
		Graph.UpdateAsset();
		return Option;
	}

	UEnvironmentQueryGraphNode_Test* AddTest(UEnvironmentQueryGraphNode_Option& Option, TSubclassOf<UEnvQueryTest> TestClass)
	{
		UEnvironmentQueryGraph* Graph = CastChecked<UEnvironmentQueryGraph>(Option.GetGraph());
		UEnvironmentQueryGraphNode_Test* Test = NewObject<UEnvironmentQueryGraphNode_Test>(Graph, NAME_None, RF_Transactional);
		Test->ClassData = FGraphNodeClassData(*TestClass, FString());
		Option.AddSubNode(Test, Graph);
		Graph->UpdateAsset();
		return Test;
	}

	/** Binds a test's minimum to a named query parameter, as picking a parameter in the details panel does. */
	void BindMinimumToParameter(UEnvironmentQueryGraphNode& Test, FName ParamName, float DefaultValue)
	{
		UEnvQueryTest* TestInstance = CastChecked<UEnvQueryTest>(Test.NodeInstance);
		UAIDataProvider_QueryParams* Provider = NewObject<UAIDataProvider_QueryParams>(TestInstance);
		Provider->ParamName = ParamName;
		TestInstance->FloatValueMin.DataBinding = Provider;
		TestInstance->FloatValueMin.DefaultValue = DefaultValue;
	}

	TArray<FName> GetParameterNames(UEnvironmentQueryEditorSubsystem& Subsystem, UEnvQuery& Query)
	{
		TArray<FName> Names;
		for (const FAIDynamicParam& Parameter : Subsystem.GetQueryParameters(&Query))
		{
			Names.Add(Parameter.ParamName);
		}
		return Names;
	}

	UEnvQueryGenerator* GetGenerator(UEnvironmentQueryGraphNode& Option)
	{
		return CastChecked<UEnvQueryOption>(Option.NodeInstance)->Generator;
	}

	bool IsPythonOnly(const UFunction& Function)
	{
		return Function.HasMetaData(TEXT("PythonCallable")) && !Function.HasAnyFunctionFlags(FUNC_BlueprintCallable);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnvironmentQueryEditorSubsystemTest, "AI.EQS.EditorTools.Subsystem",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEnvironmentQueryEditorSubsystemTest::RunTest(const FString& Parameters)
{
	using namespace UE::EnvironmentQueryEditor::Tests;

	UEnvironmentQueryEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEnvironmentQueryEditorSubsystem>() : nullptr;
	if (Subsystem == nullptr || GEditor->Trans == nullptr)
	{
		AddError(TEXT("The Environment Query editor subsystem and the editor's undo buffer exist"));
		return false;
	}

	for (const TCHAR* Name : { TEXT("GetQueryParameters"), TEXT("DuplicateOption"), TEXT("CopyTest") })
	{
		const UFunction* Function = UEnvironmentQueryEditorSubsystem::StaticClass()->FindFunctionByName(Name);
		TestTrue(FString::Printf(TEXT("%s is script-only"), Name), Function && IsPythonOnly(*Function));
	}

	// A query: an OnCircle option with a setting hidden by its edit condition, and a Distance test bound to a parameter.
	TStrongObjectPtr<UEnvQuery> Query(CreateQuery());
	UEnvironmentQueryGraphNode_Option* Option = AddOption(*Query, UEnvQueryGenerator_OnCircle::StaticClass(), 0);
	UEnvQueryGenerator_OnCircle* Circle = Cast<UEnvQueryGenerator_OnCircle>(GetGenerator(*Option));
	UEnvironmentQueryGraphNode_Test* Distance = AddTest(*Option, UEnvQueryTest_Distance::StaticClass());
	if (!TestNotNull(TEXT("OnCircle generator"), Circle) || !TestNotNull(TEXT("Distance test instance"), Distance->NodeInstance.Get()))
	{
		return false;
	}
	Circle->NumberOfPoints.DefaultValue = 7;
	BindMinimumToParameter(*Distance, TEXT("MinDist"), 200.0f);
	GetGraph(*Query).UpdateAsset();

	// Each raise below also logs the script call stack.
	AddExpectedErrorPlain(TEXT("Script call stack"), EAutomationExpectedErrorFlags::Contains, 9);

	// GetQueryParameters
	const TArray<FAIDynamicParam> QueryParameters = Subsystem->GetQueryParameters(Query.Get());
	TestTrue(TEXT("GetQueryParameters lists the bound parameter with its type and default"), QueryParameters.Num() == 1
		&& QueryParameters[0].ParamName == TEXT("MinDist") && QueryParameters[0].ParamType == EAIParamType::Float && FMath::IsNearlyEqual(QueryParameters[0].Value, 200.0f));
	AddExpectedError(TEXT("GetQueryParameters needs an Environment Query asset"), EAutomationExpectedErrorFlags::Contains, 1);
	TestEqual(TEXT("GetQueryParameters(None) raises"), Subsystem->GetQueryParameters(nullptr).Num(), 0);

	// DuplicateOption: generator, hidden setting, tests and parameter names come across; Index places it; undoable.
	UEnvironmentQueryGraphNode* Duplicate = Subsystem->DuplicateOption(Option, 0);
	if (!TestNotNull(TEXT("DuplicateOption returns the new option"), Duplicate))
	{
		return false;
	}
	TestEqual(TEXT("The query runs two options"), Query->GetOptions().Num(), 2);
	TestTrue(TEXT("Index 0 makes the copy the first option"), Query->GetOptions().Num() == 2 && Query->GetOptions()[0] == Duplicate->NodeInstance);
	const UEnvQueryGenerator_OnCircle* DuplicateCircle = Cast<UEnvQueryGenerator_OnCircle>(GetGenerator(*Duplicate));
	TestTrue(TEXT("The copy has its own OnCircle generator"), DuplicateCircle && DuplicateCircle != Circle);
	TestTrue(TEXT("The hidden NumberOfPoints value comes across"), DuplicateCircle && DuplicateCircle->NumberOfPoints.DefaultValue == 7);
	TestTrue(TEXT("The copy has its own Distance test"), Duplicate->SubNodes.Num() == 1 && Duplicate->SubNodes[0]->NodeInstance != Distance->NodeInstance
		&& Cast<UEnvQueryTest_Distance>(Duplicate->SubNodes[0]->NodeInstance));
	const UEnvQueryTest* DuplicateTest = Duplicate->SubNodes.Num() == 1 ? Cast<UEnvQueryTest>(Duplicate->SubNodes[0]->NodeInstance) : nullptr;
	const UAIDataProvider_QueryParams* DuplicateBinding = DuplicateTest ? Cast<UAIDataProvider_QueryParams>(DuplicateTest->FloatValueMin.DataBinding) : nullptr;
	TestTrue(TEXT("The test's binding keeps the authored parameter name"), DuplicateBinding && DuplicateBinding->ParamName == TEXT("MinDist")
		&& DuplicateBinding->GetOuter() == DuplicateTest);
	TestTrue(TEXT("The query still lists one parameter"), GetParameterNames(*Subsystem, *Query) == TArray<FName>{ TEXT("MinDist") });
	GEditor->UndoTransaction();
	TestEqual(TEXT("Undo removes the copy"), Query->GetOptions().Num(), 1);
	GEditor->RedoTransaction();
	TestEqual(TEXT("Redo restores it"), Query->GetOptions().Num(), 2);

	// CopyTest into another query's option, at an index.
	TStrongObjectPtr<UEnvQuery> Target(CreateQuery());
	UEnvironmentQueryGraphNode_Option* TargetOption = AddOption(*Target, UEnvQueryGenerator_SimpleGrid::StaticClass(), 0);
	UEnvironmentQueryGraphNode_Test* TargetDot = AddTest(*TargetOption, UEnvQueryTest_Dot::StaticClass());
	UEnvironmentQueryGraphNode* CopiedTest = Subsystem->CopyTest(Distance, TargetOption, 0);
	if (!TestNotNull(TEXT("CopyTest returns the new test"), CopiedTest))
	{
		return false;
	}
	TestTrue(TEXT("The copy is the target option's first test"), TargetOption->SubNodes.Num() == 2 && TargetOption->SubNodes[0] == CopiedTest && TargetOption->SubNodes[1] == TargetDot);
	TestTrue(TEXT("The target query runs both tests, the copy first"), Target->GetOptions().Num() == 1 && Target->GetOptions()[0]->Tests.Num() == 2
		&& Target->GetOptions()[0]->Tests[0] == CopiedTest->NodeInstance);
	TestTrue(TEXT("The copied test belongs to the target query"), CopiedTest->NodeInstance && CopiedTest->NodeInstance->GetOuter() == Target.Get());
	TestTrue(TEXT("The target query now lists the copied parameter"), GetParameterNames(*Subsystem, *Target) == TArray<FName>{ TEXT("MinDist") });
	TestEqual(TEXT("The source option keeps its test"), Option->SubNodes.Num(), 1);
	GEditor->UndoTransaction();
	TestTrue(TEXT("Undo removes the copied test"), Target->GetOptions().Num() == 1 && Target->GetOptions()[0]->Tests.Num() == 1
		&& Target->GetOptions()[0]->Tests[0] == TargetDot->NodeInstance && TargetOption->SubNodes.Num() == 1);

	// Bad input raises.
	AddExpectedError(TEXT("DuplicateOption needs an option graph node"), EAutomationExpectedErrorFlags::Contains, 2);
	TestNull(TEXT("DuplicateOption(None) raises"), Subsystem->DuplicateOption(nullptr));
	TestNull(TEXT("DuplicateOption(a test) raises"), Subsystem->DuplicateOption(Distance));
	AddExpectedError(TEXT("CopyTest needs a test graph node"), EAutomationExpectedErrorFlags::Contains, 2);
	TestNull(TEXT("CopyTest(None) raises"), Subsystem->CopyTest(nullptr, TargetOption));
	TestNull(TEXT("CopyTest(an option) raises"), Subsystem->CopyTest(Option, TargetOption));
	AddExpectedError(TEXT("CopyTest needs an option graph node to copy the test into"), EAutomationExpectedErrorFlags::Contains, 2);
	TestNull(TEXT("CopyTest into None raises"), Subsystem->CopyTest(Distance, nullptr));
	TestNull(TEXT("CopyTest into a test raises"), Subsystem->CopyTest(Distance, TargetDot));
	AddExpectedError(TEXT("is outside"), EAutomationExpectedErrorFlags::Contains, 2);
	TestNull(TEXT("DuplicateOption with an index past the end raises"), Subsystem->DuplicateOption(Option, 9));
	TestNull(TEXT("CopyTest with an index past the end raises"), Subsystem->CopyTest(Distance, TargetOption, 9));

	// Int and Bool defaults come back as values.
	UEnvQueryGenerator_OnCircle* CircleForInt = Cast<UEnvQueryGenerator_OnCircle>(GetGenerator(*Option));
	UAIDataProvider_QueryParams* IntProvider = NewObject<UAIDataProvider_QueryParams>(CircleForInt);
	IntProvider->ParamName = TEXT("Points");
	CircleForInt->NumberOfPoints.DataBinding = IntProvider;
	CircleForInt->NumberOfPoints.DefaultValue = 7;
	GetGraph(*Query).UpdateAsset();
	const TArray<FAIDynamicParam> ParametersWithInt = Subsystem->GetQueryParameters(Query.Get());
	const FAIDynamicParam* IntParameter = ParametersWithInt.FindByPredicate([](const FAIDynamicParam& Parameter) { return Parameter.ParamName == TEXT("Points"); });
	TestTrue(TEXT("An Int default comes back as its value"), IntParameter && IntParameter->ParamType == EAIParamType::Int && FMath::IsNearlyEqual(IntParameter->Value, 7.0f));

	// Options one unit apart: the copy still lands at the requested index (the following options make room).
	TStrongObjectPtr<UEnvQuery> Tight(CreateQuery());
	UEnvironmentQueryGraphNode_Option* First = AddOption(*Tight, UEnvQueryGenerator_CurrentLocation::StaticClass(), 0);
	UEnvironmentQueryGraphNode_Option* Second = AddOption(*Tight, UEnvQueryGenerator_SimpleGrid::StaticClass(), 1);
	UEnvironmentQueryGraphNode* Between = Subsystem->DuplicateOption(First, 1);
	TestTrue(TEXT("A copy between options one unit apart runs second"), Between && Tight->GetOptions().Num() == 3
		&& Tight->GetOptions()[0] == First->NodeInstance && Tight->GetOptions()[1] == Between->NodeInstance && Tight->GetOptions()[2] == Second->NodeInstance);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnvironmentQueryCompositeGeneratorTest, "AI.EQS.EditorTools.CompositeGenerator",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEnvironmentQueryCompositeGeneratorTest::RunTest(const FString& Parameters)
{
	// IsValidGenerator is public on the generator base.
	const auto AsGenerator = [](const UEnvQueryGenerator_Composite& InComposite) -> const UEnvQueryGenerator& { return InComposite; };

	// A composite added before its generators verifies with none and keeps no item type, as when the toolset adds the option.
	TStrongObjectPtr<UEnvQueryGenerator_Composite> Composite(NewObject<UEnvQueryGenerator_Composite>(GetTransientPackage()));
	Composite->VerifyItemTypes();
	TestFalse(TEXT("With no generators the composite is not a valid generator"), AsGenerator(*Composite).IsValidGenerator());

	// A script then writes its generators, which arrives as a property change.
	Composite->Generators = { NewObject<UEnvQueryGenerator_CurrentLocation>(Composite.Get()), NewObject<UEnvQueryGenerator_SimpleGrid>(Composite.Get()) };
	FProperty* GeneratorsProperty = UEnvQueryGenerator_Composite::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UEnvQueryGenerator_Composite, Generators));
	FPropertyChangedEvent ChangedEvent(GeneratorsProperty, EPropertyChangeType::ValueSet);
	Composite->PostEditChangeProperty(ChangedEvent);
	TestTrue(TEXT("After the change the composite verifies its item type and is valid"), AsGenerator(*Composite).IsValidGenerator()
		&& Composite->ItemType == UEnvQueryItemType_Point::StaticClass() && Composite->bHasMatchingItemType);

	// A nested composite verifies first, so the outer one takes its item type.
	TStrongObjectPtr<UEnvQueryGenerator_Composite> Outer(NewObject<UEnvQueryGenerator_Composite>(GetTransientPackage()));
	UEnvQueryGenerator_Composite* Inner = NewObject<UEnvQueryGenerator_Composite>(Outer.Get());
	Inner->Generators = { NewObject<UEnvQueryGenerator_CurrentLocation>(Inner) };
	Inner->ItemType = nullptr;
	Outer->Generators = { Inner };
	Outer->PostLoad();
	TestTrue(TEXT("Loading verifies nested composites first"), AsGenerator(*Inner).IsValidGenerator() && AsGenerator(*Outer).IsValidGenerator()
		&& Outer->ItemType == UEnvQueryItemType_Point::StaticClass());

	// An edit inside a nested composite reaches the outer one.
	Inner->Generators.Reset();
	Inner->VerifyItemTypes();
	Outer->VerifyItemTypes();
	Inner->Generators = { NewObject<UEnvQueryGenerator_CurrentLocation>(Inner) };
	FPropertyChangedEvent InnerChange(GeneratorsProperty, EPropertyChangeType::ValueSet);
	Inner->PostEditChangeProperty(InnerChange);
	TestTrue(TEXT("Editing a nested composite re-verifies the outer one"), AsGenerator(*Outer).IsValidGenerator() && Outer->ItemType == UEnvQueryItemType_Point::StaticClass());

	// A change event with no property (a generic notification) also verifies.
	Composite->Generators.Reset();
	Composite->VerifyItemTypes();
	Composite->Generators = { NewObject<UEnvQueryGenerator_CurrentLocation>(Composite.Get()) };
	FPropertyChangedEvent GenericChange(nullptr);
	Composite->PostEditChangeProperty(GenericChange);
	TestTrue(TEXT("A change with no property name verifies too"), AsGenerator(*Composite).IsValidGenerator());

	// The same after loading an asset saved in the stale state.
	Composite->VerifyItemTypes();
	Composite->Generators.Reset();
	Composite->VerifyItemTypes();
	Composite->Generators = { NewObject<UEnvQueryGenerator_CurrentLocation>(Composite.Get()) };
	Composite->PostLoad();
	TestTrue(TEXT("PostLoad verifies the item type too"), AsGenerator(*Composite).IsValidGenerator() && Composite->ItemType == UEnvQueryItemType_Point::StaticClass());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnvironmentQueryStatusAndAbortTest, "AI.EQS.EditorTools.QueryStatusAndAbort",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEnvironmentQueryStatusAndAbortTest::RunTest(const FString& Parameters)
{
	using namespace UE::EnvironmentQueryEditor::Tests;

	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	UEnvQueryManager* Manager = World ? UEnvQueryManager::GetCurrent(World) : nullptr;
	if (World == nullptr || Manager == nullptr)
	{
		AddError(TEXT("The editor world and its EQS manager exist"));
		return false;
	}
	for (const TCHAR* Name : { TEXT("GetQueryStatus"), TEXT("IsQueryFinished"), TEXT("AbortQuery") })
	{
		const UFunction* Function = UEnvQueryInstanceBlueprintWrapper::StaticClass()->FindFunctionByName(Name);
		TestTrue(FString::Printf(TEXT("%s is script-only"), Name), Function && IsPythonOnly(*Function));
	}

	TStrongObjectPtr<UEnvQuery> Query(CreateQuery());
	AddOption(*Query, UEnvQueryGenerator_CurrentLocation::StaticClass(), 0);
	// A querier of its own, so silently removing its queries touches nothing else.
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.ObjectFlags = RF_Transient;
	AActor* Querier = World->SpawnActor<AActor>(SpawnParameters);
	if (Querier == nullptr)
	{
		AddError(TEXT("A querier actor spawns in the editor world"));
		return false;
	}
	ON_SCOPE_EXIT
	{
		Querier->Destroy();
	};

	// Running, then aborted.
	TStrongObjectPtr<UEnvQueryInstanceBlueprintWrapper> Aborted(UEnvQueryManager::RunEQSQuery(World, Query.Get(), Querier, EEnvQueryRunMode::AllMatching, UEnvQueryInstanceBlueprintWrapper::StaticClass()));
	if (!TestNotNull(TEXT("RunEQSQuery returns a query instance"), Aborted.Get()))
	{
		return false;
	}
	TestTrue(TEXT("A new query is Processing"), Aborted->GetQueryStatus() == EEnvQueryStatus::Processing);
	TestFalse(TEXT("and not finished"), Aborted->IsQueryFinished());
	TestTrue(TEXT("AbortQuery aborts a running query"), Aborted->AbortQuery());
	TestTrue(TEXT("It finishes as Aborted"), Aborted->GetQueryStatus() == EEnvQueryStatus::Aborted);
	TestTrue(TEXT("and is finished"), Aborted->IsQueryFinished());
	TestFalse(TEXT("AbortQuery on a finished query returns false"), Aborted->AbortQuery());

	// Running to completion.
	TStrongObjectPtr<UEnvQueryInstanceBlueprintWrapper> Completed(UEnvQueryManager::RunEQSQuery(World, Query.Get(), Querier, EEnvQueryRunMode::AllMatching, UEnvQueryInstanceBlueprintWrapper::StaticClass()));
	for (int32 Step = 0; Step < 100 && Completed && !Completed->IsQueryFinished(); ++Step)
	{
		Manager->Tick(0.1f);
	}
	TestTrue(TEXT("A query that runs to the end reports Success"), Completed && Completed->GetQueryStatus() == EEnvQueryStatus::Success);

	// Removed without notification (SilentlyRemoveAllQueriesByQuerier): reported as aborted, not Processing forever.
	TStrongObjectPtr<UEnvQueryInstanceBlueprintWrapper> Silent(UEnvQueryManager::RunEQSQuery(World, Query.Get(), Querier, EEnvQueryRunMode::AllMatching, UEnvQueryInstanceBlueprintWrapper::StaticClass()));
	Manager->SilentlyRemoveAllQueriesByQuerier(*Querier);
	TestTrue(TEXT("A silently removed query reports Aborted and finished"), Silent && Silent->GetQueryStatus() == EEnvQueryStatus::Aborted && Silent->IsQueryFinished());
	TestFalse(TEXT("and AbortQuery returns false for it"), Silent && Silent->AbortQuery());
	if (Silent)
	{
		// Silent removal skips OnQueryFinished, which is what releases the manager's GC shield on the wrapper.
		Manager->UnregisterActiveWrapper(*Silent);
	}

	// A wrapper that never ran.
	TStrongObjectPtr<UEnvQueryInstanceBlueprintWrapper> NeverRun(NewObject<UEnvQueryInstanceBlueprintWrapper>(GetTransientPackage()));
	AddExpectedError(TEXT("it was never run"), EAutomationExpectedErrorFlags::Contains, 2);
	AddExpectedErrorPlain(TEXT("Script call stack"), EAutomationExpectedErrorFlags::Contains, 2);
	NeverRun->GetQueryStatus();
	TestFalse(TEXT("AbortQuery on a wrapper that never ran raises"), NeverRun->AbortQuery());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnvironmentQueryManagerConsoleVariablesTest, "AI.EQS.EditorTools.ManagerConsoleVariables",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEnvironmentQueryManagerConsoleVariablesTest::RunTest(const FString& Parameters)
{
	const TCHAR* Names[] = { TEXT("ai.eqs.MaxAllowedTestingTime"), TEXT("ai.eqs.TestQueriesUsingBreadth"), TEXT("ai.eqs.QueryCountWarningThreshold"),
		TEXT("ai.eqs.QueryCountWarningInterval"), TEXT("ai.eqs.ExecutionTimeWarningSeconds"), TEXT("ai.eqs.HandlingResultTimeWarningSeconds"),
		TEXT("ai.eqs.GenerationTimeWarningSeconds") };
	for (const TCHAR* Name : Names)
	{
		TestNotNull(FString::Printf(TEXT("%s is registered"), Name), IConsoleManager::Get().FindConsoleVariable(Name));
	}
	IConsoleVariable* Budget = IConsoleManager::Get().FindConsoleVariable(TEXT("ai.eqs.MaxAllowedTestingTime"));
	IConsoleVariable* Threshold = IConsoleManager::Get().FindConsoleVariable(TEXT("ai.eqs.QueryCountWarningThreshold"));
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	UEnvQueryManager* Manager = World ? UEnvQueryManager::GetCurrent(World) : nullptr;
	if (Budget == nullptr || Threshold == nullptr || Manager == nullptr)
	{
		AddError(TEXT("The ai.eqs cvars, the editor world and its EQS manager exist"));
		return false;
	}

	const FEnvQueryManagerConfig Original = GetDefault<UEnvQueryManager>()->GetConfig();
	const FEnvQueryManagerConfig ManagerOriginal = Manager->GetConfig();
	const EConsoleVariableFlags BudgetSetBy = EConsoleVariableFlags(Budget->GetFlags() & ECVF_SetByMask);
	const EConsoleVariableFlags ThresholdSetBy = EConsoleVariableFlags(Threshold->GetFlags() & ECVF_SetByMask);
	// Every cvar matches the class defaults: the config values, or a value set above the constructor (ini, command line) applied to them.
	const auto Float = [](const TCHAR* Name) { return IConsoleManager::Get().FindConsoleVariable(Name)->GetFloat(); };
	TestTrue(TEXT("The cvars match the class defaults"), FMath::IsNearlyEqual(Budget->GetFloat(), Original.MaxAllowedTestingTime)
		&& Threshold->GetInt() == Original.QueryCountWarningThreshold
		&& IConsoleManager::Get().FindConsoleVariable(TEXT("ai.eqs.TestQueriesUsingBreadth"))->GetBool() == Original.bTestQueriesUsingBreadth
		&& FMath::IsNearlyEqual(Float(TEXT("ai.eqs.QueryCountWarningInterval")), static_cast<float>(Original.QueryCountWarningInterval))
		&& FMath::IsNearlyEqual(Float(TEXT("ai.eqs.ExecutionTimeWarningSeconds")), static_cast<float>(Original.ExecutionTimeWarningSeconds))
		&& FMath::IsNearlyEqual(Float(TEXT("ai.eqs.HandlingResultTimeWarningSeconds")), static_cast<float>(Original.HandlingResultTimeWarningSeconds))
		&& FMath::IsNearlyEqual(Float(TEXT("ai.eqs.GenerationTimeWarningSeconds")), static_cast<float>(Original.GenerationTimeWarningSeconds)));
	AddInfo(FString::Printf(TEXT("ai.eqs.ExecutionTimeWarningSeconds = %f, class defaults %f"), Float(TEXT("ai.eqs.ExecutionTimeWarningSeconds")), Original.ExecutionTimeWarningSeconds));

	Budget->Set(0.0123f, BudgetSetBy);
	Threshold->Set(7, ThresholdSetBy);
	TestTrue(TEXT("A cvar change reaches the class defaults (new worlds)"), FMath::IsNearlyEqual(GetDefault<UEnvQueryManager>()->GetConfig().MaxAllowedTestingTime, 0.0123f)
		&& GetDefault<UEnvQueryManager>()->GetConfig().QueryCountWarningThreshold == 7);
	TestTrue(TEXT("and live managers"), FMath::IsNearlyEqual(Manager->GetConfig().MaxAllowedTestingTime, 0.0123f) && Manager->GetConfig().QueryCountWarningThreshold == 7);

	// One cvar changes only its own setting.
	FEnvQueryManagerConfig Custom = Manager->GetConfig();
	Custom.ExecutionTimeWarningSeconds = 0.5;
	Manager->Configure(Custom);
	Budget->Set(0.0125f, BudgetSetBy);
	TestTrue(TEXT("Changing one cvar keeps other settings made with Configure"), FMath::IsNearlyEqual(Manager->GetConfig().ExecutionTimeWarningSeconds, 0.5)
		&& FMath::IsNearlyEqual(Manager->GetConfig().MaxAllowedTestingTime, 0.0125f));

	Budget->Set(Original.MaxAllowedTestingTime, BudgetSetBy);
	Threshold->Set(Original.QueryCountWarningThreshold, ThresholdSetBy);
	TestTrue(TEXT("Setting them back restores the config"), FMath::IsNearlyEqual(Manager->GetConfig().MaxAllowedTestingTime, Original.MaxAllowedTestingTime)
		&& Manager->GetConfig().QueryCountWarningThreshold == Original.QueryCountWarningThreshold);
	// The live manager may have been configured away from the class defaults before the test.
	Manager->Configure(ManagerOriginal);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
