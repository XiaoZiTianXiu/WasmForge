// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeTest.h"
#include "StateTreeTestBase.h"
#include "StateTreeTestBlueprintNodes.h"
#include "StateTreeTestScriptErrors.h"
#include "StateTreeTestTransactions.h"
#include "StateTreeTestTypes.h"

#include "Blueprint/StateTreeConditionBlueprintBase.h"
#include "Blueprint/StateTreeConsiderationBlueprintBase.h"
#include "Blueprint/StateTreeEvaluatorBlueprintBase.h"
#include "Blueprint/StateTreeTaskBlueprintBase.h"
#include "Considerations/StateTreeCommonConsiderations.h"
#include "Misc/Optional.h"
#include "StateTree.h"
#include "StateTreeEditorData.h"
#include "StateTreeExecutionTypes.h"
#include "StateTreeState.h"
#include "StateTreeTypes.h"

namespace UE::StateTree::Tests
{

namespace Private
{
	/** Calls Add inside a script frame. @return the raised errors, empty when none; OutID is the added node's ID. */
	static FString AddNode(TFunction<FGuid()>&& Add, FGuid& OutID)
	{
		return CaptureScriptErrors([&Add, &OutID]()
			{
				OutID = Add();
			});
	}

	/** @return true if Add, called from script, adds a node without an error. */
	static bool Adds(TFunction<FGuid()>&& Add)
	{
		FGuid ID;
		return AddNode(MoveTemp(Add), ID).IsEmpty() && ID.IsValid();
	}

	/** @return true if Add, called from script, raises an error containing Message and returns an invalid ID. */
	static bool Refuses(TFunction<FGuid()>&& Add, const TCHAR* Message)
	{
		FGuid ID;
		return AddNode(MoveTemp(Add), ID).Contains(Message) && !ID.IsValid();
	}

	/** Calls Add inside a script frame. @return the raised errors, empty when none; OutState is the added state. */
	static FString AddState(TFunction<UStateTreeState*()>&& Add, UStateTreeState*& OutState)
	{
		return CaptureScriptErrors([&Add, &OutState]()
			{
				OutState = Add();
			});
	}

	static UStateTreeTestRestrictiveSchema& UseRestrictiveSchema(UStateTreeEditorData& EditorData, const FBlueprintNodeClasses& Classes)
	{
		UStateTreeTestRestrictiveSchema* Schema = NewObject<UStateTreeTestRestrictiveSchema>(&EditorData);
		Schema->AllowedStructs = { FTestTask_PrintValue::StaticStruct(), FTestCondition_PrintValue::StaticStruct(),
			FStateTreeFloatInputConsideration::StaticStruct(), FTestEval_A::StaticStruct() };
		Schema->AllowedClasses = { Classes.Task, Classes.Condition, Classes.Consideration, Classes.Evaluator };
		EditorData.Schema = Schema;
		return *Schema;
	}
}

struct FStateTreeTest_SchemaScripting_Queries : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		const Private::FBlueprintNodeClasses Classes = Private::MakeBlueprintNodeClasses();
		AITEST_TRUE(TEXT("The Blueprint node classes are created"), Classes.Task && Classes.OtherTask);
		UStateTreeTestRestrictiveSchema* Schema = NewObject<UStateTreeTestRestrictiveSchema>();
		Schema->AllowedStructs = { FTestTask_PrintValue::StaticStruct() };
		Schema->AllowedClasses = { Classes.Task };
		Schema->ContextDataDescs = { FStateTreeExternalDataDesc(FName("Owner"), UObject::StaticClass(), FGuid::NewGuid()) };
		Schema->bAllowOptionalFeatures = false;
		Schema->bAllowMultipleTasks = false;
		Schema->bAllowScheduledTick = true;

		const FName ScriptFunctions[] = { FName("IsNodeStructAllowed"), FName("IsNodeClassAllowed"), FName("IsExternalDataTypeAllowed"),
			FName("GetContextDataDescriptors"), FName("IsScheduledTickAllowed"), FName("IsStateSelectionAllowed"), FName("IsStateTypeAllowed"),
			FName("AllowEnterConditions"), FName("AllowUtilityConsiderations"), FName("AllowEvaluators"), FName("AllowMultipleTasks"),
			FName("AllowGlobalParameters"), FName("AllowTasksCompletion") };
		for (const FName FunctionName : ScriptFunctions)
		{
			const UFunction* Function = Schema->FindFunction(FunctionName);
			AITEST_TRUE(*FString::Printf(TEXT("%s is callable from Python"), *FunctionName.ToString()), Function != nullptr && Function->HasMetaData(TEXT("PythonCallable")));
		}

		bool bAnswer = false;
		AITEST_TRUE(TEXT("An allowed struct answers without an error"), CaptureScriptErrors([Schema, &bAnswer]()
			{
				bAnswer = Schema->IsNodeStructAllowed(FTestTask_PrintValue::StaticStruct());
			}).IsEmpty());
		AITEST_TRUE(TEXT("The schema allows the listed struct"), bAnswer);
		AITEST_FALSE(TEXT("The schema refuses another struct"), Schema->IsNodeStructAllowed(FTestTask_StopTree::StaticStruct()));
		AITEST_TRUE(TEXT("The schema allows the listed class"), Schema->IsNodeClassAllowed(Classes.Task));
		AITEST_FALSE(TEXT("The schema refuses another class"), Schema->IsNodeClassAllowed(Classes.OtherTask));
		AITEST_TRUE(TEXT("External data of a class is allowed"), Schema->IsExternalDataTypeAllowed(UObject::StaticClass()));
		AITEST_FALSE(TEXT("External data of a struct is refused"), Schema->IsExternalDataTypeAllowed(FTestTask_PrintValue::StaticStruct()));
		AITEST_TRUE(TEXT("A state type the schema allows"), Schema->IsStateTypeAllowed(EStateTreeStateType::State));
		AITEST_FALSE(TEXT("A state type the schema refuses"), Schema->IsStateTypeAllowed(EStateTreeStateType::Linked));
		AITEST_TRUE(TEXT("A selection behavior the schema allows"), Schema->IsStateSelectionAllowed(EStateTreeStateSelectionBehavior::TryEnterState));
		AITEST_FALSE(TEXT("A selection behavior the schema refuses"), Schema->IsStateSelectionAllowed(EStateTreeStateSelectionBehavior::TrySelectChildrenAtRandom));
		AITEST_TRUE(TEXT("Scheduled tick follows the schema"), Schema->IsScheduledTickAllowed());

		const TArray<FStateTreeExternalDataDesc> ContextData = Schema->GetContextDataDescriptors();
		AITEST_EQUAL(TEXT("The context data is the schema's"), ContextData.Num(), 1);
		AITEST_EQUAL(TEXT("The context data keeps its name"), ContextData[0].Name, FName("Owner"));
		AITEST_TRUE(TEXT("The context data keeps its type"), ContextData[0].Struct == UObject::StaticClass());
		AITEST_TRUE(TEXT("A schema without context data returns none"), NewObject<UStateTreeTestRestrictiveSchema>()->GetContextDataDescriptors().IsEmpty());

		AITEST_FALSE(TEXT("Enter conditions follow the schema"), Schema->AllowEnterConditions());
		AITEST_FALSE(TEXT("Utility considerations follow the schema"), Schema->AllowUtilityConsiderations());
		AITEST_FALSE(TEXT("Evaluators follow the schema"), Schema->AllowEvaluators());
		AITEST_FALSE(TEXT("Multiple tasks follow the schema"), Schema->AllowMultipleTasks());
		AITEST_FALSE(TEXT("Global parameters follow the schema"), Schema->AllowGlobalParameters());
		AITEST_FALSE(TEXT("Task completion follows the schema"), Schema->AllowTasksCompletion());

		bAnswer = true;
		AITEST_TRUE(TEXT("A None struct raises"), CaptureScriptErrors([Schema, &bAnswer]()
			{
				bAnswer = Schema->IsNodeStructAllowed(nullptr);
			}).Contains(TEXT("was asked about None")));
		AITEST_FALSE(TEXT("A None struct is not allowed"), bAnswer);
		bAnswer = true;
		AITEST_TRUE(TEXT("A None class raises"), CaptureScriptErrors([Schema, &bAnswer]()
			{
				bAnswer = Schema->IsNodeClassAllowed(nullptr);
			}).Contains(TEXT("was asked about None")));
		AITEST_FALSE(TEXT("A None class is not allowed"), bAnswer);
		bAnswer = true;
		AITEST_TRUE(TEXT("A None external item raises"), CaptureScriptErrors([Schema, &bAnswer]()
			{
				bAnswer = Schema->IsExternalDataTypeAllowed(nullptr);
			}).Contains(TEXT("was asked about None")));
		AITEST_FALSE(TEXT("A None external item is not allowed"), bAnswer);
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_SchemaScripting_Queries, "System.StateTree.SchemaScripting.Queries");

struct FStateTreeTest_SchemaScripting_AddersEnforceSchema : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		// Transition condition edits open an editor transaction when there is an editor.
		TOptional<FScopedTestTransactionBuffer> Transactions;
		if (GEditor)
		{
			Transactions.Emplace();
		}
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData* EditorData = Cast<UStateTreeEditorData>(StateTree.EditorData);
		AITEST_NOT_NULL(TEXT("The tree has editor data"), EditorData);
		const Private::FBlueprintNodeClasses Classes = Private::MakeBlueprintNodeClasses();
		AITEST_TRUE(TEXT("The Blueprint node classes are created"), Classes.Task && Classes.OtherTask && Classes.Condition && Classes.Consideration && Classes.Evaluator);
		UStateTreeTestRestrictiveSchema& Schema = Private::UseRestrictiveSchema(*EditorData, Classes);
		UStateTreeState& Root = EditorData->AddSubTree(FName("Root"));
		UStateTreeState& Child = Root.AddChildState(FName("Child"));
		using Private::Adds;
		using Private::Refuses;

		AITEST_TRUE(TEXT("An allowed task is added"), Adds([&Root]() { return Root.K2_AddTask(FTestTask_PrintValue::StaticStruct()); }));
		AITEST_TRUE(TEXT("An allowed Blueprint task is added"), Adds([&Root, &Classes]() { return Root.K2_AddBlueprintTask(Classes.Task); }));
		AITEST_TRUE(TEXT("An allowed enter condition is added"), Adds([&Root]() { return Root.K2_AddEnterCondition(FTestCondition_PrintValue::StaticStruct()); }));
		AITEST_TRUE(TEXT("An allowed Blueprint enter condition is added"), Adds([&Root, &Classes]() { return Root.K2_AddBlueprintEnterCondition(Classes.Condition); }));
		AITEST_TRUE(TEXT("An allowed consideration is added"), Adds([&Root]() { return Root.K2_AddConsideration(FStateTreeFloatInputConsideration::StaticStruct()); }));
		AITEST_TRUE(TEXT("An allowed Blueprint consideration is added"), Adds([&Root, &Classes]() { return Root.K2_AddBlueprintConsideration(Classes.Consideration); }));
		AITEST_TRUE(TEXT("An allowed evaluator is added"), Adds([EditorData]() { return EditorData->K2_AddEvaluator(FTestEval_A::StaticStruct()); }));
		AITEST_TRUE(TEXT("An allowed Blueprint evaluator is added"), Adds([EditorData, &Classes]() { return EditorData->K2_AddBlueprintEvaluator(Classes.Evaluator); }));
		AITEST_TRUE(TEXT("An allowed global task is added"), Adds([EditorData]() { return EditorData->K2_AddGlobalTask(FTestTask_PrintValue::StaticStruct()); }));
		AITEST_TRUE(TEXT("An allowed Blueprint global task is added"), Adds([EditorData, &Classes]() { return EditorData->K2_AddBlueprintGlobalTask(Classes.Task); }));
		const FGuid Transition = Root.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::Succeeded).ID;
		AITEST_TRUE(TEXT("An allowed transition condition is added"), Adds([&Root, Transition]() { return Root.K2_AddTransitionCondition(Transition, FTestCondition_PrintValue::StaticStruct()); }));
		AITEST_TRUE(TEXT("An allowed Blueprint transition condition is added"), Adds([&Root, Transition, &Classes]() { return Root.K2_AddBlueprintTransitionCondition(Transition, Classes.Condition); }));

		const int32 TaskCount = Root.Tasks.Num();
		const int32 TransitionConditionCount = Root.Transitions[0].Conditions.Num();
		const int32 ConditionCount = Root.EnterConditions.Num();
		const int32 ConsiderationCount = Root.Considerations.Num();
		const int32 EvaluatorCount = EditorData->Evaluators.Num();
		const int32 GlobalTaskCount = EditorData->GlobalTasks.Num();

		AITEST_TRUE(TEXT("A nested state uses the tree's schema"), Refuses([&Child]() { return Child.K2_AddTask(FTestTask_StopTree::StaticStruct()); }, TEXT("does not allow task 'TestTask_StopTree'")));
		AITEST_TRUE(TEXT("A task the schema refuses"), Refuses([&Root]() { return Root.K2_AddTask(FTestTask_StopTree::StaticStruct()); }, TEXT("does not allow task 'TestTask_StopTree'")));
		AITEST_TRUE(TEXT("An enter condition the schema refuses"), Refuses([&Root]() { return Root.K2_AddEnterCondition(FTestCondition_PropertyRefOnNodeAndInstance::StaticStruct()); }, TEXT("does not allow enter condition 'TestCondition_PropertyRefOnNodeAndInstance'")));
		AITEST_TRUE(TEXT("A consideration the schema refuses"), Refuses([&Root]() { return Root.K2_AddConsideration(FStateTreeEnumInputConsideration::StaticStruct()); }, TEXT("does not allow consideration 'StateTreeEnumInputConsideration'")));
		AITEST_TRUE(TEXT("An evaluator the schema refuses"), Refuses([EditorData]() { return EditorData->K2_AddEvaluator(FTestEval_Custom::StaticStruct()); }, TEXT("does not allow evaluator 'TestEval_Custom'")));
		AITEST_TRUE(TEXT("A global task the schema refuses"), Refuses([EditorData]() { return EditorData->K2_AddGlobalTask(FTestTask_StopTree::StaticStruct()); }, TEXT("does not allow global task 'TestTask_StopTree'")));
		AITEST_TRUE(TEXT("A transition condition the schema refuses"), Refuses([&Root, Transition]() { return Root.K2_AddTransitionCondition(Transition, FTestCondition_PropertyRefOnNodeAndInstance::StaticStruct()); }, TEXT("does not allow transition condition 'TestCondition_PropertyRefOnNodeAndInstance'")));

		const TArray<TObjectPtr<const UClass>> AllowedClasses = Schema.AllowedClasses;
		Schema.AllowedClasses.Reset();
		AITEST_TRUE(TEXT("A Blueprint task the schema refuses"), Refuses([&Root, &Classes]() { return Root.K2_AddBlueprintTask(Classes.Task); }, *FString::Printf(TEXT("does not allow Blueprint task '%s'"), *GetNameSafe(Classes.Task))));
		AITEST_TRUE(TEXT("A Blueprint enter condition the schema refuses"), Refuses([&Root, &Classes]() { return Root.K2_AddBlueprintEnterCondition(Classes.Condition); }, *FString::Printf(TEXT("does not allow Blueprint enter condition '%s'"), *GetNameSafe(Classes.Condition))));
		AITEST_TRUE(TEXT("A Blueprint consideration the schema refuses"), Refuses([&Root, &Classes]() { return Root.K2_AddBlueprintConsideration(Classes.Consideration); }, *FString::Printf(TEXT("does not allow Blueprint consideration '%s'"), *GetNameSafe(Classes.Consideration))));
		AITEST_TRUE(TEXT("A Blueprint evaluator the schema refuses"), Refuses([EditorData, &Classes]() { return EditorData->K2_AddBlueprintEvaluator(Classes.Evaluator); }, *FString::Printf(TEXT("does not allow Blueprint evaluator '%s'"), *GetNameSafe(Classes.Evaluator))));
		AITEST_TRUE(TEXT("A Blueprint global task the schema refuses"), Refuses([EditorData, &Classes]() { return EditorData->K2_AddBlueprintGlobalTask(Classes.Task); }, *FString::Printf(TEXT("does not allow Blueprint global task '%s'"), *GetNameSafe(Classes.Task))));
		AITEST_TRUE(TEXT("A Blueprint transition condition the schema refuses"), Refuses([&Root, Transition, &Classes]() { return Root.K2_AddBlueprintTransitionCondition(Transition, Classes.Condition); }, *FString::Printf(TEXT("does not allow Blueprint transition condition '%s'"), *GetNameSafe(Classes.Condition))));
		Schema.AllowedClasses = AllowedClasses;

		AITEST_TRUE(TEXT("A None task"), Refuses([&Root]() { return Root.K2_AddTask(nullptr); }, TEXT("Pass the task struct to add; got None.")));
		AITEST_TRUE(TEXT("A None Blueprint task"), Refuses([&Root]() { return Root.K2_AddBlueprintTask(nullptr); }, TEXT("Pass the Blueprint task class to add; got None.")));
		AITEST_TRUE(TEXT("A None enter condition"), Refuses([&Root]() { return Root.K2_AddEnterCondition(nullptr); }, TEXT("Pass the enter condition struct to add; got None.")));
		AITEST_TRUE(TEXT("A None Blueprint enter condition"), Refuses([&Root]() { return Root.K2_AddBlueprintEnterCondition(nullptr); }, TEXT("Pass the Blueprint enter condition class to add; got None.")));
		AITEST_TRUE(TEXT("A None consideration"), Refuses([&Root]() { return Root.K2_AddConsideration(nullptr); }, TEXT("Pass the consideration struct to add; got None.")));
		AITEST_TRUE(TEXT("A None Blueprint consideration"), Refuses([&Root]() { return Root.K2_AddBlueprintConsideration(nullptr); }, TEXT("Pass the Blueprint consideration class to add; got None.")));
		AITEST_TRUE(TEXT("A None evaluator"), Refuses([EditorData]() { return EditorData->K2_AddEvaluator(nullptr); }, TEXT("Pass the evaluator struct to add; got None.")));
		AITEST_TRUE(TEXT("A None Blueprint evaluator"), Refuses([EditorData]() { return EditorData->K2_AddBlueprintEvaluator(nullptr); }, TEXT("Pass the Blueprint evaluator class to add; got None.")));
		AITEST_TRUE(TEXT("A None global task"), Refuses([EditorData]() { return EditorData->K2_AddGlobalTask(nullptr); }, TEXT("Pass the global task struct to add; got None.")));
		AITEST_TRUE(TEXT("A None Blueprint global task"), Refuses([EditorData]() { return EditorData->K2_AddBlueprintGlobalTask(nullptr); }, TEXT("Pass the Blueprint global task class to add; got None.")));
		AITEST_TRUE(TEXT("A None transition condition"), Refuses([&Root, Transition]() { return Root.K2_AddTransitionCondition(Transition, nullptr); }, TEXT("Pass the transition condition struct to add; got None.")));
		AITEST_TRUE(TEXT("A None Blueprint transition condition"), Refuses([&Root, Transition]() { return Root.K2_AddBlueprintTransitionCondition(Transition, nullptr); }, TEXT("Pass the Blueprint transition condition class to add; got None.")));

		AITEST_TRUE(TEXT("A condition struct as a task"), Refuses([&Root]() { return Root.K2_AddTask(FTestCondition_PrintValue::StaticStruct()); }, TEXT("is not a State Tree task struct")));
		AITEST_TRUE(TEXT("A task struct as an enter condition"), Refuses([&Root]() { return Root.K2_AddEnterCondition(FTestTask_PrintValue::StaticStruct()); }, TEXT("is not a State Tree enter condition struct")));
		AITEST_TRUE(TEXT("A task struct as a consideration"), Refuses([&Root]() { return Root.K2_AddConsideration(FTestTask_PrintValue::StaticStruct()); }, TEXT("is not a State Tree consideration struct")));
		AITEST_TRUE(TEXT("A task struct as an evaluator"), Refuses([EditorData]() { return EditorData->K2_AddEvaluator(FTestTask_PrintValue::StaticStruct()); }, TEXT("is not a State Tree evaluator struct")));
		AITEST_TRUE(TEXT("A condition struct as a global task"), Refuses([EditorData]() { return EditorData->K2_AddGlobalTask(FTestCondition_PrintValue::StaticStruct()); }, TEXT("is not a State Tree global task struct")));
		AITEST_TRUE(TEXT("A task struct as a transition condition"), Refuses([&Root, Transition]() { return Root.K2_AddTransitionCondition(Transition, FTestTask_PrintValue::StaticStruct()); }, TEXT("is not a State Tree transition condition struct")));
		AITEST_TRUE(TEXT("A condition wrapper as a transition condition"), Refuses([&Root, Transition]() { return Root.K2_AddTransitionCondition(Transition, FStateTreeBlueprintConditionWrapper::StaticStruct()); }, TEXT("add the Blueprint class instead")));
		AITEST_TRUE(TEXT("An abstract Blueprint transition condition"), Refuses([&Root, Transition]() { return Root.K2_AddBlueprintTransitionCondition(Transition, UStateTreeConditionBlueprintBase::StaticClass()); }, TEXT("Blueprint transition condition class 'StateTreeConditionBlueprintBase' is abstract")));
		AITEST_TRUE(TEXT("The base condition struct as a transition condition"), Refuses([&Root, Transition]() { return Root.K2_AddTransitionCondition(Transition, FStateTreeConditionBase::StaticStruct()); },
			TEXT("'StateTreeConditionBase' is a base State Tree transition condition struct without instance data, which the compiler refuses; pass a struct derived from it.")));

		AITEST_TRUE(TEXT("A task wrapper"), Refuses([&Root]() { return Root.K2_AddTask(FStateTreeBlueprintTaskWrapper::StaticStruct()); }, TEXT("add the Blueprint class instead")));
		AITEST_TRUE(TEXT("A condition wrapper"), Refuses([&Root]() { return Root.K2_AddEnterCondition(FStateTreeBlueprintConditionWrapper::StaticStruct()); }, TEXT("add the Blueprint class instead")));
		AITEST_TRUE(TEXT("A consideration wrapper"), Refuses([&Root]() { return Root.K2_AddConsideration(FStateTreeBlueprintConsiderationWrapper::StaticStruct()); }, TEXT("add the Blueprint class instead")));
		AITEST_TRUE(TEXT("An evaluator wrapper"), Refuses([EditorData]() { return EditorData->K2_AddEvaluator(FStateTreeBlueprintEvaluatorWrapper::StaticStruct()); }, TEXT("add the Blueprint class instead")));
		AITEST_TRUE(TEXT("A global task wrapper"), Refuses([EditorData]() { return EditorData->K2_AddGlobalTask(FStateTreeBlueprintTaskWrapper::StaticStruct()); }, TEXT("add the Blueprint class instead")));

		AITEST_TRUE(TEXT("An abstract Blueprint task"), Refuses([&Root]() { return Root.K2_AddBlueprintTask(UStateTreeTaskBlueprintBase::StaticClass()); }, TEXT("Blueprint task class 'StateTreeTaskBlueprintBase' is abstract")));
		AITEST_TRUE(TEXT("An abstract Blueprint enter condition"), Refuses([&Root]() { return Root.K2_AddBlueprintEnterCondition(UStateTreeConditionBlueprintBase::StaticClass()); }, TEXT("Blueprint enter condition class 'StateTreeConditionBlueprintBase' is abstract")));
		AITEST_TRUE(TEXT("An abstract Blueprint consideration"), Refuses([&Root]() { return Root.K2_AddBlueprintConsideration(UStateTreeConsiderationBlueprintBase::StaticClass()); }, TEXT("Blueprint consideration class 'StateTreeConsiderationBlueprintBase' is abstract")));
		AITEST_TRUE(TEXT("An abstract Blueprint evaluator"), Refuses([EditorData]() { return EditorData->K2_AddBlueprintEvaluator(UStateTreeEvaluatorBlueprintBase::StaticClass()); }, TEXT("Blueprint evaluator class 'StateTreeEvaluatorBlueprintBase' is abstract")));
		AITEST_TRUE(TEXT("An abstract Blueprint global task"), Refuses([EditorData]() { return EditorData->K2_AddBlueprintGlobalTask(UStateTreeTaskBlueprintBase::StaticClass()); }, TEXT("Blueprint global task class 'StateTreeTaskBlueprintBase' is abstract")));

		Schema.bAllowOptionalFeatures = false;
		AITEST_TRUE(TEXT("Enter conditions the schema forbids"), Refuses([&Root]() { return Root.K2_AddEnterCondition(FTestCondition_PrintValue::StaticStruct()); }, TEXT("does not allow enter conditions.")));
		AITEST_TRUE(TEXT("Blueprint enter conditions the schema forbids"), Refuses([&Root, &Classes]() { return Root.K2_AddBlueprintEnterCondition(Classes.Condition); }, TEXT("does not allow enter conditions.")));
		AITEST_TRUE(TEXT("Considerations the schema forbids"), Refuses([&Root]() { return Root.K2_AddConsideration(FStateTreeFloatInputConsideration::StaticStruct()); }, TEXT("does not allow utility considerations.")));
		AITEST_TRUE(TEXT("Blueprint considerations the schema forbids"), Refuses([&Root, &Classes]() { return Root.K2_AddBlueprintConsideration(Classes.Consideration); }, TEXT("does not allow utility considerations.")));
		AITEST_TRUE(TEXT("Evaluators the schema forbids"), Refuses([EditorData]() { return EditorData->K2_AddEvaluator(FTestEval_A::StaticStruct()); }, TEXT("does not allow evaluators.")));
		AITEST_TRUE(TEXT("Blueprint evaluators the schema forbids"), Refuses([EditorData, &Classes]() { return EditorData->K2_AddBlueprintEvaluator(Classes.Evaluator); }, TEXT("does not allow evaluators.")));
		AITEST_TRUE(TEXT("A schema that forbids enter conditions still allows transition conditions, as the editor does"), Adds([&Root, Transition]() { return Root.K2_AddTransitionCondition(Transition, FTestCondition_PrintValue::StaticStruct()); }));
		AITEST_TRUE(TEXT("And Blueprint transition conditions"), Adds([&Root, Transition, &Classes]() { return Root.K2_AddBlueprintTransitionCondition(Transition, Classes.Condition); }));
		Schema.bAllowOptionalFeatures = true;

		Schema.bAllowMultipleTasks = false;
		AITEST_TRUE(TEXT("A task list the schema replaces with a single task"), Refuses([&Root]() { return Root.K2_AddTask(FTestTask_PrintValue::StaticStruct()); }, TEXT("gives each state a single task")));
		AITEST_TRUE(TEXT("A Blueprint task too"), Refuses([&Root, &Classes]() { return Root.K2_AddBlueprintTask(Classes.Task); }, TEXT("gives each state a single task")));
		Schema.bAllowMultipleTasks = true;

		AITEST_FALSE(TEXT("A C++ caller outside a script frame gets an invalid ID for a refused task, without an error"), Root.K2_AddTask(FTestTask_StopTree::StaticStruct()).IsValid());
		AITEST_FALSE(TEXT("A C++ caller outside a script frame gets an invalid ID for a refused Blueprint task, without an error"), Root.K2_AddBlueprintTask(Classes.OtherTask).IsValid());

		AITEST_EQUAL(TEXT("Refusals add no task"), Root.Tasks.Num(), TaskCount);
		AITEST_EQUAL(TEXT("Refusals add no enter condition"), Root.EnterConditions.Num(), ConditionCount);
		AITEST_EQUAL(TEXT("Refusals add no consideration"), Root.Considerations.Num(), ConsiderationCount);
		AITEST_EQUAL(TEXT("Refusals add no evaluator"), EditorData->Evaluators.Num(), EvaluatorCount);
		AITEST_EQUAL(TEXT("Refusals add no global task"), EditorData->GlobalTasks.Num(), GlobalTaskCount);
		AITEST_EQUAL(TEXT("Refusals add no transition condition; the two added while enter conditions were forbidden are the only new ones"), Root.Transitions[0].Conditions.Num(), TransitionConditionCount + 2);
		AITEST_TRUE(TEXT("Child has no refused task"), Child.Tasks.IsEmpty());

		Schema.bAllowMultipleTasks = false;
		AITEST_TRUE(TEXT("Global tasks are not per state, so a single-task schema still allows them"), Adds([EditorData]() { return EditorData->K2_AddGlobalTask(FTestTask_PrintValue::StaticStruct()); }));

		EditorData->Schema = nullptr;
		AITEST_TRUE(TEXT("Without a schema any task is added, as in the node picker"), Adds([&Root]() { return Root.K2_AddTask(FTestTask_StopTree::StaticStruct()); }));
		AITEST_TRUE(TEXT("Without a schema any Blueprint task is added"), Adds([&Root, &Classes]() { return Root.K2_AddBlueprintTask(Classes.OtherTask); }));
		AITEST_TRUE(TEXT("Without a schema the node type is still checked"), Refuses([&Root]() { return Root.K2_AddTask(FTestCondition_PrintValue::StaticStruct()); }, TEXT("is not a State Tree task struct")));
		AITEST_TRUE(TEXT("Without a schema an abstract class is still refused"), Refuses([&Root]() { return Root.K2_AddBlueprintTask(UStateTreeTaskBlueprintBase::StaticClass()); }, TEXT("is abstract")));
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_SchemaScripting_AddersEnforceSchema, "System.StateTree.SchemaScripting.AddersEnforceSchema");

struct FStateTreeTest_SchemaScripting_StateTypes : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData* EditorData = Cast<UStateTreeEditorData>(StateTree.EditorData);
		AITEST_NOT_NULL(TEXT("The tree has editor data"), EditorData);
		Private::UseRestrictiveSchema(*EditorData, Private::MakeBlueprintNodeClasses());

		UStateTreeState* Root = nullptr;
		AITEST_TRUE(TEXT("An allowed subtree type is added from script"), Private::AddState([EditorData]() { return EditorData->K2_AddSubTree(FName("Root"), EStateTreeStateType::State); }, Root).IsEmpty());
		AITEST_NOT_NULL(TEXT("The subtree is returned"), Root);

		UStateTreeState* Refused = Root;
		const int32 SubTreeCount = EditorData->SubTrees.Num();
		AITEST_TRUE(TEXT("A subtree type the schema refuses raises"), Private::AddState([EditorData]() { return EditorData->K2_AddSubTree(FName("Linked"), EStateTreeStateType::Linked); }, Refused).Contains(TEXT("does not allow state type 'EStateTreeStateType::Linked'")));
		AITEST_NULL(TEXT("A refused subtree returns None"), Refused);
		AITEST_EQUAL(TEXT("A refused subtree is not added"), EditorData->SubTrees.Num(), SubTreeCount);

		UStateTreeState* Child = nullptr;
		AITEST_TRUE(TEXT("An allowed child type is added from script"), Private::AddState([Root]() { return Root->K2_AddChildState(FName("Child"), EStateTreeStateType::Group); }, Child).IsEmpty());
		AITEST_NOT_NULL(TEXT("The child is returned"), Child);
		Refused = Child;
		const int32 ChildCount = Root->Children.Num();
		AITEST_TRUE(TEXT("A child type the schema refuses raises"), Private::AddState([Root]() { return Root->K2_AddChildState(FName("Linked"), EStateTreeStateType::Linked); }, Refused).Contains(TEXT("does not allow state type")));
		AITEST_NULL(TEXT("A refused child returns None"), Refused);
		AITEST_EQUAL(TEXT("A refused child is not added"), Root->Children.Num(), ChildCount);

		AITEST_NOT_NULL(TEXT("C++ callers keep the state, which the compiler then rejects"), Root->K2_AddChildState(FName("NativeLinked"), EStateTreeStateType::Linked));

		EditorData->Schema = nullptr;
		AITEST_TRUE(TEXT("Without a schema any state type is added"), Private::AddState([Root]() { return Root->K2_AddChildState(FName("AnyLinked"), EStateTreeStateType::Linked); }, Child).IsEmpty() && Child != nullptr);
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_SchemaScripting_StateTypes, "System.StateTree.SchemaScripting.StateTypes");

struct FStateTreeTest_SchemaScripting_StatePath : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData* EditorData = Cast<UStateTreeEditorData>(StateTree.EditorData);
		AITEST_NOT_NULL(TEXT("The tree has editor data"), EditorData);
		UStateTreeState& Root = EditorData->AddSubTree(FName("Root"));
		UStateTreeState* Combat = Root.K2_AddChildState(FName("Combat"), EStateTreeStateType::State);
		AITEST_NOT_NULL(TEXT("A child state is added"), Combat);
		UStateTreeState* Attack = Combat->K2_AddChildState(FName("Attack"), EStateTreeStateType::State);
		AITEST_NOT_NULL(TEXT("A grandchild state is added"), Attack);

		AITEST_TRUE(TEXT("A child's parent is the state it was added to"), Attack->Parent == Combat);
		AITEST_NULL(TEXT("A subtree's root has no parent"), Root.Parent.Get());
		AITEST_EQUAL(TEXT("The path runs from the root"), Attack->GetPath(), FString(TEXT("Root/Combat/Attack")));
		AITEST_EQUAL(TEXT("A root's path is its name"), Root.GetPath(), FString(TEXT("Root")));
		AITEST_TRUE(TEXT("The root state is the subtree's top state"), Attack->GetRootState() == &Root);
		AITEST_TRUE(TEXT("A root is its own root state"), Root.GetRootState() == &Root);

		AITEST_TRUE(TEXT("A child state is removed"), Combat->K2_RemoveChildState(Attack));
		AITEST_NULL(TEXT("A removed state has no parent"), Attack->Parent.Get());
		AITEST_EQUAL(TEXT("A removed state's path is its name"), Attack->GetPath(), FString(TEXT("Attack")));
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_SchemaScripting_StatePath, "System.StateTree.SchemaScripting.StatePath");

} // namespace UE::StateTree::Tests
