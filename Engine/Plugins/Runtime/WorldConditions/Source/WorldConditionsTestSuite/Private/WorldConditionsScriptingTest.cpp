// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AITestsCommon.h"
#include "WorldConditionTestTypes.h"

#if WITH_EDITOR
#include "Blueprint/ScriptExceptionCapture.h"
#include "Editor.h"
#include "WorldConditionsEditorSubsystem.h"

#define LOCTEXT_NAMESPACE "AITestSuite_WorldConditionsScriptingTest"

UE_DISABLE_OPTIMIZATION_SHIP

namespace UE::WorldConditions::Tests::Scripting
{
	/** Runs Call inside a script frame, as Python does, so RaiseScriptError reaches the capture. @return the raised errors, empty when none. */
	FString CaptureScriptErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}

	bool AnyContains(const TArray<FText>& Issues, const TCHAR* Text)
	{
		return Issues.ContainsByPredicate([Text](const FText& Issue) { return Issue.ToString().Contains(Text); });
	}
}

// The checks behind the editor's condition and context data pickers, for queries a script edits.
struct FWorldConditionTest_Scripting_ValidationIssues : FAITestBase
{
	virtual bool InstantTest() override
	{
		using namespace UE::WorldConditions::Tests::Scripting;

		FWorldConditionQueryDefinition Valid;
		Valid.SetSchemaClass(UWorldConditionTestSchema::StaticClass());
		Valid.AddCondition(FWorldConditionEditable(0, EWorldConditionOperator::Copy, FConstStructView::Make(FWorldConditionTest())));
		Valid.AddCondition(FWorldConditionEditable(0, EWorldConditionOperator::And, FConstStructView::Make(FWorldConditionTestEditableRef(TEXT("Actor")))));
		TArray<FText> Issues;
		Valid.GetValidationIssues(Issues);
		AITEST_TRUE("A query the pickers could build has no issues", Issues.IsEmpty());

		FWorldConditionQueryDefinition Broken;
		Broken.SetSchemaClass(UWorldConditionTestSchema::StaticClass());
		Broken.AddCondition(FWorldConditionEditable());
		Broken.AddCondition(FWorldConditionEditable(0, EWorldConditionOperator::And, FConstStructView::Make(FWorldConditionTestEditableRef(TEXT("NoSuchData")))));
		Broken.GetValidationIssues(Issues);
		AITEST_EQUAL("Each problem is reported once", Issues.Num(), 2);
		AITEST_TRUE("An empty condition is reported", AnyContains(Issues, TEXT("Condition 0 is empty.")));
		AITEST_TRUE("A context data name the schema does not define is reported", AnyContains(Issues, TEXT("'NoSuchData'")));

		FWorldConditionQueryDefinition NotAllowed;
		NotAllowed.SetSchemaClass(UWorldConditionSchema::StaticClass()); // The base schema allows no condition type.
		NotAllowed.AddCondition(FWorldConditionEditable(0, EWorldConditionOperator::Copy, FConstStructView::Make(FWorldConditionTest())));
		Issues.Reset();
		NotAllowed.GetValidationIssues(Issues);
		AITEST_TRUE("A condition type the schema does not allow is reported", AnyContains(Issues, TEXT("is not allowed by schema")));

		FWorldConditionQueryDefinition NoSchema;
		NoSchema.AddCondition(FWorldConditionEditable(0, EWorldConditionOperator::Copy, FConstStructView::Make(FWorldConditionTest())));
		Issues.Reset();
		NoSchema.GetValidationIssues(Issues);
		AITEST_TRUE("Conditions without a schema are reported", AnyContains(Issues, TEXT("no schema")));

		FWorldConditionQueryDefinition Empty;
		Issues.Reset();
		Empty.GetValidationIssues(Issues);
		AITEST_TRUE("An empty query without a schema has no issues", Issues.IsEmpty());

		const FProperty* SchemaClassProperty = FWorldConditionQueryDefinition::StaticStruct()->FindPropertyByName(TEXT("SchemaClass"));
		AITEST_NOT_NULL("SchemaClass is reflected", SchemaClassProperty);
		AITEST_FALSE("SchemaClass is not editable: the query's owner supplies the context data, so the owner sets the schema",
			SchemaClassProperty->HasAnyPropertyFlags(CPF_Edit));

		FWorldConditionQueryDefinition Unset;
		Unset.SetSchemaClass(UWorldConditionTestSchema::StaticClass());
		Unset.AddCondition(FWorldConditionEditable(0, EWorldConditionOperator::Copy, FConstStructView::Make(FWorldConditionTestEditableRef(NAME_None))));
		Issues.Reset();
		Unset.GetValidationIssues(Issues);
		AITEST_TRUE("An unset (optional) context data reference is not reported", Issues.IsEmpty());

		FWorldConditionQueryDefinition TooDeep;
		TooDeep.SetSchemaClass(UWorldConditionTestSchema::StaticClass());
		TooDeep.AddCondition(FWorldConditionEditable(UE::WorldCondition::MaxExpressionDepth, EWorldConditionOperator::Copy, FConstStructView::Make(FWorldConditionTest())));
		Issues.Reset();
		TooDeep.GetValidationIssues(Issues);
		AITEST_TRUE("An expression depth the evaluator cannot hold is reported", AnyContains(Issues, TEXT("has expression depth")));

		// A depth past the evaluator's per-depth results is clamped when compiled, as the editor's depth picker clamps it.
		FWorldConditionQuery DeepQuery;
		AITEST_TRUE("A query with a depth no picker allows compiles", DeepQuery.DebugInitialize(&GetWorld(), UWorldConditionTestSchema::StaticClass(),
			{
				FWorldConditionEditable(0, EWorldConditionOperator::Copy, FConstStructView::Make(FWorldConditionTest(1))),
				FWorldConditionEditable(200, EWorldConditionOperator::And, FConstStructView::Make(FWorldConditionTest(2)))
			}));
		const FWorldConditionTestData TestData(1);
		const UWorldConditionTestSchema* TestSchema = GetDefault<UWorldConditionTestSchema>();
		FWorldConditionContextData ContextData(*TestSchema);
		AITEST_TRUE("The context data is set", ContextData.SetContextData(TestSchema->GetValueRef(), &TestData));
		AITEST_TRUE("The query activates", DeepQuery.Activate(GetWorld(), ContextData));
		AITEST_FALSE("It evaluates as (true AND false)", DeepQuery.IsTrue(ContextData));
		DeepQuery.Deactivate(ContextData);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FWorldConditionTest_Scripting_ValidationIssues, "System.AI.WorldConditions.Scripting.ValidationIssues");

// Recompiling and validating the queries an object holds, including in nested structs, as the editor subsystem does for scripts.
struct FWorldConditionTest_Scripting_EditorSubsystem : FAITestBase
{
	virtual bool InstantTest() override
	{
		using namespace UE::WorldConditions::Tests::Scripting;

		AITEST_NOT_NULL("The editor exists", GEditor);
		UWorldConditionsEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UWorldConditionsEditorSubsystem>();
		AITEST_NOT_NULL("The World Conditions editor subsystem exists", Subsystem);

		const UFunction* Functions[] = {
			UWorldConditionsEditorSubsystem::StaticClass()->FindFunctionByName(TEXT("InitializeQueries")),
			UWorldConditionsEditorSubsystem::StaticClass()->FindFunctionByName(TEXT("ValidateQueries")) };
		for (const UFunction* Function : Functions)
		{
			AITEST_NOT_NULL("The function is reflected", Function);
			AITEST_TRUE("Exposed to Python", Function->HasMetaData(TEXT("PythonCallable")));
			AITEST_FALSE("Not exposed to Blueprint", Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		}

		// A script edit lands in the editable conditions only; the compiled half stays stale until the query is initialized.
		UWorldConditionOwnerClassWithNestedStruct* Owner = NewAutoDestroyObject<UWorldConditionOwnerClassWithNestedStruct>();
		FWorldConditionQueryDefinition& Definition = Owner->Container.Definition;
		Definition.SetSchemaClass(UWorldConditionTestSchema::StaticClass());
		Definition.AddCondition(FWorldConditionEditable(0, EWorldConditionOperator::Copy, FConstStructView::Make(FWorldConditionTestEditableRef(TEXT("Actor")))));
		AITEST_FALSE("An edited query is not compiled", Definition.IsValid());

		int32 NumQueries = 0;
		AITEST_EQUAL("Initializing queries does not raise", CaptureScriptErrors([Subsystem, Owner, &NumQueries]() { NumQueries = Subsystem->InitializeQueries(Owner); }), FString());
		AITEST_EQUAL("The query in the nested struct is found", NumQueries, 1);
		AITEST_TRUE("The query is compiled and linked", Definition.IsValid());

		TArray<FString> Problems;
		AITEST_EQUAL("Validating does not raise", CaptureScriptErrors([Subsystem, Owner, &Problems]() { Problems = Subsystem->ValidateQueries(Owner); }), FString());
		AITEST_TRUE("A valid query has no problems", Problems.IsEmpty());

		Definition.AddCondition(FWorldConditionEditable(0, EWorldConditionOperator::And, FConstStructView::Make(FWorldConditionTestEditableRef(TEXT("NoSuchData")))));
		Problems = Subsystem->ValidateQueries(Owner);
		AITEST_EQUAL("The bad context data name is reported", Problems.Num(), 1);
		AITEST_TRUE("Problems carry the property path of their query", Problems[0].StartsWith(TEXT("Container.Definition: Condition 1")));

		UWorldConditionOwnerClass* DirectOwner = NewAutoDestroyObject<UWorldConditionOwnerClass>();
		DirectOwner->Definition.SetSchemaClass(UWorldConditionTestSchema::StaticClass());
		AITEST_EQUAL("A query held directly is found", Subsystem->InitializeQueries(DirectOwner), 1);

		UWorldConditionTestInstancedQueryOwner* InstancedOwner = NewAutoDestroyObject<UWorldConditionTestInstancedQueryOwner>();
		FWorldConditionQueryDefinition PayloadQuery;
		PayloadQuery.SetSchemaClass(UWorldConditionTestSchema::StaticClass());
		PayloadQuery.AddCondition(FWorldConditionEditable(0, EWorldConditionOperator::Copy, FConstStructView::Make(FWorldConditionTestEditableRef(TEXT("Actor")))));
		InstancedOwner->Payload.InitializeAs<FWorldConditionQueryDefinition>(PayloadQuery);
		AITEST_EQUAL("A query held directly as an instanced struct payload is found", Subsystem->InitializeQueries(InstancedOwner), 1);
		AITEST_TRUE("The payload query is compiled", InstancedOwner->Payload.Get<FWorldConditionQueryDefinition>().IsValid());

		UDataTable* Table = NewAutoDestroyObject<UDataTable>();
		Table->RowStruct = FWorldConditionTestTableRow::StaticStruct();
		FWorldConditionTestTableRow Row;
		Row.Definition.SetSchemaClass(UWorldConditionTestSchema::StaticClass());
		Row.Definition.AddCondition(FWorldConditionEditable(0, EWorldConditionOperator::Copy, FConstStructView::Make(FWorldConditionTestEditableRef(TEXT("Actor")))));
		Table->AddRow(TEXT("Row"), Row);
		AITEST_EQUAL("A query in a data table row is found", Subsystem->InitializeQueries(Table), 1);
		const FWorldConditionTestTableRow* TableRow = Table->FindRow<FWorldConditionTestTableRow>(TEXT("Row"), FString());
		AITEST_NOT_NULL("The data table row exists", TableRow);
		AITEST_TRUE("The query in the data table row is compiled", TableRow->Definition.IsValid());

		const FString NoOwner = TEXT("Pass the object that holds the queries; got None.");
		AITEST_EQUAL("Initializing the queries of None raises", CaptureScriptErrors([Subsystem]() { Subsystem->InitializeQueries(nullptr); }), NoOwner);
		AITEST_EQUAL("Validating the queries of None raises", CaptureScriptErrors([Subsystem]() { Subsystem->ValidateQueries(nullptr); }), NoOwner);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST_WITH_FLAGS(FWorldConditionTest_Scripting_EditorSubsystem, "System.AI.WorldConditions.Scripting.EditorSubsystem",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

UE_ENABLE_OPTIMIZATION_SHIP

#undef LOCTEXT_NAMESPACE

#endif // WITH_EDITOR
