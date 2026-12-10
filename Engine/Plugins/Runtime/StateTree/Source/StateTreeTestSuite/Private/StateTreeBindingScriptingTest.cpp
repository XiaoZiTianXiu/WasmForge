// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeTest.h"
#include "StateTreeTestBase.h"
#include "StateTreeTestScriptErrors.h"
#include "StateTreeTestTypes.h"

#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Misc/ScopeExit.h"
#include "PropertyBindingDataView.h"
#include "PropertyBindingPath.h"
#include "PropertyBindingTypes.h"
#include "ScopedTransaction.h"
#include "StateTreeDelegate.h"
#include "StateTreeEditorData.h"
#include "StateTreeEditorResult.h"
#include "StateTreeEditorTypes.h"
#include "StateTreeState.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace UE::StateTree::Tests
{

namespace Private
{
	FString SetBinding(UStateTreeEditorData& EditorData, const FPropertyBindingPath& Target, const FPropertyBindingPath& Source,
		const TOptional<ETaskCompletionCondition> CompletionCondition = {})
	{
		return CaptureScriptErrors([&EditorData, &Target, &Source, CompletionCondition]()
			{
				EditorData.SetBinding(Target, Source, CompletionCondition);
			});
	}

	FString ClearBinding(UStateTreeEditorData& EditorData, const FPropertyBindingPath& Target)
	{
		return CaptureScriptErrors([&EditorData, &Target]()
			{
				EditorData.ClearBinding(Target);
			});
	}

	FString ResolveBindingPath(UStateTreeEditorData& EditorData, const FGuid OwnerID, const FString& Path, FPropertyBindingPath& OutPath)
	{
		return CaptureScriptErrors([&EditorData, OwnerID, &Path, &OutPath]()
			{
				OutPath = EditorData.ResolveBindingPath(OwnerID, Path);
			});
	}

	FString PromoteToParameter(UStateTreeEditorData& EditorData, const FPropertyBindingPath& Target, const UStateTreeState* ParameterState,
		const FName ParameterName, FPropertyBindingPath& OutPath)
	{
		return CaptureScriptErrors([&EditorData, &Target, ParameterState, ParameterName, &OutPath]()
			{
				OutPath = EditorData.PromoteToParameter(Target, ParameterState, ParameterName);
			});
	}

	FString GetBindableProperties(UStateTreeEditorData& EditorData, const FGuid OwnerID, TArray<FStateTreeBindingEndpoint>& OutProperties)
	{
		return CaptureScriptErrors([&EditorData, OwnerID, &OutProperties]()
			{
				OutProperties = EditorData.GetBindableProperties(OwnerID);
			});
	}

	FString GetBindingOptions(UStateTreeEditorData& EditorData, const FPropertyBindingPath& Target, TArray<FStateTreeBindingEndpoint>& OutOptions)
	{
		return CaptureScriptErrors([&EditorData, &Target, &OutOptions]()
			{
				OutOptions = EditorData.GetBindingOptions(Target, false, {});
			});
	}

	FString GetBinding(UStateTreeEditorData& EditorData, const FPropertyBindingPath& Target, bool& bOutFound)
	{
		return CaptureScriptErrors([&EditorData, &Target, &bOutFound]()
			{
				EditorData.GetBinding(Target, bOutFound);
			});
	}
}

struct FStateTreeTest_BindingScripting_QueriesAndEdits : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData* Original = Cast<UStateTreeEditorData>(StateTree.EditorData);
		AITEST_NOT_NULL(TEXT("The tree has editor data"), Original);
		UStateTreeTest_BindingEditorData& EditorData = *NewObject<UStateTreeTest_BindingEditorData>(&StateTree);
		EditorData.Schema = Original->Schema;
		StateTree.EditorData = &EditorData;
		AITEST_TRUE(TEXT("An empty tree has no bindings"), EditorData.GetBindings().IsEmpty());
		TArray<FStateTreeBindingEndpoint> UnknownOwnerProperties;
		AITEST_TRUE(TEXT("An unknown owner raises"), Private::GetBindableProperties(EditorData, FGuid::NewGuid(), UnknownOwnerProperties).Contains(TEXT("does not exist")));
		AITEST_TRUE(TEXT("An unknown owner lists nothing"), UnknownOwnerProperties.IsEmpty());
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		const FGuid SourceID = Root.AddTask<FTestTask_PrintValue>(FName("Source")).ID;
		const FGuid TargetID = Root.AddTask<FTestTask_PrintValue>(FName("Target")).ID;
		const FGuid LaterID = Root.AddTask<FTestTask_PrintValue>(FName("Later")).ID;
		UStateTreeState& Other = EditorData.AddSubTree(FName("Other"));
		const TArray<FStateTreeBindingEndpoint> Properties = EditorData.GetBindableProperties(SourceID);
		AITEST_TRUE(TEXT("Property addresses expose internal names and owner IDs"), Properties.ContainsByPredicate([SourceID](const FStateTreeBindingEndpoint& Endpoint)
		{
			return Endpoint.OwnerID == SourceID && Endpoint.Path == TEXT("Value");
		}));
		const TArray<FStateTreeBindingEndpoint> Targets = EditorData.GetBindableProperties(TargetID);
		const FStateTreeBindingEndpoint* Target = Targets.FindByPredicate([](const FStateTreeBindingEndpoint& Endpoint)
		{
			return Endpoint.Path == TEXT("Value");
		});
		AITEST_NOT_NULL(TEXT("The target property is discovered"), Target);
		AITEST_TRUE(TEXT("The typed target retains its owner"), Target->BindingPath.GetStructID() == TargetID);
		const TArray<FStateTreeBindingEndpoint> Options = EditorData.GetBindingOptions(Target->BindingPath, false, {});
		AITEST_TRUE(TEXT("Compatible sources are offered"), Options.ContainsByPredicate([SourceID](const FStateTreeBindingEndpoint& Endpoint)
		{
			return Endpoint.OwnerID == SourceID && Endpoint.Path == TEXT("Value");
		}));
		const FStateTreeBindingEndpoint* Source = Options.FindByPredicate([SourceID](const FStateTreeBindingEndpoint& Endpoint)
		{
			return Endpoint.OwnerID == SourceID && Endpoint.Path == TEXT("Value");
		});
		AITEST_NOT_NULL(TEXT("The source property is discovered"), Source);
		const TArray<FStateTreeBindingEndpoint> Exact = EditorData.GetBindingOptions(Target->BindingPath, true, 1);
		AITEST_TRUE(TEXT("Exact filtering removes numeric promotions"), !Exact.IsEmpty() && Exact.Num() < Options.Num());
		for (const FStateTreeBindingEndpoint& Endpoint : Exact)
		{
			AITEST_TRUE(TEXT("Only exact matches remain"), Endpoint.Compatibility == EPropertyCompatibility::Compatible);
			AITEST_FALSE(TEXT("Depth one excludes nested fields"), Endpoint.Path.Contains(TEXT(".")));
		}

		AITEST_TRUE(TEXT("The discovered binding validates"), EditorData.CanBind(Target->BindingPath, Source->BindingPath, {}).bSuccess);
		AITEST_EQUAL(TEXT("Queries do not mutate"), EditorData.BindingChangeCount, 0);
		AITEST_TRUE(TEXT("The discovered binding is set"), Private::SetBinding(EditorData, Target->BindingPath, Source->BindingPath).IsEmpty());
		AITEST_EQUAL(TEXT("The shared edit notifies once"), EditorData.BindingChangeCount, 1);
		AITEST_TRUE(TEXT("Reapplying succeeds"), Private::SetBinding(EditorData, Target->BindingPath, Source->BindingPath).IsEmpty());
		AITEST_EQUAL(TEXT("Reapplying does not notify again"), EditorData.BindingChangeCount, 1);
		const FString Refusal = Private::SetBinding(EditorData, Target->BindingPath, FPropertyBindingPath(LaterID, FName("Value")));
		AITEST_FALSE(TEXT("A later task is not accessible"), Refusal.IsEmpty());
		AITEST_TRUE(TEXT("A refusal is raised with its diagnostic"), Refusal.StartsWith(TEXT("Error: ")));
		AITEST_EQUAL(TEXT("Refusal does not notify"), EditorData.BindingChangeCount, 1);
		bool bFound = false;
		const FStateTreeBindingInfo Binding = EditorData.GetBinding(Target->BindingPath, bFound);
		AITEST_TRUE(TEXT("The original binding survives refusal"), bFound && Binding.Source.OwnerID == SourceID && Binding.Source.Path == TEXT("Value"));
		AITEST_FALSE(TEXT("A value binding has no completion condition"), Binding.CompletionCondition.IsSet());
		AITEST_TRUE(TEXT("Readback retains both typed addresses"), Binding.Source.BindingPath == Source->BindingPath && Binding.Target.BindingPath == Target->BindingPath);
		AITEST_EQUAL(TEXT("The target state lists its binding"), EditorData.GetBindings(&Root).Num(), 1);
		AITEST_TRUE(TEXT("Another state does not list that binding"), EditorData.GetBindings(&Other).IsEmpty());
		AITEST_TRUE(TEXT("The readback address can clear the binding"), Private::ClearBinding(EditorData, Binding.Target.BindingPath).IsEmpty());
		AITEST_EQUAL(TEXT("Removal notifies once"), EditorData.BindingChangeCount, 2);
		AITEST_TRUE(TEXT("No bindings remain"), EditorData.GetBindings().IsEmpty());
		AITEST_TRUE(TEXT("Removing an absent binding raises"), Private::ClearBinding(EditorData, Target->BindingPath).Contains(TEXT("no binding to remove")));
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingScripting_QueriesAndEdits, "System.StateTree.BindingScripting.QueriesAndEdits");

struct FStateTreeTest_BindingScripting_InvalidAddresses : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData* EditorData = Cast<UStateTreeEditorData>(StateTree.EditorData);
		AITEST_NOT_NULL(TEXT("The tree has editor data"), EditorData);
		UStateTreeState& Root = EditorData->AddSubTree(FName("Root"));
		const FGuid SourceID = Root.AddTask<FTestTask_PrintValue>(FName("Source")).ID;
		const FGuid TargetID = Root.AddTask<FTestTask_PrintValue>(FName("Target")).ID;
		const FPropertyBindingPath Source(SourceID, FName("Value"));
		const FPropertyBindingPath Target(TargetID, FName("Value"));
		AITEST_TRUE(TEXT("A binding exists before invalid requests"), Private::SetBinding(*EditorData, Target, Source).IsEmpty());
		for (const FString& Path : {FString(TEXT("Value.")), FString(TEXT("ArrayValue[-1]")), FString(TEXT("Missing"))})
		{
			FPropertyBindingPath InvalidPath = Target;
			const FString InvalidAddress = Private::ResolveBindingPath(*EditorData, TargetID, Path, InvalidPath);
			AITEST_FALSE(TEXT("Invalid construction is refused"), InvalidAddress.IsEmpty());
			AITEST_TRUE(TEXT("Invalid construction raises its diagnostic"), InvalidAddress.StartsWith(TEXT("Error: ")));
			AITEST_FALSE(TEXT("Failure clears the owner identity"), InvalidPath.GetStructID().IsValid());
			AITEST_FALSE(TEXT("An invalid source is refused"), Private::SetBinding(*EditorData, Target, InvalidPath).IsEmpty());
			AITEST_FALSE(TEXT("An invalid target is refused"), EditorData->CanBind(InvalidPath, Source, {}).bSuccess);
			AITEST_FALSE(TEXT("An invalid path cannot remove bindings"), Private::ClearBinding(*EditorData, InvalidPath).IsEmpty());
			TArray<FStateTreeBindingEndpoint> InvalidOptions;
			AITEST_FALSE(TEXT("An invalid target raises instead of offering options"), Private::GetBindingOptions(*EditorData, InvalidPath, InvalidOptions).IsEmpty());
			AITEST_TRUE(TEXT("An invalid target offers no options"), InvalidOptions.IsEmpty());
			bool bFound = true;
			AITEST_FALSE(TEXT("An invalid lookup raises"), Private::GetBinding(*EditorData, InvalidPath, bFound).IsEmpty());
			AITEST_FALSE(TEXT("Invalid lookup resets the found flag"), bFound);
			AITEST_EQUAL(TEXT("Malformed removal preserves the original binding"), EditorData->GetBindings().Num(), 1);
		}

		AITEST_FALSE(TEXT("An unset owner is refused"), Private::SetBinding(*EditorData, FPropertyBindingPath(), Source).IsEmpty());
		AITEST_FALSE(TEXT("An unknown owner is refused"), Private::SetBinding(*EditorData, FPropertyBindingPath(FGuid::NewGuid(), FName("Value")), Source).IsEmpty());
		AITEST_FALSE(TEXT("An unresolved source is refused"), Private::SetBinding(*EditorData, Target, FPropertyBindingPath(SourceID, FName("Missing"))).IsEmpty());
		bool bFound = true;
		AITEST_TRUE(TEXT("A valid unbound lookup does not raise"), Private::GetBinding(*EditorData, FPropertyBindingPath(TargetID, FName("OutputValue")), bFound).IsEmpty());
		AITEST_FALSE(TEXT("An unbound lookup resets the found flag"), bFound);
		FPropertyBindingPath UnresolvedOwnerPath;
		AITEST_TRUE(TEXT("An unset owner cannot be resolved"), Private::ResolveBindingPath(*EditorData, FGuid(), TEXT("Value"), UnresolvedOwnerPath).Contains(TEXT("Invalid binding address")));
		AITEST_TRUE(TEXT("An unknown owner cannot be resolved"), Private::ResolveBindingPath(*EditorData, FGuid::NewGuid(), TEXT("Value"), UnresolvedOwnerPath).Contains(TEXT("does not exist")));
		AITEST_FALSE(TEXT("A failed resolve returns no owner"), UnresolvedOwnerPath.GetStructID().IsValid());
		const FPropertyBindingPath StaleTarget(TargetID, FName("RemovedProperty"));
		EditorData->AddPropertyBinding(FPropertyBindingPath(SourceID, FName("Value")), StaleTarget);
		const FStateTreeBindingInfo StaleBinding = EditorData->GetBinding(StaleTarget, bFound);
		AITEST_TRUE(TEXT("A stale binding is readable"), bFound);
		AITEST_TRUE(TEXT("Its returned address remains removable"), Private::ClearBinding(*EditorData, StaleBinding.Target.BindingPath).IsEmpty());
		AITEST_EQUAL(TEXT("Stale removal preserves unrelated bindings"), EditorData->GetBindings().Num(), 1);
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingScripting_InvalidAddresses, "System.StateTree.BindingScripting.InvalidAddresses");

struct FStateTreeTest_BindingScripting_InstancePaths : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData* EditorData = Cast<UStateTreeEditorData>(StateTree.EditorData);
		AITEST_NOT_NULL(TEXT("The tree has editor data"), EditorData);
		UStateTreeState& Root = EditorData->AddSubTree(FName("Root"));
		UStateTreeTest_PropertyObject* Object = NewObject<UStateTreeTest_PropertyObject>(&StateTree);
		Object->InstancedObject = NewObject<UStateTreeTest_PropertyObjectInstancedWithB>(Object);
		Object->InstancedStruct.InitializeAs<FStateTreeTest_PropertyStruct>();
		Object->ArrayOfInts = {11, 22};
		Root.Parameters.Parameters.AddProperty(FName("Object"), EPropertyBagPropertyType::Object, Object->GetClass());
		AITEST_TRUE(TEXT("The parameter holds the object"), Root.Parameters.Parameters.SetValueObject(FName("Object"), Object) == EPropertyBagResult::Success);
		const FGuid TargetID = Root.AddTask<FTestTask_PrintValue>(FName("Target")).ID;
		struct FPathCase
		{
			FString Path;
			const UStruct* ExpectedInstanceType;
		};

		const FPathCase PathCases[] =
		{
			{TEXT("Object.InstancedObject.B"), UStateTreeTest_PropertyObjectInstancedWithB::StaticClass()},
			{TEXT("Object.InstancedStruct.A"), FStateTreeTest_PropertyStruct::StaticStruct()},
			{TEXT("Object.ArrayOfInts[1]"), nullptr},
		};

		for (const FPathCase& PathCase : PathCases)
		{
			FPropertyBindingPath Source;
			AITEST_TRUE(*PathCase.Path, Private::ResolveBindingPath(*EditorData, Root.Parameters.ID, PathCase.Path, Source).IsEmpty());
			const FPropertyBindingPath Target(TargetID, FName("Value"));
			AITEST_TRUE(TEXT("The resolved typed path can be bound"), Private::SetBinding(*EditorData, Target, Source).IsEmpty());
			bool bFound = false;
			const FStateTreeBindingInfo Binding = EditorData->GetBinding(Target, bFound);
			AITEST_TRUE(TEXT("The binding is readable"), bFound);
			AITEST_EQUAL(TEXT("The script path round-trips"), Binding.Source.Path, PathCase.Path);
			AITEST_TRUE(TEXT("The stored path retains its resolved instance type"), Binding.Binding.GetSourcePath().GetSegments()[1].GetInstanceStruct() == PathCase.ExpectedInstanceType);
			AITEST_TRUE(TEXT("A returned typed address can be reused"), EditorData->CanBind(Target, Binding.Source.BindingPath, {}).bSuccess);
			TArray<FPropertyBindingPathIndirection> Indirections;
			FPropertyBindingDataView SourceData;
			AITEST_TRUE(TEXT("The stored source has data"), EditorData->GetBindingDataViewByID(Binding.Source.OwnerID, SourceData));
			AITEST_TRUE(TEXT("The stored path resolves with its instance metadata"), Binding.Binding.GetSourcePath().ResolveIndirectionsWithValue(SourceData, Indirections));
		}

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingScripting_InstancePaths, "System.StateTree.BindingScripting.InstancePaths");

struct FStateTreeTest_BindingScripting_OutputDirection : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData* EditorData = Cast<UStateTreeEditorData>(StateTree.EditorData);
		AITEST_NOT_NULL(TEXT("The tree has editor data"), EditorData);
		UStateTreeState& Root = EditorData->AddSubTree(FName("Root"));
		Root.Parameters.Parameters.AddProperty(FName("Result"), EPropertyBagPropertyType::Int32);
		const FGuid SourceID = Root.AddTask<FTestTask_PrintValue>(FName("Source")).ID;
		const FGuid TargetID = Root.AddTask<FTestTask_PrintValue>(FName("Target")).ID;
		const FPropertyBindingPath Target(TargetID, FName("OutputValue"));
		const FPropertyBindingPath Parameter(Root.Parameters.ID, FName("Result"));
		AITEST_TRUE(TEXT("An output can write to a parameter"), EditorData->CanBind(Target, Parameter, {}).bSuccess);
		AITEST_TRUE(TEXT("The output binding is set"), Private::SetBinding(*EditorData, Target, Parameter).IsEmpty());
		bool bFound = false;
		const FStateTreeBindingInfo Binding = EditorData->GetBinding(Target, bFound);
		AITEST_TRUE(TEXT("Output direction is inferred"), bFound && Binding.Binding.IsOutputBinding());
		AITEST_TRUE(TEXT("The source address identifies the copy destination"), Binding.Source.OwnerID == Root.Parameters.ID && Binding.Source.Path == TEXT("Result"));
		AITEST_FALSE(TEXT("An output cannot write to a task"), Private::SetBinding(*EditorData, Target, FPropertyBindingPath(SourceID, FName("Value"))).IsEmpty());
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingScripting_OutputDirection, "System.StateTree.BindingScripting.OutputDirection");

struct FStateTreeTest_BindingScripting_PromoteToParameter : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData* EditorData = Cast<UStateTreeEditorData>(StateTree.EditorData);
		AITEST_NOT_NULL(TEXT("The tree has editor data"), EditorData);
		UStateTreeState& Root = EditorData->AddSubTree(FName("Root"));
		TStateTreeEditorNode<FTestTask_PrintValue>& StateTask = Root.AddTask<FTestTask_PrintValue>(FName("StateTarget"));
		StateTask.GetInstanceData().Value = 7;
		const FPropertyBindingPath StateTarget(StateTask.ID, FName("Value"));

		FPropertyBindingPath ParameterPath;
		AITEST_TRUE(TEXT("A property can be promoted to a state parameter"), Private::PromoteToParameter(*EditorData, StateTarget, &Root, FName("Speed"), ParameterPath).IsEmpty());
		AITEST_TRUE(TEXT("The parameter is created in the state's parameters"), ParameterPath.GetStructID() == Root.Parameters.ID && ParameterPath.NumSegments() == 1);
		const FName ParameterName = ParameterPath.GetSegment(0).GetName();
		AITEST_EQUAL(TEXT("The requested name is used"), ParameterName, FName("Speed"));
		const TValueOrError<int32, EPropertyBagResult> Value = Root.Parameters.Parameters.GetValueInt32(ParameterName);
		AITEST_TRUE(TEXT("The parameter has the property's type and current value"), Value.HasValue() && Value.GetValue() == 7);
		bool bFound = false;
		const FStateTreeBindingInfo Binding = EditorData->GetBinding(StateTarget, bFound);
		AITEST_TRUE(TEXT("The property is bound to the new parameter"), bFound && Binding.Source.BindingPath == ParameterPath);

		const FGuid GlobalTaskID = Root.AddTask<FTestTask_PrintValue>(FName("GlobalTarget")).ID;
		FPropertyBindingPath GlobalPath;
		AITEST_TRUE(TEXT("A property can be promoted to a global parameter"), Private::PromoteToParameter(*EditorData, FPropertyBindingPath(GlobalTaskID, FName("Value")), nullptr, NAME_None, GlobalPath).IsEmpty());
		AITEST_TRUE(TEXT("The parameter is created in the global parameters"), GlobalPath.GetStructID() == EditorData->GetRootParametersGuid());
		AITEST_NOT_NULL(TEXT("A None name uses the property's name"), EditorData->GetRootParametersPropertyBag().FindPropertyDescByName(FName("Value")));
		AITEST_EQUAL(TEXT("The returned address names the created parameter"), GlobalPath.GetSegment(0).GetName(), FName("Value"));

		const FGuid SecondID = Root.AddTask<FTestTask_PrintValue>(FName("SecondTarget")).ID;
		FPropertyBindingPath SecondPath;
		AITEST_TRUE(TEXT("Promoting with a taken name succeeds"), Private::PromoteToParameter(*EditorData, FPropertyBindingPath(SecondID, FName("Value")), &Root, FName("Speed"), SecondPath).IsEmpty());
		AITEST_NOT_EQUAL(TEXT("A taken name is made unique"), SecondPath.GetSegment(0).GetName(), FName("Speed"));
		const FStateTreeBindingInfo SecondBinding = EditorData->GetBinding(FPropertyBindingPath(SecondID, FName("Value")), bFound);
		AITEST_TRUE(TEXT("The target is bound to the uniquely named parameter"), bFound && SecondBinding.Source.BindingPath == SecondPath);

		TStateTreeEditorNode<FTestTask_PropertyRefOnNodeAndInstance>& RefTask = Root.AddTask<FTestTask_PropertyRefOnNodeAndInstance>(FName("RefTarget"));
		const FPropertyBindingPath RefTarget(RefTask.ID, FName("RefOnInstance"));
		FPropertyBindingPath RefParameterPath;
		AITEST_TRUE(TEXT("A property reference can be promoted"), Private::PromoteToParameter(*EditorData, RefTarget, &Root, FName("RefValue"), RefParameterPath).IsEmpty());
		const FPropertyBagPropertyDesc* RefParameter = Root.Parameters.Parameters.FindPropertyDescByName(FName("RefValue"));
		AITEST_TRUE(TEXT("A reference is promoted to a parameter of the referenced type"), RefParameter && RefParameter->ValueType == EPropertyBagPropertyType::Int32);
		const FStateTreeBindingInfo RefBinding = EditorData->GetBinding(RefTarget, bFound);
		AITEST_TRUE(TEXT("The reference points at the new parameter"), bFound && RefBinding.Source.BindingPath == RefParameterPath);

		const FGuid ElementTaskID = Root.AddTask<FTestTask_PromotionTargets>().ID;
		FPropertyBindingPath ElementTarget(ElementTaskID);
		ElementTarget.AddPathSegment(FName("FixedValues"), 1);
		FPropertyBindingPath ElementParameterPath;
		AITEST_TRUE(TEXT("A fixed-array element can be promoted"), Private::PromoteToParameter(*EditorData, ElementTarget, &Root, FName("Element"), ElementParameterPath).IsEmpty());
		const TValueOrError<int32, EPropertyBagResult> ElementValue = Root.Parameters.Parameters.GetValueInt32(ElementParameterPath.GetSegment(0).GetName());
		AITEST_TRUE(TEXT("The parameter takes the indexed element's value"), ElementValue.HasValue() && ElementValue.GetValue() == 42);

		UStateTreeState& Linked = Root.AddChildState(FName("Linked"), EStateTreeStateType::Linked);
		const int32 BindingCount = EditorData->GetBindings().Num();
		FPropertyBindingPath RefusedPath(Root.Parameters.ID, FName("Speed"));
		AITEST_TRUE(TEXT("A linked state's parameters are refused with a script error"), Private::PromoteToParameter(*EditorData, FPropertyBindingPath(SecondID, FName("Value")), &Linked, FName("Refused"), RefusedPath).Contains(TEXT("cannot receive new properties")));
		AITEST_FALSE(TEXT("A refusal returns an empty address"), RefusedPath.GetStructID().IsValid());
		AITEST_FALSE(TEXT("An unresolved target is refused"), Private::PromoteToParameter(*EditorData, FPropertyBindingPath(SecondID, FName("Missing")), &Root, NAME_None, RefusedPath).IsEmpty());
		const FGuid ListenerID = Root.AddTask<FTestTask_ListenDelegate>(FName("Listener")).ID;
		AITEST_TRUE(TEXT("A NoPromoteToParameter target is refused"), Private::PromoteToParameter(*EditorData, FPropertyBindingPath(ListenerID, FName("Listener")), &Root, FName("Refused"), RefusedPath).Contains(TEXT("not promotable")));
		const FGuid PromotionTargetsID = Root.AddTask<FTestTask_PromotionTargets>().ID;
		AITEST_TRUE(TEXT("A NoPromoteToParameter property reference is refused"), Private::PromoteToParameter(*EditorData, FPropertyBindingPath(PromotionTargetsID, FName("NoPromoteRef")), &Root, FName("Refused"), RefusedPath).Contains(TEXT("not promotable")));
		AITEST_TRUE(TEXT("A reference that also accepts arrays is refused as ambiguous"), Private::PromoteToParameter(*EditorData, FPropertyBindingPath(PromotionTargetsID, FName("IntOrArrayRef")), &Root, FName("Refused"), RefusedPath).Contains(TEXT("ambiguous")));
		AITEST_TRUE(TEXT("An invalid parameter name is refused"), Private::PromoteToParameter(*EditorData, FPropertyBindingPath(SecondID, FName("Value")), &Root, FName("Bad.Name"), RefusedPath).Contains(TEXT("not a valid parameter name")));
		UStateTreeState& Child = Root.AddChildState(FName("Child"));
		AITEST_FALSE(TEXT("A state the target cannot see is refused"), Private::PromoteToParameter(*EditorData, FPropertyBindingPath(SecondID, FName("Value")), &Child, FName("Refused"), RefusedPath).IsEmpty());
		AITEST_NULL(TEXT("An out-of-scope refusal creates no parameter"), Child.Parameters.Parameters.FindPropertyDescByName(FName("Refused")));
		AITEST_EQUAL(TEXT("Refusals change no bindings"), EditorData->GetBindings().Num(), BindingCount);
		AITEST_NULL(TEXT("Refusals create no parameter"), Root.Parameters.Parameters.FindPropertyDescByName(FName("Refused")));
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingScripting_PromoteToParameter, "System.StateTree.BindingScripting.PromoteToParameter");

struct FStateTreeTest_BindingScripting_FunctionLifecycle : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData* Original = Cast<UStateTreeEditorData>(StateTree.EditorData);
		AITEST_NOT_NULL(TEXT("The tree has editor data"), Original);
		UStateTreeTest_BindingEditorData* EditorData = NewObject<UStateTreeTest_BindingEditorData>(&StateTree);
		EditorData->Schema = Original->Schema;
		StateTree.EditorData = EditorData;
		UStateTreeState& Root = EditorData->AddSubTree(FName("Root"));
		const FGuid TargetID = Root.AddTask<FTestTask_PrintValue>(FName("Target")).ID;
		const FPropertyBindingPath Target(TargetID, FName("Value"));
		const TArray<FStateTreeBindingEndpoint> Options = EditorData->GetBindingOptions(Target, false, {});
		const FStateTreeBindingEndpoint* Function = Options.FindByPredicate([](const FStateTreeBindingEndpoint& Endpoint)
		{
			return Endpoint.Owner.Struct == FStateTreeTest_MultipleOutputFunctionInstanceData::StaticStruct() && Endpoint.Path == TEXT("Result");
		});
		AITEST_NOT_NULL(TEXT("A test-owned function template is offered"), Function);
		AITEST_TRUE(TEXT("The function template can be bound"), Private::SetBinding(*EditorData, Target, Function->BindingPath).IsEmpty());
		bool bFound = false;
		const FStateTreeBindingInfo Binding = EditorData->GetBinding(Target, bFound);
		AITEST_TRUE(TEXT("The binding owns a new function instance"), bFound && Binding.Binding.GetPropertyFunctionNode().IsValid() && Binding.Source.OwnerID != Function->OwnerID);
		AITEST_TRUE(TEXT("Its script address can be reapplied"), Private::SetBinding(*EditorData, Target, Binding.Source.BindingPath).IsEmpty());
		const FStateTreeBindingInfo Reapplied = EditorData->GetBinding(Target, bFound);
		AITEST_TRUE(TEXT("Reapplication preserves instance identity"), bFound && Reapplied.Source.OwnerID == Binding.Source.OwnerID);
		AITEST_TRUE(TEXT("Clearing removes the binding"), Private::ClearBinding(*EditorData, Binding.Target.BindingPath).IsEmpty());
		FPropertyBindingDataView DataView;
		AITEST_FALSE(TEXT("Clearing removes its function instance"), EditorData->GetBindingDataViewByID(Binding.Source.OwnerID, DataView));
		AITEST_FALSE(TEXT("A cleared instance cannot be rebound"), Private::SetBinding(*EditorData, Target, Binding.Source.BindingPath).IsEmpty());
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingScripting_FunctionLifecycle, "System.StateTree.BindingScripting.FunctionLifecycle");

struct FStateTreeTest_BindingScripting_CompletionCondition : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData* EditorData = Cast<UStateTreeEditorData>(StateTree.EditorData);
		AITEST_NOT_NULL(TEXT("The tree has editor data"), EditorData);
		UStateTreeState& Root = EditorData->AddSubTree(FName("Root"));
		const FGuid SourceID = Root.AddTask<FTestTask_PrintValue>(FName("Source")).GetNodeID();
		const FGuid TargetID = Root.AddTask<FTestTask_ListenDelegate>(FName("Listener")).ID;
		const FPropertyBindingPath Target(TargetID, FName("Listener"));
		const TArray<FStateTreeBindingEndpoint> Options = EditorData->GetBindingOptions(Target, false, {});
		const FStateTreeBindingEndpoint* Source = Options.FindByPredicate([SourceID](const FStateTreeBindingEndpoint& Endpoint)
		{
			return Endpoint.OwnerID == SourceID && Endpoint.Path.IsEmpty();
		});
		AITEST_NOT_NULL(TEXT("A whole-task completion source is offered"), Source);
		AITEST_FALSE(TEXT("Completion needs an explicit condition"), EditorData->CanBind(Target, Source->BindingPath, {}).bSuccess);
		AITEST_FALSE(TEXT("An unspecified condition cannot mutate"), Private::SetBinding(*EditorData, Target, Source->BindingPath).IsEmpty());
		AITEST_TRUE(TEXT("No binding was written"), EditorData->GetBindings().IsEmpty());
		for (const ETaskCompletionCondition Condition : {ETaskCompletionCondition::Succeeds, ETaskCompletionCondition::Fails, ETaskCompletionCondition::Completes})
		{
			AITEST_TRUE(TEXT("An explicit completion binding validates"), EditorData->CanBind(Target, Source->BindingPath, Condition).bSuccess);
			AITEST_TRUE(TEXT("The completion binding is written"), Private::SetBinding(*EditorData, Target, Source->BindingPath, Condition).IsEmpty());
			bool bFound = false;
			const FStateTreeBindingInfo Binding = EditorData->GetBinding(Target, bFound);
			AITEST_TRUE(TEXT("The query exposes the chosen condition"), bFound && Binding.CompletionCondition == Condition);
			AITEST_TRUE(TEXT("The chosen condition is stored"), Binding.Binding.GetCompletionBinding() == Condition);
			AITEST_TRUE(TEXT("The source retains the whole-task address"), Binding.Source.OwnerID == SourceID && Binding.Source.Path.IsEmpty());
			AITEST_EQUAL(TEXT("Changing conditions replaces the binding"), EditorData->GetBindings().Num(), 1);
		}

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingScripting_CompletionCondition, "System.StateTree.BindingScripting.CompletionCondition");

struct FStateTreeTest_BindingScripting_UndoRedo : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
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
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData* EditorData = Cast<UStateTreeEditorData>(StateTree.EditorData);
		AITEST_NOT_NULL(TEXT("The tree has editor data"), EditorData);
		EditorData->SetFlags(RF_Transactional);
		UStateTreeState& Root = EditorData->AddSubTree(FName("Root"));
		const FGuid SourceID = Root.AddTask<FTestTask_PrintValue>(FName("Source")).ID;
		const FGuid TargetID = Root.AddTask<FTestTask_PrintValue>(FName("Target")).ID;
		const FPropertyBindingPath Source(SourceID, FName("Value"));
		const FPropertyBindingPath Target(TargetID, FName("Value"));
		{
			FScopedTransaction Transaction(INVTEXT("Set binding"));
			AITEST_TRUE(TEXT("The scripting edit succeeds in a caller transaction"), Private::SetBinding(*EditorData, Target, Source).IsEmpty());
		}

		AITEST_TRUE(TEXT("The set transaction can be undone"), GEditor->UndoTransaction());
		AITEST_TRUE(TEXT("Undo removes the binding"), EditorData->GetBindings().IsEmpty());
		AITEST_TRUE(TEXT("The set transaction can be redone"), GEditor->RedoTransaction());
		AITEST_EQUAL(TEXT("Redo restores the binding"), EditorData->GetBindings().Num(), 1);
		{
			FScopedTransaction Transaction(INVTEXT("Clear binding"));
			AITEST_TRUE(TEXT("The scripting removal succeeds"), Private::ClearBinding(*EditorData, Target).IsEmpty());
		}

		AITEST_TRUE(TEXT("The clear transaction can be undone"), GEditor->UndoTransaction());
		AITEST_EQUAL(TEXT("Undo restores the removed binding"), EditorData->GetBindings().Num(), 1);
		AITEST_TRUE(TEXT("The clear transaction can be redone"), GEditor->RedoTransaction());
		AITEST_TRUE(TEXT("Redo removes the binding again"), EditorData->GetBindings().IsEmpty());
		{
			FScopedTransaction Transaction(INVTEXT("Promote to parameter"));
			FPropertyBindingPath ParameterPath;
			AITEST_TRUE(TEXT("The promotion succeeds in a caller transaction"), Private::PromoteToParameter(*EditorData, Target, nullptr, FName("Promoted"), ParameterPath).IsEmpty());
		}

		AITEST_TRUE(TEXT("The promote transaction can be undone"), GEditor->UndoTransaction());
		AITEST_NULL(TEXT("Undo removes the promoted parameter"), EditorData->GetRootParametersPropertyBag().FindPropertyDescByName(FName("Promoted")));
		AITEST_TRUE(TEXT("Undo removes the promoted binding"), EditorData->GetBindings().IsEmpty());
		AITEST_TRUE(TEXT("The promote transaction can be redone"), GEditor->RedoTransaction());
		AITEST_NOT_NULL(TEXT("Redo restores the promoted parameter"), EditorData->GetRootParametersPropertyBag().FindPropertyDescByName(FName("Promoted")));
		AITEST_EQUAL(TEXT("Redo restores the promoted binding"), EditorData->GetBindings().Num(), 1);
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST_WITH_FLAGS(FStateTreeTest_BindingScripting_UndoRedo, "System.StateTree.BindingScripting.UndoRedo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

} // namespace UE::StateTree::Tests
