// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "MovieGraphEditorTestUtilities.h"

#include "Graph/MovieGraphConfig.h"
#include "Graph/Nodes/MovieGraphSetCVarValueNode.h"
#include "Graph/Nodes/MovieGraphVariableNode.h"
#include "Misc/AutomationTest.h"

struct FMovieGraphSetCVarValueNodeTestAccessor
{
	static void MigrateLegacyDynamicPropertyStorage(UMovieGraphSetCVarValueNode* Node)
	{
		Node->CVarPropertyStorageIds.Reset();
		Node->NextCVarPropertyStorageId = 1;
		Node->MigrateLegacyDynamicPropertyStorage();
	}

	static void RenameCVar(UMovieGraphSetCVarValueNode* Node, const FName OldName, const FName NewName)
	{
		const uint64 StorageId = Node->CVarPropertyStorageIds.FindChecked(OldName);
		Node->CVarPropertyStorageIds.Remove(OldName);
		Node->CVarPropertyStorageIds.Add(NewName, StorageId);
		Node->ConsoleVariables[0].Name = NewName.ToString();
		Node->UpdateDynamicProperties();
		Node->UpdatePins();
	}
};

namespace UE::MovieGraph::Private::Tests
{
namespace
{
constexpr TCHAR StablePropertyName[] = TEXT("StableValue");
constexpr TCHAR ChangingPropertyName[] = TEXT("ChangingValue");

FName MakeLegacyCVarStorageName(const FString& CVarName)
{
	FString StorageName(TEXT("CVar"));
	for (const TCHAR Character : CVarName)
	{
		StorageName += FString::Printf(TEXT("_%04X"), static_cast<uint16>(Character));
	}
	return FName(StorageName);
}

TArray<FPropertyBagPropertyDesc> MakeDynamicPropertyDescriptions(const FPropertyBagPropertyDesc& ChangingProperty, const bool bAddProperty = false)
{
	TArray<FPropertyBagPropertyDesc> Descriptions;
	Descriptions.Emplace(StablePropertyName, EPropertyBagPropertyType::Float);
	Descriptions.Emplace(TEXT("bOverride_StableValue"), EPropertyBagPropertyType::Bool);
	Descriptions.Add(ChangingProperty);
	Descriptions.Emplace(TEXT("bOverride_ChangingValue"), EPropertyBagPropertyType::Bool);
	if (bAddProperty)
	{
		Descriptions.Emplace(TEXT("AddedValue"), EPropertyBagPropertyType::Bool);
		Descriptions.Emplace(TEXT("bOverride_AddedValue"), EPropertyBagPropertyType::Bool);
	}
	return Descriptions;
}

TArray<FPropertyBagPropertyDesc> MakeStableAndAddedPropertyDescriptions()
{
	TArray<FPropertyBagPropertyDesc> Descriptions;
	Descriptions.Emplace(StablePropertyName, EPropertyBagPropertyType::Float);
	Descriptions.Emplace(TEXT("bOverride_StableValue"), EPropertyBagPropertyType::Bool);
	Descriptions.Emplace(TEXT("AddedValue"), EPropertyBagPropertyType::Bool);
	Descriptions.Emplace(TEXT("bOverride_AddedValue"), EPropertyBagPropertyType::Bool);
	return Descriptions;
}

void TestStablePropertyState(FAutomationTestBase& Test, UMovieGraphNode* Node, const float ExpectedValue)
{
	const TValueOrError<float, EPropertyBagResult> StableValue = Node->GetMutableDynamicProperties_Unsafe()->GetValueFloat(StablePropertyName);
	Test.TestTrue(TEXT("Stable property remains readable"), StableValue.IsValid());
	if (StableValue.IsValid())
	{
		Test.TestEqual(TEXT("Stable property value is preserved"), StableValue.GetValue(), ExpectedValue);
	}
	Test.TestTrue(TEXT("Stable property override is preserved"), Node->IsDynamicPropertyOverridden(StablePropertyName));
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDynamicPropertySchemaMigrationTest, "VirtualProduction.MovieGraph.DynamicPropertySchemaMigration",
	(EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));

bool FDynamicPropertySchemaMigrationTest::RunTest(const FString& Parameters)
{
	UMovieGraphConfig* GraphConfig = NewObject<UMovieGraphConfig>();
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	UDEPRECATED_DummyDynamicPropertiesNode* Node = GraphConfig->ConstructRuntimeNode<UDEPRECATED_DummyDynamicPropertiesNode>();
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	Node->SetDynamicPropertyDescriptions(MakeDynamicPropertyDescriptions(
		FPropertyBagPropertyDesc(ChangingPropertyName, EPropertyBagPropertyType::Float)));
	Node->UpdateDynamicProperties();

	FInstancedPropertyBag* PropertyBag = Node->GetMutableDynamicProperties_Unsafe();
	PropertyBag->SetValueFloat(StablePropertyName, 12.5f);
	PropertyBag->SetValueFloat(ChangingPropertyName, 9.5f);
	Node->SetDynamicPropertyOverridden(StablePropertyName, true);
	Node->SetDynamicPropertyOverridden(ChangingPropertyName, true);

	const UPropertyBag* InitialPropertyBagStruct = PropertyBag->GetPropertyBagStruct();
	Node->UpdateDynamicProperties();
	TestEqual(TEXT("An unchanged schema does not rebuild the property bag"), PropertyBag->GetPropertyBagStruct(), InitialPropertyBagStruct);
	TestStablePropertyState(*this, Node, 12.5f);

	Node->SetDynamicPropertyDescriptions(MakeDynamicPropertyDescriptions(
		FPropertyBagPropertyDesc(ChangingPropertyName, EPropertyBagPropertyType::Int32)));
	Node->UpdateDynamicProperties();
	TestNotEqual(TEXT("A value type change rebuilds the property bag"), PropertyBag->GetPropertyBagStruct(), InitialPropertyBagStruct);
	TestStablePropertyState(*this, Node, 12.5f);
	TestFalse(TEXT("A type-changed property's override resets"), Node->IsDynamicPropertyOverridden(ChangingPropertyName));
	const TValueOrError<int32, EPropertyBagResult> ChangedIntValue = PropertyBag->GetValueInt32(ChangingPropertyName);
	TestTrue(TEXT("The changed property has its new type"), ChangedIntValue.IsValid());
	if (ChangedIntValue.IsValid())
	{
		TestEqual(TEXT("The changed property resets instead of converting"), ChangedIntValue.GetValue(), 0);
	}

	Node->SetDynamicPropertyDescriptions(MakeDynamicPropertyDescriptions(
		FPropertyBagPropertyDesc(ChangingPropertyName, EPropertyBagPropertyType::String), true));
	Node->UpdateDynamicProperties();
	TestStablePropertyState(*this, Node, 12.5f);
	TestFalse(TEXT("A repeatedly changed property's override stays reset"), Node->IsDynamicPropertyOverridden(ChangingPropertyName));
	const TValueOrError<FString, EPropertyBagResult> ChangedStringValue = PropertyBag->GetValueString(ChangingPropertyName);
	TestTrue(TEXT("Repeated type changes install the requested schema"), ChangedStringValue.IsValid());
	if (ChangedStringValue.IsValid())
	{
		TestEqual(TEXT("A repeated type change does not resurrect an old value"), ChangedStringValue.GetValue(), FString());
	}
	const TValueOrError<bool, EPropertyBagResult> AddedDefaultValue = PropertyBag->GetValueBool(TEXT("AddedValue"));
	TestTrue(TEXT("An added property is readable"), AddedDefaultValue.IsValid());
	if (AddedDefaultValue.IsValid())
	{
		TestFalse(TEXT("An added property starts at its default"), AddedDefaultValue.GetValue());
	}
	TestFalse(TEXT("An added property's override starts disabled"), Node->IsDynamicPropertyOverridden(TEXT("AddedValue")));
	PropertyBag->SetValueBool(TEXT("AddedValue"), true);
	Node->SetDynamicPropertyOverridden(TEXT("AddedValue"), true);

	Node->SetDynamicPropertyDescriptions(MakeStableAndAddedPropertyDescriptions());
	Node->UpdateDynamicProperties();
	TestStablePropertyState(*this, Node, 12.5f);
	TestNull(TEXT("Removed properties disappear from the rebuilt bag"), PropertyBag->FindPropertyDescByName(ChangingPropertyName));
	const TValueOrError<bool, EPropertyBagResult> SurvivingAddedValue = PropertyBag->GetValueBool(TEXT("AddedValue"));
	TestTrue(TEXT("An unrelated property survives removal of another property"),
		SurvivingAddedValue.IsValid() && SurvivingAddedValue.GetValue());
	TestTrue(TEXT("An unrelated override survives removal of another property"), Node->IsDynamicPropertyOverridden(TEXT("AddedValue")));

	Node->SetDynamicPropertyDescriptions(MakeDynamicPropertyDescriptions(FPropertyBagPropertyDesc(
		ChangingPropertyName, EPropertyBagContainerType::None, EPropertyBagPropertyType::Struct, TBaseStructure<FVector>::Get())));
	Node->UpdateDynamicProperties();
	TestStablePropertyState(*this, Node, 12.5f);
	TestNull(TEXT("A property removed during a later rebuild disappears"), PropertyBag->FindPropertyDescByName(TEXT("AddedValue")));
	TestEqual(TEXT("Setting the original struct value succeeds"),
		PropertyBag->SetValueStruct(ChangingPropertyName, FVector(1.0, 2.0, 3.0)), EPropertyBagResult::Success);
	Node->SetDynamicPropertyOverridden(ChangingPropertyName, true);
	Node->SetDynamicPropertyDescriptions(MakeDynamicPropertyDescriptions(FPropertyBagPropertyDesc(
		ChangingPropertyName, EPropertyBagContainerType::None, EPropertyBagPropertyType::Struct, TBaseStructure<FLinearColor>::Get())));
	Node->UpdateDynamicProperties();
	TestStablePropertyState(*this, Node, 12.5f);
	TestFalse(TEXT("A changed struct type resets its paired override"), Node->IsDynamicPropertyOverridden(ChangingPropertyName));
	const TValueOrError<FLinearColor*, EPropertyBagResult> ChangedStructValue = PropertyBag->GetValueStruct<FLinearColor>(ChangingPropertyName);
	TestTrue(TEXT("A changed struct property has its new type"), ChangedStructValue.IsValid());
	if (ChangedStructValue.IsValid())
	{
		TestTrue(TEXT("A changed struct property resets instead of copying incompatible data"), *ChangedStructValue.GetValue() == FLinearColor());
	}

	Node->SetDynamicPropertyDescriptions(MakeDynamicPropertyDescriptions(FPropertyBagPropertyDesc(
		ChangingPropertyName, EPropertyBagContainerType::Array, EPropertyBagPropertyType::Int32)));
	Node->UpdateDynamicProperties();
	TestStablePropertyState(*this, Node, 12.5f);
	const FPropertyBagPropertyDesc* ArrayDesc = PropertyBag->FindPropertyDescByName(ChangingPropertyName);
	TestTrue(TEXT("A container change installs the requested array schema"),
		ArrayDesc && ArrayDesc->ContainerTypes == FPropertyBagContainerTypes(EPropertyBagContainerType::Array));

	// CompatibleType() is directional for objects. In particular, UObject -> UMovieGraphNode is assignable in one
	// direction but is still a schema change which must rebuild and reset the value/override.
	Node->SetDynamicPropertyDescriptions(MakeDynamicPropertyDescriptions(FPropertyBagPropertyDesc(
		ChangingPropertyName, EPropertyBagContainerType::None, EPropertyBagPropertyType::Object, UObject::StaticClass())));
	Node->UpdateDynamicProperties();
	TestEqual(TEXT("Setting the original object value succeeds"),
		PropertyBag->SetValueObject(ChangingPropertyName, Node), EPropertyBagResult::Success);
	Node->SetDynamicPropertyOverridden(ChangingPropertyName, true);
	const UPropertyBag* BaseObjectPropertyBagStruct = PropertyBag->GetPropertyBagStruct();
	Node->SetDynamicPropertyDescriptions(MakeDynamicPropertyDescriptions(FPropertyBagPropertyDesc(
		ChangingPropertyName, EPropertyBagContainerType::None, EPropertyBagPropertyType::Object, UMovieGraphNode::StaticClass())));
	Node->UpdateDynamicProperties();
	TestNotEqual(TEXT("A directional object type change rebuilds the property bag"),
		PropertyBag->GetPropertyBagStruct(), BaseObjectPropertyBagStruct);
	TestStablePropertyState(*this, Node, 12.5f);
	TestFalse(TEXT("A changed object type resets its paired override"), Node->IsDynamicPropertyOverridden(ChangingPropertyName));
	const TValueOrError<UMovieGraphNode*, EPropertyBagResult> ChangedObjectValue =
		PropertyBag->GetValueObject<UMovieGraphNode>(ChangingPropertyName);
	TestTrue(TEXT("A changed object property has its new type"), ChangedObjectValue.IsValid());
	if (ChangedObjectValue.IsValid())
	{
		TestNull(TEXT("A changed object property resets instead of retaining an assignable object"), ChangedObjectValue.GetValue());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSetCVarDynamicPropertyMigrationTest, "VirtualProduction.MovieGraph.SetCVarDynamicPropertyMigration",
	(EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));

bool FSetCVarDynamicPropertyMigrationTest::RunTest(const FString& Parameters)
{
	UMovieGraphConfig* GraphConfig = NewObject<UMovieGraphConfig>();
	UMovieGraphSetCVarValueNode* CVarNode = GraphConfig->ConstructRuntimeNode<UMovieGraphSetCVarValueNode>();
	TestTrue(TEXT("Stable float CVar can be added"), CVarNode->SetConsoleVariableFloat(StablePropertyName, 1.f));
	TestTrue(TEXT("Changing float CVar can be added"), CVarNode->SetConsoleVariableFloat(ChangingPropertyName, 2.f));
	CVarNode->PromotePropertyToPin(StablePropertyName);
	CVarNode->PromotePropertyToPin(ChangingPropertyName);

	auto AddFloatVariableConnection = [this, GraphConfig, CVarNode](const FName VariableName, const FName CVarName)
	{
		UMovieGraphVariable* Variable = GraphConfig->AddVariable(VariableName);
		Variable->SetValueType(EMovieGraphValueType::Float);
		UMovieGraphVariableNode* VariableNode = GraphConfig->ConstructRuntimeNode<UMovieGraphVariableNode>();
		VariableNode->SetVariable(Variable);
		UMovieGraphPin* OutputPin = VariableNode->GetOutputPins()[0];
		GraphConfig->AddLabeledEdge(VariableNode, OutputPin->Properties.Label, CVarNode, CVarName);
		TestTrue(*FString::Printf(TEXT("%s starts connected"), *CVarName.ToString()), CVarNode->GetInputPin(CVarName)->IsConnected());
	};

	AddFloatVariableConnection(TEXT("StableVariable"), StablePropertyName);
	AddFloatVariableConnection(TEXT("ChangingVariable"), ChangingPropertyName);

	FInstancedPropertyBag* PropertyBag = CVarNode->GetMutableDynamicProperties_Unsafe();
	PropertyBag->SetValueFloat(CVarNode->GetDynamicPropertyStorageName(StablePropertyName), 25.f);
	PropertyBag->SetValueFloat(CVarNode->GetDynamicPropertyStorageName(ChangingPropertyName), 30.f);
	CVarNode->SetDynamicPropertyOverridden(StablePropertyName, true);
	CVarNode->SetDynamicPropertyOverridden(ChangingPropertyName, true);

	TestTrue(TEXT("Changing the CVar to String succeeds"),
		CVarNode->SetConsoleVariableString(ChangingPropertyName, TEXT("row string")));
	TestEqual(TEXT("The changed CVar pin updates to String"), CVarNode->GetInputPin(ChangingPropertyName)->Properties.Type, EMovieGraphValueType::String);
	TestFalse(TEXT("The changed CVar pin loses its incompatible connection"), CVarNode->GetInputPin(ChangingPropertyName)->IsConnected());
	TestTrue(TEXT("The unrelated CVar pin retains its connection"), CVarNode->GetInputPin(StablePropertyName)->IsConnected());
	TestTrue(TEXT("The unrelated CVar retains its override"), CVarNode->IsDynamicPropertyOverridden(StablePropertyName));
	TestFalse(TEXT("The changed CVar override resets"), CVarNode->IsDynamicPropertyOverridden(ChangingPropertyName));

	const TValueOrError<float, EPropertyBagResult> StableValue = PropertyBag->GetValueFloat(CVarNode->GetDynamicPropertyStorageName(StablePropertyName));
	TestTrue(TEXT("The unrelated promoted value remains readable"), StableValue.IsValid());
	if (StableValue.IsValid())
	{
		TestEqual(TEXT("The unrelated promoted value is preserved"), StableValue.GetValue(), 25.f);
	}

	const TArray<FMoviePipelineConsoleVariableEntry> ResolvedValues = CVarNode->GetResolvedConsoleVariables();
	const FMoviePipelineConsoleVariableEntry* StableEntry = ResolvedValues.FindByPredicate([](const FMoviePipelineConsoleVariableEntry& Entry)
	{
		return Entry.Name == StablePropertyName;
	});
	const FMoviePipelineConsoleVariableEntry* ChangingEntry = ResolvedValues.FindByPredicate([](const FMoviePipelineConsoleVariableEntry& Entry)
	{
		return Entry.Name == ChangingPropertyName;
	});
	TestTrue(TEXT("The stable resolved CVar exists"), StableEntry != nullptr);
	TestTrue(TEXT("The changed resolved CVar exists"), ChangingEntry != nullptr);
	if (StableEntry)
	{
		TestEqual(TEXT("The stable resolved CVar uses its preserved override"), StableEntry->Value, 25.f);
	}
	if (ChangingEntry)
	{
		TestEqual(TEXT("The changed resolved CVar uses its row default"), ChangingEntry->StringValue, FString(TEXT("row string")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSetCVarCompactStorageMigrationTest, "VirtualProduction.MovieGraph.SetCVarCompactStorageMigration",
	(EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));

bool FSetCVarCompactStorageMigrationTest::RunTest(const FString& Parameters)
{
	UMovieGraphConfig* GraphConfig = NewObject<UMovieGraphConfig>();
	UMovieGraphSetCVarValueNode* CVarNode = GraphConfig->ConstructRuntimeNode<UMovieGraphSetCVarValueNode>();
	const FString CVarName(TEXT("r.Test.LegacyStorage"));
	TestTrue(TEXT("String CVar can be added before migration"), CVarNode->SetConsoleVariableString(CVarName, TEXT("row value")));

	const FName LegacyStorageName = MakeLegacyCVarStorageName(CVarName);
	const FName LegacyOverrideName(FString(TEXT("bOverride_")) + LegacyStorageName.ToString());
	FInstancedPropertyBag LegacyPropertyBag;
	LegacyPropertyBag.AddProperties({
		FPropertyBagPropertyDesc(LegacyStorageName, EPropertyBagPropertyType::String),
		FPropertyBagPropertyDesc(LegacyOverrideName, EPropertyBagPropertyType::Bool)
	});
	LegacyPropertyBag.SetValueString(LegacyStorageName, TEXT("legacy pin value"));
	LegacyPropertyBag.SetValueBool(LegacyOverrideName, true);
	*CVarNode->GetMutableDynamicProperties_Unsafe() = MoveTemp(LegacyPropertyBag);

	FMovieGraphSetCVarValueNodeTestAccessor::MigrateLegacyDynamicPropertyStorage(CVarNode);

	const FName CompactStorageName = CVarNode->GetDynamicPropertyStorageName(FName(CVarName));
	TestTrue(TEXT("Migrated storage name uses the compact prefix"), CompactStorageName.ToString().StartsWith(TEXT("CVarId_")));
	TestNotEqual(TEXT("Compact storage differs from legacy encoding"), CompactStorageName, LegacyStorageName);
	const TValueOrError<FString, EPropertyBagResult> MigratedValue =
		CVarNode->GetMutableDynamicProperties_Unsafe()->GetValueString(CompactStorageName);
	TestTrue(TEXT("Legacy string value remains readable"), MigratedValue.IsValid());
	if (MigratedValue.IsValid())
	{
		TestEqual(TEXT("Legacy string value is preserved"), MigratedValue.GetValue(), FString(TEXT("legacy pin value")));
	}
	TestTrue(TEXT("Legacy override state is preserved"), CVarNode->IsDynamicPropertyOverridden(FName(CVarName)));

	const TArray<FMoviePipelineConsoleVariableEntry> ResolvedValues = CVarNode->GetResolvedConsoleVariables();
	TestEqual(TEXT("Migrated node resolves one CVar"), ResolvedValues.Num(), 1);
	if (ResolvedValues.Num() == 1)
	{
		TestEqual(TEXT("Resolved CVar uses migrated value"), ResolvedValues[0].StringValue, FString(TEXT("legacy pin value")));
	}

	const FName RenamedCVarName(TEXT("r.Test.RenamedStorage"));
	FMovieGraphSetCVarValueNodeTestAccessor::RenameCVar(CVarNode, FName(CVarName), RenamedCVarName);
	TestEqual(TEXT("Renaming a CVar preserves its compact storage ID"),
		CVarNode->GetDynamicPropertyStorageName(RenamedCVarName), CompactStorageName);
	const TValueOrError<FString, EPropertyBagResult> RenamedValue =
		CVarNode->GetMutableDynamicProperties_Unsafe()->GetValueString(CompactStorageName);
	TestTrue(TEXT("Renaming a CVar preserves its stored value"),
		RenamedValue.IsValid() && RenamedValue.GetValue() == TEXT("legacy pin value"));
	TestTrue(TEXT("Renaming a CVar preserves its override state"), CVarNode->IsDynamicPropertyOverridden(RenamedCVarName));

	return true;
}
} // namespace UE::MovieGraph::Private::Tests

#endif // WITH_DEV_AUTOMATION_TESTS
