// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeTest.h"
#include "StateTreeTestBase.h"
#include "StateTreeTestTypes.h"

#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Application/SlateApplicationBase.h"
#include "Misc/ScopeExit.h"
#include "PropertyBindingPath.h"
#include "PropertyBindingDataView.h"
#include "PropertyBindingExtension.h"
#include "IPropertyAccessEditor.h"
#include "ISinglePropertyView.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "PropertyBindingTypes.h"
#include "StateTreeBindingQuery.h"
#include "StateTreeDelegates.h"
#include "StateTreeEditorData.h"
#include "StateTreeEditorResult.h"
#include "StateTreeEditorPropertyBindings.h"
#include "StateTreeState.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/Object.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

UE_DISABLE_OPTIMIZATION_SHIP

namespace UE::StateTree::Tests
{

namespace
{

const FProperty* FindProperty(const UStruct& InStruct, const FName InName)
{
	return InStruct.FindPropertyByName(InName);
}

} // namespace

struct FStateTreeTest_BindingQuery_PropertyCompatibility : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using namespace UE::PropertyBinding;

		const UStruct& Data = *FTestTask_PrintValueInstanceData::StaticStruct();
		const FProperty* Int = FindProperty(Data, TEXT("Value"));
		const FProperty* OutputInt = FindProperty(Data, TEXT("OutputValue"));
		const FProperty* IntArray = FindProperty(Data, TEXT("ArrayValue"));
		const FProperty* Enum = FindProperty(Data, TEXT("EnterStateRunStatus"));

		AITEST_NOT_NULL(TEXT("Value should exist"), Int);
		AITEST_NOT_NULL(TEXT("OutputValue should exist"), OutputInt);
		AITEST_NOT_NULL(TEXT("ArrayValue should exist"), IntArray);
		AITEST_NOT_NULL(TEXT("EnterStateRunStatus should exist"), Enum);

		auto Compatibility = [](const FProperty* InSource, const FProperty* InTarget)
		{
			return Editor::Bindings::GetPropertyCompatibility(*InSource, *InTarget, nullptr, nullptr);
		};

		AITEST_TRUE(TEXT("An int should be exactly compatible with an int"),
			Compatibility(Int, OutputInt) == EPropertyCompatibility::Compatible);

		AITEST_TRUE(TEXT("An int should not be compatible with an array of ints"),
			Compatibility(Int, IntArray) == EPropertyCompatibility::Incompatible);

		AITEST_TRUE(TEXT("An enum should be promotable to an int, not exactly compatible"),
			Compatibility(Enum, Int) == EPropertyCompatibility::Promotable);

		AITEST_TRUE(TEXT("An int should not be compatible with an enum, which takes only the same enum"),
			Compatibility(Int, Enum) == EPropertyCompatibility::Incompatible);

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_PropertyCompatibility, "System.StateTree.BindingQuery.PropertyCompatibility");

struct FStateTreeTest_BindingQuery_OutputPropertyCompatibility : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using namespace UE::PropertyBinding;

		const UStruct& Data = *FTestTask_OutputBindingsTaskInstanceData::StaticStruct();
		const FProperty* OutputInt = FindProperty(Data, TEXT("OutputInt"));
		const FProperty* InputIntA = FindProperty(Data, TEXT("InputIntA"));
		const FProperty* OutputWrapper = FindProperty(Data, TEXT("OutputIntWrapper"));

		AITEST_NOT_NULL(TEXT("OutputInt should exist"), OutputInt);
		AITEST_NOT_NULL(TEXT("InputIntA should exist"), InputIntA);
		AITEST_NOT_NULL(TEXT("OutputIntWrapper should exist"), OutputWrapper);

		AITEST_TRUE(TEXT("An int output should be compatible with an int destination"),
			Editor::Bindings::GetOutputPropertyCompatibility(*OutputInt, *InputIntA) == EPropertyCompatibility::Compatible);

		AITEST_TRUE(TEXT("A struct output should not be compatible with an int destination"),
			Editor::Bindings::GetOutputPropertyCompatibility(*OutputWrapper, *InputIntA) == EPropertyCompatibility::Incompatible);

		const FProperty* IntArray = FindProperty(*FTestTask_PrintValueInstanceData::StaticStruct(), TEXT("ArrayValue"));
		AITEST_NOT_NULL(TEXT("ArrayValue should exist"), IntArray);
		AITEST_TRUE(TEXT("An int output should not be compatible with an array destination"),
			Editor::Bindings::GetOutputPropertyCompatibility(*OutputInt, *IntArray) == EPropertyCompatibility::Incompatible);

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_OutputPropertyCompatibility, "System.StateTree.BindingQuery.OutputPropertyCompatibility");

struct FStateTreeTest_BindingQuery_StructCompatibility : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		const UStruct& Data = *FTestTask_OutputBindingsTaskInstanceData::StaticStruct();
		const FProperty* Wrapper = FindProperty(Data, TEXT("OutputIntWrapper"));
		const FProperty* Int = FindProperty(Data, TEXT("OutputInt"));

		AITEST_NOT_NULL(TEXT("OutputIntWrapper should exist"), Wrapper);
		AITEST_NOT_NULL(TEXT("OutputInt should exist"), Int);

		AITEST_TRUE(TEXT("A struct should be compatible with a property of that struct"),
			UE::PropertyBinding::IsStructCompatibleWithProperty(FIntWrapper::StaticStruct(), Wrapper));

		AITEST_FALSE(TEXT("A struct should not be compatible with a property of another struct"),
			UE::PropertyBinding::IsStructCompatibleWithProperty(FTestTask_PrintValueInstanceData::StaticStruct(), Wrapper));

		AITEST_FALSE(TEXT("A struct should not be compatible with an int property"),
			UE::PropertyBinding::IsStructCompatibleWithProperty(FIntWrapper::StaticStruct(), Int));

		AITEST_FALSE(TEXT("A null struct should not be compatible with anything"),
			UE::PropertyBinding::IsStructCompatibleWithProperty(nullptr, Wrapper));

		const FObjectProperty* Object = FindFProperty<FObjectProperty>(UStateTreeTest_PropertyObject::StaticClass(), FName("InstancedObject"));
		AITEST_NOT_NULL(TEXT("InstancedObject should be an object property"), Object);

		AITEST_TRUE(TEXT("An object property accepts its exact class"),
			UE::PropertyBinding::IsStructCompatibleWithProperty(UStateTreeTest_PropertyObjectInstanced::StaticClass(), Object));

		AITEST_TRUE(TEXT("An object property accepts a derived source class"),
			UE::PropertyBinding::IsStructCompatibleWithProperty(UStateTreeTest_PropertyObjectInstancedWithB::StaticClass(), Object));

		AITEST_FALSE(TEXT("An object property rejects a source superclass"),
			UE::PropertyBinding::IsStructCompatibleWithProperty(UObject::StaticClass(), Object));

		AITEST_FALSE(TEXT("An object property rejects an unrelated source class"),
			UE::PropertyBinding::IsStructCompatibleWithProperty(UStateTreeTest_PropertyObject2::StaticClass(), Object));

		AITEST_FALSE(TEXT("An object property rejects a null source class"),
			UE::PropertyBinding::IsStructCompatibleWithProperty(nullptr, Object));

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_StructCompatibility, "System.StateTree.BindingQuery.StructCompatibility");

struct FStateTreeTest_BindingQuery_CanBeBindingTarget : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		UStateTreeState* State = EditorData.K2_AddSubTree(FName("State"), EStateTreeStateType::State);
		AITEST_NOT_NULL(TEXT("State should be added"), State);

		const FGuid TaskID = State->K2_AddTask(FTestTask_PrintValue::StaticStruct());
		AITEST_TRUE(TEXT("Task should be added"), TaskID.IsValid());

		auto CanBind = [&EditorData](const FGuid InOwnerID, const FName InPropertyName)
		{
			return Editor::Bindings::CanBeBindingTarget(EditorData, FPropertyBindingPath(InOwnerID, InPropertyName)).bSuccess;
		};

		AITEST_TRUE(TEXT("A Parameter property should be a binding target"), CanBind(TaskID, TEXT("Value")));
		AITEST_TRUE(TEXT("An Output property should be a binding target"), CanBind(TaskID, TEXT("OutputValue")));

		AITEST_FALSE(TEXT("A property that does not exist should not be a binding target"),
			CanBind(TaskID, TEXT("NoSuchProperty")));

		const FStateTreeEditorResult Refused = Editor::Bindings::CanBeBindingTarget(EditorData, FPropertyBindingPath(FGuid(), TEXT("Value")));
		AITEST_FALSE(TEXT("An unresolvable owner should fail"), Refused.bSuccess);
		AITEST_TRUE(TEXT("A refusal should carry a message"), Refused.Messages.Num() > 0);

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_CanBeBindingTarget, "System.StateTree.BindingQuery.CanBeBindingTarget");

struct FStateTreeTest_BindingQuery_QueryOptions : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		AITEST_TRUE(TEXT("An empty tree has no bindings"), Editor::Bindings::GetBindings(EditorData).IsEmpty());
		AITEST_TRUE(TEXT("An unknown owner has no properties"), Editor::Bindings::GetBindableProperties(EditorData, FGuid::NewGuid()).IsEmpty());
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		const FGuid SourceID = Root.AddTask<FTestTask_PrintValue>(FName("Source")).ID;
		const FGuid TargetID = Root.AddTask<FTestTask_PrintValue>(FName("Target")).ID;
		const FGuid LaterID = Root.AddTask<FTestTask_PrintValue>(FName("Later")).ID;
		const FPropertyBindingPath Target(TargetID, FName("Value"));
		const TArray<FStateTreeBindingEndpoint> Options = Editor::Bindings::GetBindingOptions(EditorData, Target);
		bool bFoundExact = false;
		bool bFoundPromotion = false;
		bool bSawPromotion = false;
		for (const FStateTreeBindingEndpoint& Option : Options)
		{
			AITEST_TRUE(TEXT("Only earlier sources are offered"), Option.OwnerID != LaterID && Option.OwnerID != TargetID);
			AITEST_FALSE(TEXT("Exact matches precede promotions"), bSawPromotion && Option.Compatibility == EPropertyCompatibility::Compatible);
			bSawPromotion |= Option.Compatibility == EPropertyCompatibility::Promotable;
			bFoundExact |= Option.OwnerID == SourceID && Option.Path == TEXT("Value");
			bFoundPromotion |= Option.OwnerID == SourceID && Option.Path == TEXT("EnterStateRunStatus") && Option.Compatibility == EPropertyCompatibility::Promotable;
			FPropertyBindingPath Source(Option.OwnerID);
			AITEST_TRUE(TEXT("An option's address parses"), Source.FromString(Option.Path));
			AITEST_TRUE(TEXT("Offered value bindings validate"), Editor::Bindings::CanBind(EditorData, FStateTreePropertyPathBinding(Source, Target, false)).bSuccess);
		}

		AITEST_TRUE(TEXT("An exact source was offered"), bFoundExact);
		AITEST_TRUE(TEXT("A numeric promotion was offered"), bFoundPromotion);
		const TArray<FStateTreeBindingEndpoint> ExactOptions = Editor::Bindings::GetBindingOptions(EditorData, Target, true);
		AITEST_TRUE(TEXT("Exact filtering removes the promotion"), ExactOptions.Num() < Options.Num());
		for (const FStateTreeBindingEndpoint& Option : ExactOptions)
		{
			AITEST_TRUE(TEXT("Exact filtering keeps only exact matches"), Option.Compatibility == EPropertyCompatibility::Compatible);
		}

		AITEST_FALSE(TEXT("A later task cannot bypass source scope"), Editor::Bindings::CanBind(EditorData,
			FStateTreePropertyPathBinding(FPropertyBindingPath(LaterID, FName("Value")), Target, false)).bSuccess);
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_QueryOptions, "System.StateTree.BindingQuery.QueryOptions");

struct FStateTreeTest_BindingQuery_EventPayloadOptions : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		Root.bHasRequiredEventToEnter = true;
		Root.RequiredEventToEnter.PayloadStruct = FStateTreeTest_PropertyStruct::StaticStruct();
		const FGuid EventID = Root.GetEventID();
		const FGuid TargetID = Root.AddTask<FTestTask_PrintValue>(FName("Target")).ID;

		const TArray<FPropertyBindingPath> EventProperties = Editor::Bindings::GetBindableProperties(EditorData, EventID);
		const FPropertyBindingPath* PayloadField = EventProperties.FindByPredicate([](const FPropertyBindingPath& Path)
		{
			return Editor::Bindings::PathToScriptString(Path) == TEXT("Payload.A");
		});
		AITEST_NOT_NULL(TEXT("The event's properties include its payload fields"), PayloadField);
		AITEST_TRUE(TEXT("The payload segment records the payload type"),
			PayloadField->GetSegments()[0].GetInstanceStruct() == FStateTreeTest_PropertyStruct::StaticStruct());
		AITEST_TRUE(TEXT("The listed payload field equals the path resolved from its address"),
			*PayloadField == EditorData.ResolveBindingPath(EventID, TEXT("Payload.A")));
		AITEST_FALSE(TEXT("Depth one stops at the payload itself"),
			Editor::Bindings::GetBindableProperties(EditorData, EventID, 1).ContainsByPredicate([](const FPropertyBindingPath& Path)
			{
				return Path.NumSegments() > 1;
			}));

		const FPropertyBindingPath Target(TargetID, FName("Value"));
		const TArray<FStateTreeBindingEndpoint> Options = Editor::Bindings::GetBindingOptions(EditorData, Target, true);
		const FStateTreeBindingEndpoint* PayloadOption = Options.FindByPredicate([EventID](const FStateTreeBindingEndpoint& Option)
		{
			return Option.OwnerID == EventID && Option.Path == TEXT("Payload.A");
		});
		AITEST_NOT_NULL(TEXT("A payload field is offered as a binding source"), PayloadOption);
		const FStateTreePropertyPathBinding Binding(PayloadOption->BindingPath, Target, false);
		AITEST_TRUE(TEXT("The offered payload field validates"), Editor::Bindings::CanBind(EditorData, Binding).bSuccess);
		AITEST_TRUE(TEXT("The offered payload field can be bound"), Editor::Bindings::SetBinding(EditorData, Binding).bSuccess);

		Root.RequiredEventToEnter.PayloadStruct = nullptr;
		AITEST_FALSE(TEXT("An event without a payload type offers no payload fields"),
			Editor::Bindings::GetBindingOptions(EditorData, Target).ContainsByPredicate([EventID](const FStateTreeBindingEndpoint& Option)
			{
				return Option.OwnerID == EventID && Option.Path.StartsWith(TEXT("Payload."));
			}));
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_EventPayloadOptions, "System.StateTree.BindingQuery.EventPayloadOptions");

struct FStateTreeTest_BindingQuery_QueryPreparation : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeTest_BindingEditorData& EditorData = *NewObject<UStateTreeTest_BindingEditorData>(&StateTree);
		EditorData.Schema = CastChecked<UStateTreeEditorData>(StateTree.EditorData)->Schema;
		StateTree.EditorData = &EditorData;
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		const FGuid SourceID = Root.AddTask<FTestTask_PrintValue>(FName("Source")).ID;
		const FGuid TargetID = Root.AddTask<FTestTask_PrintValue>(FName("Target")).ID;
		const FPropertyBindingPath Target(TargetID, FName("Value"));
		EditorData.DataViewLookups.Reset();
		EditorData.FunctionEnumerations = 0;
		const TArray<FStateTreeBindingEndpoint> Options = Editor::Bindings::GetBindingOptions(EditorData, Target);
		AITEST_EQUAL(TEXT("The headless query resolves its target once"), EditorData.DataViewLookups.FindRef(TargetID), 1);
		AITEST_EQUAL(TEXT("The headless query resolves its source root once"), EditorData.DataViewLookups.FindRef(SourceID), 1);
		AITEST_EQUAL(TEXT("The headless query enumerates function templates once"), EditorData.FunctionEnumerations, 1);
		for (const TPair<FGuid, int32>& Lookup : EditorData.DataViewLookups)
		{
			AITEST_EQUAL(TEXT("Candidate checks reuse their source root data"), Lookup.Value, 1);
		}

		bool bFoundSource = false;
		bool bFoundFunction = false;
		for (const FStateTreeBindingEndpoint& Option : Options)
		{
			bFoundSource |= Option.OwnerID == SourceID;
			bFoundFunction |= Option.Owner.DataSource == EStateTreeBindableStructSource::PropertyFunction;
			FPropertyBindingPath Source(Option.OwnerID);
			AITEST_TRUE(TEXT("An option's address parses"), Source.FromString(Option.Path));
			AITEST_TRUE(TEXT("Prepared options agree with fresh write validation"),
				Editor::Bindings::CanBind(EditorData, FStateTreePropertyPathBinding(Source, Target, false)).bSuccess);
		}

		AITEST_TRUE(TEXT("An ordinary source is offered"), bFoundSource);
		AITEST_TRUE(TEXT("Function outputs are still offered"), bFoundFunction);
		Root.Tasks.Swap(0, 1);
		const TArray<FStateTreeBindingEndpoint> UpdatedOptions = Editor::Bindings::GetBindingOptions(EditorData, Target);
		AITEST_FALSE(TEXT("A subsequent query observes the changed execution order"), UpdatedOptions.ContainsByPredicate([SourceID](const FStateTreeBindingEndpoint& Option)
		{
			return Option.OwnerID == SourceID;
		}));
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_QueryPreparation, "System.StateTree.BindingQuery.QueryPreparation");

struct FStateTreeTest_BindingQuery_PathAddresses : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		const FGuid TargetID = Root.AddTask<FTestTask_NestedInputValidation>(FName("Target")).ID;
		const TArray<FPropertyBindingPath> Shallow = Editor::Bindings::GetBindableProperties(EditorData, TargetID, 1);
		const TArray<FPropertyBindingPath> Deep = Editor::Bindings::GetBindableProperties(EditorData, TargetID);
		AITEST_TRUE(TEXT("An uncapped query descends into value structs"), Deep.Num() > Shallow.Num());
		for (const FPropertyBindingPath& Path : Shallow)
		{
			AITEST_EQUAL(TEXT("Depth one returns only top-level fields"), Path.NumSegments(), 1);
		}

		FPropertyBindingPath Path(TargetID);
		AITEST_TRUE(TEXT("An indexed path parses"), Path.FromString(TEXT("InternalName[2].Value")));
		Path.GetMutableSegments()[0].SetDisplayName(FName("Display Name"));
		AITEST_EQUAL(TEXT("Script addresses retain internal names and array indices"), Editor::Bindings::PathToScriptString(Path), FString(TEXT("InternalName[2].Value")));
		const void* Value = &EditorData;
		AITEST_NULL(TEXT("An invalid path has no leaf"), Editor::Bindings::ResolveLeafProperty(EditorData, Path, &Value));
		AITEST_NULL(TEXT("Failed resolution clears the output value"), Value);
		Root.Parameters.Parameters.AddProperty(FName("Object"), EPropertyBagPropertyType::Object, UStateTreeTest_PropertyObjectInstanced::StaticClass());
		FPropertyBindingPath NullObjectPath(Root.Parameters.ID);
		AITEST_TRUE(TEXT("The null-object path parses"), NullObjectPath.FromString(TEXT("Object.A")));
		AITEST_NOT_NULL(TEXT("A null object still exposes its leaf type"), Editor::Bindings::ResolveLeafProperty(EditorData, NullObjectPath, &Value));
		AITEST_NULL(TEXT("A null object does not produce an offset address"), Value);
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_PathAddresses, "System.StateTree.BindingQuery.PathAddresses");

struct FStateTreeTest_BindingQuery_EditRoundTrip : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		const FGuid SourceID = Root.AddTask<FTestTask_PrintValue>(FName("Source")).ID;
		const FGuid TargetID = Root.AddTask<FTestTask_PrintValue>(FName("Target")).ID;
		const FPropertyBindingPath Source(SourceID, FName("Value"));
		const FPropertyBindingPath Target(TargetID, FName("Value"));
		AITEST_TRUE(TEXT("The binding is written"), Editor::Bindings::SetBinding(EditorData, FStateTreePropertyPathBinding(Source, Target, true)).bSuccess);
		const FStateTreePropertyPathBinding* Stored = Editor::Bindings::FindBinding(EditorData, Target);
		AITEST_NOT_NULL(TEXT("The binding can be read back"), Stored);
		AITEST_FALSE(TEXT("Input direction overrides the caller's output flag"), Stored->IsOutputBinding());
		AITEST_TRUE(TEXT("Reapplying a reference to the stored binding is safe"), Editor::Bindings::SetBinding(EditorData, *Stored).bSuccess);
		Stored = Editor::Bindings::FindBinding(EditorData, Target);
		AITEST_NOT_NULL(TEXT("Reapplication preserves the binding"), Stored);
		AITEST_EQUAL(TEXT("Reapplying does not duplicate a binding"), Editor::Bindings::GetBindings(EditorData).Num(), 1);
		AITEST_EQUAL(TEXT("The target state lists the binding"), Editor::Bindings::GetBindings(EditorData, &Root).Num(), 1);
		const FStateTreeBindingInfo Info = Editor::Bindings::MakeBindingInfo(EditorData, *Stored);
		AITEST_TRUE(TEXT("The endpoint exposes the source identity"), Info.Source.OwnerID == SourceID && Info.Source.Path == TEXT("Value"));
		AITEST_TRUE(TEXT("The stored pairing has an exact grade"), Info.Target.Compatibility == EPropertyCompatibility::Compatible);
		AITEST_FALSE(TEXT("An incompatible replacement is refused"), Editor::Bindings::SetBinding(EditorData,
			FStateTreePropertyPathBinding(FPropertyBindingPath(SourceID, FName("ArrayValue")), Target, false)).bSuccess);
		Stored = Editor::Bindings::FindBinding(EditorData, Target);
		AITEST_NOT_NULL(TEXT("Refusal preserves the binding"), Stored);
		AITEST_TRUE(TEXT("Refusal preserves the previous source"), Stored->GetSourcePath() == Source);
		AITEST_TRUE(TEXT("The binding can be cleared"), Editor::Bindings::ClearBinding(EditorData, Target).bSuccess);
		AITEST_NULL(TEXT("The target is unbound"), Editor::Bindings::FindBinding(EditorData, Target));
		AITEST_FALSE(TEXT("Clearing an unbound target reports refusal"), Editor::Bindings::ClearBinding(EditorData, Target).bSuccess);

		Root.Parameters.Parameters.AddProperty(FName("Result"), EPropertyBagPropertyType::Int32);
		const FPropertyBindingPath Parameter(Root.Parameters.ID, FName("Result"));
		const FPropertyBindingPath Output(TargetID, FName("OutputValue"));
		AITEST_TRUE(TEXT("Output usage determines copy direction"), Editor::Bindings::IsOutputBindingTarget(EditorData, Output));
		AITEST_TRUE(TEXT("An output writes into a parameter"), Editor::Bindings::SetBinding(EditorData, FStateTreePropertyPathBinding(Parameter, Output, false)).bSuccess);
		Stored = Editor::Bindings::FindBinding(EditorData, Output);
		AITEST_NOT_NULL(TEXT("The output binding is stored"), Stored);
		AITEST_TRUE(TEXT("The stored output flag is derived"), Stored->IsOutputBinding());
		AITEST_FALSE(TEXT("An output cannot write into a task"), Editor::Bindings::SetBinding(EditorData, FStateTreePropertyPathBinding(Source, Output, true)).bSuccess);
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_EditRoundTrip, "System.StateTree.BindingQuery.EditRoundTrip");

struct FStateTreeTest_BindingQuery_FunctionRoundTrip : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		const FGuid TargetID = Root.AddTask<FTestTask_PrintValue>(FName("Target")).ID;
		const FPropertyBindingPath Target(TargetID, FName("Value"));
		const TArray<FStateTreeBindingEndpoint> Options = Editor::Bindings::GetBindingOptions(EditorData, Target);
		const FStateTreeBindingEndpoint* Function = Options.FindByPredicate([](const FStateTreeBindingEndpoint& Option)
			{
				return Option.Owner.DataSource == EStateTreeBindableStructSource::PropertyFunction;
			});
		AITEST_NOT_NULL(TEXT("A property function is offered"), Function);
		FPropertyBindingPath Source(Function->OwnerID);
		AITEST_TRUE(TEXT("The function's output address parses"), Source.FromString(Function->Path));
		AITEST_TRUE(TEXT("A function template can be bound"), Editor::Bindings::SetBinding(EditorData, FStateTreePropertyPathBinding(Source, Target, false)).bSuccess);
		const FStateTreePropertyPathBinding* Stored = Editor::Bindings::FindBinding(EditorData, Target);
		AITEST_NOT_NULL(TEXT("The function binding is stored"), Stored);
		AITEST_TRUE(TEXT("The binding owns a function instance"), Stored->GetPropertyFunctionNode().IsValid());
		const FGuid InstanceID = Stored->GetSourcePath().GetStructID();
		AITEST_TRUE(TEXT("The instance has its own identity"), InstanceID != Function->OwnerID);
		AITEST_TRUE(TEXT("An existing function binding can be reapplied"), Editor::Bindings::SetBinding(EditorData, *Stored).bSuccess);
		Stored = Editor::Bindings::FindBinding(EditorData, Target);
		AITEST_NOT_NULL(TEXT("Reapplication preserves the function binding"), Stored);
		AITEST_TRUE(TEXT("Reapplying preserves the instance"), Stored->GetSourcePath().GetStructID() == InstanceID);
		const FStateTreePropertyPathBinding Previous = *Stored;
		AITEST_TRUE(TEXT("The function binding can be cleared"), Editor::Bindings::ClearBinding(EditorData, Target).bSuccess);
		FPropertyBindingDataView DataView;
		AITEST_FALSE(TEXT("Clearing removes the function instance"), EditorData.GetBindingDataViewByID(InstanceID, DataView));
		AITEST_FALSE(TEXT("A stale instance cannot be reused"), Editor::Bindings::SetBinding(EditorData, Previous).bSuccess);
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_FunctionRoundTrip, "System.StateTree.BindingQuery.FunctionRoundTrip");

struct FStateTreeTest_BindingQuery_CompletionRoundTrip : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		const FGuid SourceID = Root.AddTask<FTestTask_PrintValue>(FName("Source")).GetNodeID();
		const FGuid TargetID = Root.AddTask<FTestTask_ListenDelegate>(FName("Listener")).ID;
		const FPropertyBindingPath Target(TargetID, FName("Listener"));
		const TArray<FStateTreeBindingEndpoint> Options = Editor::Bindings::GetBindingOptions(EditorData, Target);
		AITEST_TRUE(TEXT("Task completion is offered without choosing the caller's condition"), Options.ContainsByPredicate([SourceID](const FStateTreeBindingEndpoint& Option)
			{
				return Option.OwnerID == SourceID && Option.Path.IsEmpty();
			}));
		FStateTreePropertyPathBinding Binding(FPropertyBindingPath(SourceID), Target, false);
		AITEST_FALSE(TEXT("A task-completion source needs a condition"), Editor::Bindings::CanBind(EditorData, Binding).bSuccess);
		Binding.SetCompletionBinding(ETaskCompletionCondition::Succeeds);
		AITEST_TRUE(TEXT("A task-completion binding validates"), Editor::Bindings::CanBind(EditorData, Binding).bSuccess);
		AITEST_TRUE(TEXT("A task-completion binding is written"), Editor::Bindings::SetBinding(EditorData, Binding).bSuccess);
		const FStateTreePropertyPathBinding* Stored = Editor::Bindings::FindBinding(EditorData, Target);
		AITEST_NOT_NULL(TEXT("The completion binding is stored"), Stored);
		AITEST_TRUE(TEXT("The completion condition is preserved"), Stored->GetCompletionBinding() == ETaskCompletionCondition::Succeeds);
		AITEST_TRUE(TEXT("Whole-task compatibility is reported"), Editor::Bindings::MakeBindingInfo(EditorData, *Stored).Source.Compatibility == EPropertyCompatibility::Compatible);
		Binding.SetCompletionBinding(ETaskCompletionCondition::Fails);
		AITEST_TRUE(TEXT("The condition can change without changing the addresses"), Editor::Bindings::SetBinding(EditorData, Binding).bSuccess);
		Stored = Editor::Bindings::FindBinding(EditorData, Target);
		AITEST_NOT_NULL(TEXT("The updated binding is stored"), Stored);
		AITEST_TRUE(TEXT("The updated condition is stored"), Stored->GetCompletionBinding() == ETaskCompletionCondition::Fails);
		AITEST_EQUAL(TEXT("Replacing a condition leaves one binding"), Editor::Bindings::GetBindings(EditorData).Num(), 1);
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_CompletionRoundTrip, "System.StateTree.BindingQuery.CompletionRoundTrip");

struct FStateTreeTest_BindingQuery_SharedMutationDispatch : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		AITEST_TRUE(TEXT("Slate is initialized"), FSlateApplicationBase::IsInitialized());
		AITEST_NOT_NULL(TEXT("The editor exists"), GEditor);
		AITEST_NOT_NULL(TEXT("The transaction buffer exists"), GEditor->Trans.Get());
		AITEST_FALSE(TEXT("No user transaction is active"), GEditor->Trans->IsActive() || GIsTransacting);
		const TStrongObjectPtr<UTransactor> OriginalTransactions(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestTransactions(NewObject<UTransBuffer>());
		TestTransactions->Initialize(8 * 1024 * 1024);
		GEditor->Trans = TestTransactions.Get();
		ON_SCOPE_EXIT
		{
			GEditor->Trans = OriginalTransactions.Get();
		};

		struct FObservedCachedBindingData : UE::PropertyBinding::FCachedBindingData
		{
			using UE::PropertyBinding::FCachedBindingData::FCachedBindingData;
			int32 WriteCount = 0;
			mutable int32 ValidationCount = 0;
			bool bAllowWrite = false;

			virtual bool ValidateBinding(
				TConstStructView<FPropertyBindingBindableStructDescriptor> InDescriptor,
				const FPropertyBindingPath& InSourcePath,
				const FPropertyBindingPath& InTargetPath,
				const UE::PropertyBinding::FPropertyCreationDescriptor* InNewParameter) const override
			{
				++ValidationCount;
				return bAllowWrite;
			}

			virtual void SetBindingInternal(TConstStructView<FPropertyBindingBindableStructDescriptor> InDescriptor,
				FPropertyBindingPath& InOutSourcePath, const FPropertyBindingPath& InTargetPath) override
			{
				++WriteCount;
				FCachedBindingData::SetBindingInternal(InDescriptor, InOutSourcePath, InTargetPath);
			}
		};

		UStateTree& StateTree = NewStateTree();
		UStateTreeTest_BindingEditorData& EditorData = *NewObject<UStateTreeTest_BindingEditorData>(&StateTree);
		EditorData.Schema = CastChecked<UStateTreeEditorData>(StateTree.EditorData)->Schema;
		StateTree.EditorData = &EditorData;
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		const FGuid SourceID = Root.AddTask<FTestTask_PrintValue>(FName("Source")).ID;
		const FGuid TargetID = Root.AddTask<FTestTask_PrintValue>(FName("Target")).ID;
		const FPropertyBindingPath Target(TargetID, FName("Value"));
		TArray<TInstancedStruct<FPropertyBindingBindableStructDescriptor>> Descriptors;
		EditorData.GetBindableStructs(TargetID, Descriptors);
		const int32 SourceIndex = Descriptors.IndexOfByPredicate([SourceID](const TInstancedStruct<FPropertyBindingBindableStructDescriptor>& Desc)
			{
				return Desc.Get().ID == SourceID;
			});
		AITEST_TRUE(TEXT("The source is available to the picker"), SourceIndex != INDEX_NONE);
		FProperty* SourceProperty = FTestTask_PrintValueInstanceData::StaticStruct()->FindPropertyByName(FName("Value"));
		AITEST_NOT_NULL(TEXT("The source property exists"), SourceProperty);
		UStateTreeTest_PropertyObjectInstanced* PropertyObject = NewObject<UStateTreeTest_PropertyObjectInstanced>();
		FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		const TSharedPtr<ISinglePropertyView> View = PropertyEditor.CreateSingleProperty(PropertyObject, FName("A"), FSinglePropertyParams());
		AITEST_TRUE(TEXT("The property view exists"), View.IsValid());
		FObservedCachedBindingData Cached(&EditorData, Target, View->GetPropertyHandle(), Descriptors);
		const TArray<FBindingChainElement> Chain = {FBindingChainElement(nullptr, SourceIndex), FBindingChainElement(SourceProperty)};
		Cached.AddBinding(Chain);
		AITEST_EQUAL(TEXT("The menu write reaches the shared validator"), Cached.ValidationCount, 1);
		AITEST_EQUAL(TEXT("Refusal does not reach the write step"), Cached.WriteCount, 0);
		AITEST_NULL(TEXT("A refused write does not fall through to insertion"), Editor::Bindings::FindBinding(EditorData, Target));
		Cached.bAllowWrite = true;
		Cached.AddBinding(Chain);
		AITEST_NOT_NULL(TEXT("An accepted menu write creates a binding"), Editor::Bindings::FindBinding(EditorData, Target));
		TInstancedStruct<FPropertyBindingBindableStructDescriptor> ParameterDesc;
		AITEST_TRUE(TEXT("The parameter descriptor exists"), EditorData.GetBindableStructByID(Root.Parameters.ID, ParameterDesc));
		Root.Parameters.Parameters.AddProperty(FName("Existing"), EPropertyBagPropertyType::Int32);
		Root.Parameters.Parameters.SetValueInt32(FName("Existing"), 41);
		int32 ParameterNotifications = 0;
		const FDelegateHandle ParameterHandle = Delegates::OnStateParametersChanged.AddLambda(
			[&StateTree, &ParameterNotifications](const UStateTree& ChangedTree, const FGuid)
			{
				if (&ChangedTree == &StateTree)
				{
					++ParameterNotifications;
				}
			});
		ON_SCOPE_EXIT
		{
			Delegates::OnStateParametersChanged.Remove(ParameterHandle);
		};
		const int32 ParameterCount = Root.Parameters.Parameters.GetNumPropertiesInBag();
		const int32 TransactionCount = TestTransactions->GetQueueLength();
		Cached.bAllowWrite = false;
		Cached.PromoteToParameter(FName("Refused"), ParameterDesc, nullptr);
		AITEST_EQUAL(TEXT("Promotion reaches the same validator"), Cached.ValidationCount, 3);
		AITEST_EQUAL(TEXT("Refused promotion does not commit"), Cached.WriteCount, 1);
		AITEST_EQUAL(TEXT("Refused promotion preserves parameters"), Root.Parameters.Parameters.GetNumPropertiesInBag(), ParameterCount);
		const TValueOrError<int32, EPropertyBagResult> ExistingValue = Root.Parameters.Parameters.GetValueInt32(FName("Existing"));
		AITEST_TRUE(TEXT("The previous parameter remains readable"), ExistingValue.HasValue());
		AITEST_EQUAL(TEXT("Refused promotion preserves parameter values"), ExistingValue.GetValue(), 41);
		AITEST_EQUAL(TEXT("Refused promotion does not broadcast parameter changes"), ParameterNotifications, 0);
		AITEST_EQUAL(TEXT("Refused promotion does not notify a binding change"), EditorData.BindingChangeCount, 1);
		AITEST_EQUAL(TEXT("Refused promotion records no undo entry"), TestTransactions->GetQueueLength(), TransactionCount);
		const FStateTreePropertyPathBinding* Preserved = Editor::Bindings::FindBinding(EditorData, Target);
		AITEST_NOT_NULL(TEXT("Refused promotion preserves the previous binding"), Preserved);
		AITEST_TRUE(TEXT("Refused promotion preserves the previous source"), Preserved->GetSourcePath() == FPropertyBindingPath(SourceID, FName("Value")));
		Cached.bAllowWrite = true;
		Cached.PromoteToParameter(FName("Promoted"), ParameterDesc, nullptr);
		AITEST_EQUAL(TEXT("Promotion uses the same write step"), Cached.WriteCount, 2);
		const FStateTreePropertyPathBinding* Promoted = Editor::Bindings::FindBinding(EditorData, Target);
		AITEST_NOT_NULL(TEXT("Promotion leaves a binding"), Promoted);
		AITEST_TRUE(TEXT("Promotion replaces the source with the created parameter"), Promoted->GetSourcePath().GetStructID() == Root.Parameters.ID);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST_WITH_FLAGS(FStateTreeTest_BindingQuery_SharedMutationDispatch, "System.StateTree.BindingQuery.SharedMutationDispatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

struct FStateTreeTest_BindingQuery_SharedMutationNotifications : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData* Original = Cast<UStateTreeEditorData>(StateTree.EditorData);
		UStateTreeTest_BindingEditorData* EditorData = NewObject<UStateTreeTest_BindingEditorData>(&StateTree);
		EditorData->Schema = Original->Schema;
		StateTree.EditorData = EditorData;
		UStateTreeState& Root = EditorData->AddSubTree(FName("Root"));
		const FGuid SourceID = Root.AddTask<FTestTask_PrintValue>(FName("Source")).ID;
		const FGuid TargetID = Root.AddTask<FTestTask_PrintValue>(FName("Target")).ID;
		const FPropertyBindingPath Target(TargetID, FName("Value"));
		const FStateTreePropertyPathBinding Binding(FPropertyBindingPath(SourceID, FName("Value")), Target, false);
		AITEST_TRUE(TEXT("A valid edit succeeds"), Editor::Bindings::SetBinding(*EditorData, Binding).bSuccess);
		AITEST_EQUAL(TEXT("A valid edit notifies once"), EditorData->BindingChangeCount, 1);
		AITEST_TRUE(TEXT("An identical edit succeeds"), Editor::Bindings::SetBinding(*EditorData, Binding).bSuccess);
		AITEST_EQUAL(TEXT("An identical edit does not notify"), EditorData->BindingChangeCount, 1);
		AITEST_FALSE(TEXT("An invalid edit fails"), Editor::Bindings::SetBinding(*EditorData,
			FStateTreePropertyPathBinding(FPropertyBindingPath(SourceID, FName("ArrayValue")), Target, false)).bSuccess);
		AITEST_EQUAL(TEXT("A refused edit does not notify"), EditorData->BindingChangeCount, 1);
		const FStateTreePropertyPathBinding* Stored = Editor::Bindings::FindBinding(*EditorData, Target);
		AITEST_NOT_NULL(TEXT("The binding survives refusal"), Stored);
		AITEST_TRUE(TEXT("The original binding survives refusal"), Stored->GetSourcePath() == Binding.GetSourcePath());
		AITEST_TRUE(TEXT("Removal succeeds"), Editor::Bindings::ClearBinding(*EditorData, Target).bSuccess);
		AITEST_EQUAL(TEXT("Removal notifies once"), EditorData->BindingChangeCount, 2);
		AITEST_FALSE(TEXT("Removing an absent binding fails"), Editor::Bindings::ClearBinding(*EditorData, Target).bSuccess);
		AITEST_EQUAL(TEXT("Absent removal does not notify"), EditorData->BindingChangeCount, 2);
		const FGuid NestedTargetID = Root.AddTask<FTestTask_NestedInputValidation>(FName("NestedTarget")).ID;
		const FPropertyBindingPath Parent(NestedTargetID, FName("NestedProperty"));
		FPropertyBindingPath Child = Parent;
		Child.AddPathSegment(FName("RequiredInput"));
		AITEST_TRUE(TEXT("A nested task property can be bound"), Editor::Bindings::SetBinding(*EditorData,
			FStateTreePropertyPathBinding(Binding.GetSourcePath(), Child, false)).bSuccess);
		AITEST_FALSE(TEXT("Exact removal does not remove a child"), Editor::Bindings::ClearBinding(*EditorData, Parent, FPropertyBindingBindingCollection::ESearchMode::Exact).bSuccess);
		AITEST_NOT_NULL(TEXT("The child survives exact parent removal"), Editor::Bindings::FindBinding(*EditorData, Child));
		AITEST_TRUE(TEXT("Inclusive removal clears the child"), Editor::Bindings::ClearBinding(*EditorData, Parent).bSuccess);
		AITEST_NULL(TEXT("The child is removed"), Editor::Bindings::FindBinding(*EditorData, Child));
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_SharedMutationNotifications, "System.StateTree.BindingQuery.SharedMutationNotifications");

struct FStateTreeTest_BindingQuery_FunctionSourcePaths : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeTest_BindingEditorData& EditorData = *NewObject<UStateTreeTest_BindingEditorData>(&StateTree);
		EditorData.Schema = CastChecked<UStateTreeEditorData>(StateTree.EditorData)->Schema;
		StateTree.EditorData = &EditorData;
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		const FGuid TargetID = Root.AddTask<FTestTask_PrintValue>(FName("Target")).ID;
		const FPropertyBindingPath Target(TargetID, FName("Value"));
		FGuid FunctionID;
		EditorData.EnumerateBindablePropertyFunctionNodes(
			[&FunctionID](const UScriptStruct* Node, const FStateTreeBindableStructDesc& Desc, const FStateTreeDataView)
			{
				if (Node == FStateTreeTest_MultipleOutputFunction::StaticStruct())
				{
					FunctionID = Desc.ID;
					return EStateTreeVisitor::Break;
				}

				return EStateTreeVisitor::Continue;
			});
		AITEST_TRUE(TEXT("The multiple-output fixture is available"), FunctionID.IsValid());
		FPropertyBindingPath Nested(FunctionID);
		AITEST_TRUE(TEXT("A nested output path parses"), Nested.FromString(TEXT("Nested.A")));
		AITEST_TRUE(TEXT("A nested function output validates"), Editor::Bindings::CanBind(EditorData, FStateTreePropertyPathBinding(Nested, Target, false)).bSuccess);
		AITEST_TRUE(TEXT("Another output on the same function validates"), Editor::Bindings::CanBind(EditorData,
			FStateTreePropertyPathBinding(FPropertyBindingPath(FunctionID, FName("Result")), Target, false)).bSuccess);
		AITEST_FALSE(TEXT("A function input cannot be selected as its output"), Editor::Bindings::CanBind(EditorData,
			FStateTreePropertyPathBinding(FPropertyBindingPath(FunctionID, FName("Input")), Target, false)).bSuccess);
		const TArray<FStateTreeBindingEndpoint> Options = Editor::Bindings::GetBindingOptions(EditorData, Target);
		AITEST_TRUE(TEXT("Nested outputs are offered"), Options.ContainsByPredicate([FunctionID](const FStateTreeBindingEndpoint& Option)
			{
				return Option.OwnerID == FunctionID && Option.Path == TEXT("Nested.A") && Option.Usage == EStateTreePropertyUsage::Output;
			}));
		AITEST_TRUE(TEXT("The nested output can be written"), Editor::Bindings::SetBinding(EditorData, FStateTreePropertyPathBinding(Nested, Target, false)).bSuccess);
		const FStateTreePropertyPathBinding* Stored = Editor::Bindings::FindBinding(EditorData, Target);
		AITEST_NOT_NULL(TEXT("The function instance is stored"), Stored);
		const FGuid InstanceID = Stored->GetSourcePath().GetStructID();
		FStateTreePropertyPathBinding Retargeted = *Stored;
		Retargeted.GetMutableSourcePath() = FPropertyBindingPath(InstanceID, FName("Result"));
		AITEST_FALSE(TEXT("Replacing an instance's source cannot destroy the instance"), Editor::Bindings::SetBinding(EditorData, Retargeted).bSuccess);
		FPropertyBindingDataView InstanceData;
		AITEST_TRUE(TEXT("The refused replacement preserves the instance"), EditorData.GetBindingDataViewByID(InstanceID, InstanceData));
		Stored = Editor::Bindings::FindBinding(EditorData, Target);
		AITEST_NOT_NULL(TEXT("The refused replacement preserves the binding"), Stored);
		AITEST_TRUE(TEXT("The original instance binding can still be reapplied"), Editor::Bindings::SetBinding(EditorData, *Stored).bSuccess);
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_FunctionSourcePaths, "System.StateTree.BindingQuery.FunctionSourcePaths");

} // namespace UE::StateTree::Tests

UE_ENABLE_OPTIMIZATION_SHIP
