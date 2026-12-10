// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Blueprint/ScriptExceptionCapture.h"
#include "Editor.h"
#include "Engine/World.h"
#include "GameplayTagContainer.h"
#include "Misc/DataValidation.h"
#include "StructUtils/PropertyBag.h"
#include "SmartObjectDefinition.h"
#include "SmartObjectPersistentCollection.h"
#include "SmartObjectsEditorSubsystem.h"
#include "SmartObjectTestTypes.h"
#include "SmartObjectTypes.h"
#include "UObject/Package.h"
#include "UObject/PropertyAccessUtil.h"
#include "WorldConditions/SmartObjectWorldConditionObjectTagQuery.h"
#include "WorldConditions/SmartObjectWorldConditionSlotTagQuery.h"
#include "WorldConditions/SmartObjectWorldConditionSchema.h"

namespace UE::SmartObject::Tests::ScriptEditing
{
	FString CaptureScriptErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}

	/** Sets a property on the definition the way Python's set_editor_property does, including the change notifications. */
	template<typename T>
	bool SetAsScript(USmartObjectDefinition& Definition, const FName PropertyName, const T& Value)
	{
		const FProperty* Property = USmartObjectDefinition::StaticClass()->FindPropertyByName(PropertyName);
		return Property != nullptr && PropertyAccessUtil::SetPropertyValue_Object(Property, &Definition, Property, &Value, 0,
			PropertyAccessUtil::EditorReadOnlyFlags, EPropertyAccessChangeNotifyMode::Always) == EPropertyAccessResultFlags::Success;
	}

	/** A definition asset in a temporary package: Slots and Preconditions are EditDefaultsOnly, which a script can set only on an asset. */
	struct FScopedDefinitionAsset
	{
		FScopedDefinitionAsset()
		{
			UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/SmartObjectsScriptEditing_%s"), *FGuid::NewGuid().ToString()));
			Definition = NewObject<USmartObjectDefinition>(Package, TEXT("Definition"), RF_Public | RF_Standalone);
		}
		~FScopedDefinitionAsset()
		{
			Definition->ClearFlags(RF_Public | RF_Standalone);
			Definition->MarkAsGarbage();
		}
		USmartObjectDefinition* Definition = nullptr;
	};

	FWorldConditionQueryDefinition MakeQuery(const FWorldConditionEditable& Row)
	{
		FWorldConditionQueryDefinition Query;
		Query.SetSchemaClass(USmartObjectWorldConditionSchema::StaticClass());
		Query.AddCondition(Row);
		return Query;
	}

	/** The definition's parameters, which a script edits in place through the property bag's own functions. */
	FInstancedPropertyBag& GetMutableParameters(USmartObjectDefinition& Definition)
	{
		return *USmartObjectDefinition::StaticClass()->FindPropertyByName(TEXT("Parameters"))->ContainerPtrToValuePtr<FInstancedPropertyBag>(&Definition);
	}

	bool HasTarget(TConstArrayView<FSmartObjectBindingEndpoint> Targets, const FGuid OwnerID, const TCHAR* Path)
	{
		return Targets.ContainsByPredicate([OwnerID, Path](const FSmartObjectBindingEndpoint& Endpoint) { return Endpoint.OwnerID == OwnerID && Endpoint.Path == Path; });
	}
}

// Slots replaced from script get the repairs the editor's Add Slot applies: unique IDs and a precondition schema.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmartObjectsScriptEditingSlotRepairTest, "System.AI.SmartObjects.ScriptEditing.SlotRepair",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmartObjectsScriptEditingSlotRepairTest::RunTest(const FString& Parameters)
{
	using namespace UE::SmartObject::Tests::ScriptEditing;

	const FScopedDefinitionAsset Asset;
	USmartObjectDefinition* Definition = Asset.Definition;
	FSmartObjectSlotDefinition First;
	First.ID = FGuid::NewGuid();
	FSmartObjectSlotDefinition Duplicate = First;
	FSmartObjectSlotDefinition Fresh; // A script-constructed slot has a zero ID and no precondition schema.
	const TArray<FSmartObjectSlotDefinition> NewSlots = { First, Duplicate, Fresh };
	AddExpectedMessagePlain(TEXT("slot 1 had the ID of an earlier slot and was given a new one"), ELogVerbosity::Warning);
	if (!TestTrue(TEXT("The slots are set as a script sets them"), SetAsScript(*Definition, TEXT("Slots"), NewSlots)))
	{
		return false;
	}

	const TConstArrayView<FSmartObjectSlotDefinition> Slots = Definition->GetSlots();
	TestEqual(TEXT("The first slot keeps its ID"), Slots[0].ID, First.ID);
	TestTrue(TEXT("The duplicated ID is replaced"), Slots[1].ID.IsValid() && Slots[1].ID != First.ID);
	TestTrue(TEXT("The zero ID is replaced"), Slots[2].ID.IsValid() && Slots[2].ID != Slots[1].ID && Slots[2].ID != First.ID);
	for (const FSmartObjectSlotDefinition& Slot : Slots)
	{
		TestTrue(TEXT("Every slot query has a schema"), Slot.SelectionPreconditions.GetSchemaClass().Get() != nullptr);
	}
	TestTrue(TEXT("The definition's own query has a schema"), Definition->GetPreconditions().GetSchemaClass().Get() != nullptr);

	const FProperty* SlotIDProperty = FSmartObjectSlotReference::StaticStruct()->FindPropertyByName(TEXT("SlotID"));
	const FProperty* IndexProperty = FSmartObjectSlotReference::StaticStruct()->FindPropertyByName(TEXT("Index"));
	if (TestNotNull(TEXT("SlotID is reflected"), SlotIDProperty) && TestNotNull(TEXT("Index is reflected"), IndexProperty))
	{
		TestTrue(TEXT("A slot link's target is editable"), SlotIDProperty->HasAnyPropertyFlags(CPF_Edit) && !SlotIDProperty->HasAnyPropertyFlags(CPF_EditConst));
		TestTrue(TEXT("Its index is readable but resolved by the definition"), IndexProperty->HasAllPropertyFlags(CPF_Edit | CPF_EditConst));
	}
	return true;
}

// A query edited from script is recompiled, as the details panel does, so it takes effect without a save and reload.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmartObjectsScriptEditingPreconditionsTest, "System.AI.SmartObjects.ScriptEditing.PreconditionsRecompile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmartObjectsScriptEditingPreconditionsTest::RunTest(const FString& Parameters)
{
	using namespace UE::SmartObject::Tests::ScriptEditing;

	const FWorldConditionQueryDefinition Query = MakeQuery(
		FWorldConditionEditable(0, EWorldConditionOperator::Copy, FConstStructView::Make(FSmartObjectWorldConditionObjectTagQuery())));

	const FScopedDefinitionAsset Asset;
	USmartObjectDefinition* Definition = Asset.Definition;
	if (!TestTrue(TEXT("The preconditions are set as a script sets them"), SetAsScript(*Definition, TEXT("Preconditions"), Query)))
	{
		return false;
	}
	TestTrue(TEXT("The edited preconditions are compiled"), Definition->GetPreconditions().IsValid());

	TArray<FSmartObjectSlotDefinition> Slots;
	Slots.AddDefaulted();
	Slots[0].SelectionPreconditions = Query;
	if (!TestTrue(TEXT("The slots are set as a script sets them"), SetAsScript(*Definition, TEXT("Slots"), Slots)))
	{
		return false;
	}
	TestTrue(TEXT("An edited slot query is compiled"), Definition->GetSlots()[0].SelectionPreconditions.IsValid());
	return true;
}

// The runtime builds a query's context data from the definition's schema, so a script cannot give a query a schema outside that hierarchy.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmartObjectsScriptEditingSchemaTest, "System.AI.SmartObjects.ScriptEditing.QuerySchema",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmartObjectsScriptEditingSchemaTest::RunTest(const FString& Parameters)
{
	using namespace UE::SmartObject::Tests::ScriptEditing;

	const FScopedDefinitionAsset Asset;
	USmartObjectDefinition* Definition = Asset.Definition;

	FWorldConditionQueryDefinition Unrelated;
	Unrelated.SetSchemaClass(USmartObjectTestUnrelatedSchema::StaticClass());
	if (!TestTrue(TEXT("The preconditions are set as a script sets them"), SetAsScript(*Definition, TEXT("Preconditions"), Unrelated)))
	{
		return false;
	}
	TestTrue(TEXT("A schema outside the definition's hierarchy is replaced by the definition's"),
		Definition->GetPreconditions().GetSchemaClass().Get() == Definition->GetWorldConditionSchemaClass().Get());

	FWorldConditionQueryDefinition Base;
	Base.SetSchemaClass(UWorldConditionSchema::StaticClass());
	SetAsScript(*Definition, TEXT("Preconditions"), Base);
	TestTrue(TEXT("A base of the definition's schema is kept"), Definition->GetPreconditions().GetSchemaClass().Get() == UWorldConditionSchema::StaticClass());

	TArray<FSmartObjectSlotDefinition> Slots;
	Slots.AddDefaulted();
	Slots[0].SelectionPreconditions = Unrelated;
	if (!TestTrue(TEXT("The slots are set as a script sets them"), SetAsScript(*Definition, TEXT("Slots"), Slots)))
	{
		return false;
	}
	TestTrue(TEXT("A slot query's unrelated schema is replaced too"),
		Definition->GetSlots()[0].SelectionPreconditions.GetSchemaClass().Get() == Definition->GetWorldConditionSchemaClass().Get());
	return true;
}

// Conditions the editor's pickers refuse are reported by data validation (as warnings) when a script produces them.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmartObjectsScriptEditingDataValidationTest, "System.AI.SmartObjects.ScriptEditing.DataValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmartObjectsScriptEditingDataValidationTest::RunTest(const FString& Parameters)
{
	using namespace UE::SmartObject::Tests::ScriptEditing;

	const FScopedDefinitionAsset Asset;
	USmartObjectDefinition* Definition = Asset.Definition;
	SetAsScript(*Definition, TEXT("Preconditions"), MakeQuery(FWorldConditionEditable()));

	FDataValidationContext Context;
	static_cast<const UObject*>(Definition)->IsDataValid(Context); // Protected on the definition, public on UObject (as the validator calls it).
	const bool bReported = Context.GetIssues().ContainsByPredicate([](const FDataValidationContext::FIssue& Issue)
		{
			const FString Text = Issue.TokenizedMessage.IsValid() ? Issue.TokenizedMessage->ToText().ToString() : Issue.Message.ToString();
			return Issue.Severity == EMessageSeverity::Warning && Text.Contains(TEXT("Preconditions: Condition 0 is empty."));
		});
	TestTrue(TEXT("An empty precondition row is reported as a warning"), bReported);
	return true;
}

// Script entry points: the World Partition collection build refuses what the Build menu cannot do, and the collection buttons are callable.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmartObjectsScriptEditingEntryPointsTest, "System.AI.SmartObjects.ScriptEditing.EntryPoints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmartObjectsScriptEditingEntryPointsTest::RunTest(const FString& Parameters)
{
	using namespace UE::SmartObject::Tests::ScriptEditing;

	for (const TCHAR* Name : { TEXT("RebuildCollection"), TEXT("ClearCollection") })
	{
		const UFunction* Function = ASmartObjectPersistentCollection::StaticClass()->FindFunctionByName(Name);
		if (TestNotNull(Name, Function))
		{
			TestTrue(FString::Printf(TEXT("%s is exposed to Python"), Name), Function->HasMetaData(TEXT("PythonCallable")));
		}
	}

	const UFunction* Build = USmartObjectsEditorSubsystem::StaticClass()->FindFunctionByName(TEXT("BuildWorldPartitionCollections"));
	if (TestNotNull(TEXT("BuildWorldPartitionCollections"), Build))
	{
		TestTrue(TEXT("The build is exposed to Python"), Build->HasMetaData(TEXT("PythonCallable")));
		TestFalse(TEXT("The build is not exposed to Blueprint"), Build->HasAnyFunctionFlags(FUNC_BlueprintCallable));
	}

	if (!TestNotNull(TEXT("The editor exists"), GEditor))
	{
		return false;
	}
	USmartObjectsEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<USmartObjectsEditorSubsystem>();
	if (!TestNotNull(TEXT("The Smart Objects editor subsystem exists"), Subsystem))
	{
		return false;
	}

	if (GEditor->PlayWorld != nullptr)
	{
		AddWarning(TEXT("A play session is running; the World Partition build refusals are not checked."));
		return true;
	}

	TestEqual(TEXT("Building None raises"), CaptureScriptErrors([Subsystem]() { Subsystem->BuildWorldPartitionCollections(nullptr); }),
		FString(TEXT("Pass the World Partition world to build; got None.")));

	UWorld* EditorWorld = UWorld::CreateWorld(EWorldType::Editor, /*bInformEngineOfWorld*/false, TEXT("SmartObjectsScriptEditingWorld"));
	TestEqual(TEXT("Building a world without World Partition raises"), CaptureScriptErrors([Subsystem, EditorWorld]() { Subsystem->BuildWorldPartitionCollections(EditorWorld); }),
		FString::Printf(TEXT("World '%s' is not a World Partition world; rebuild its collection with ASmartObjectPersistentCollection.RebuildCollection."), *EditorWorld->GetName()));
	EditorWorld->DestroyWorld(/*bInformEngineOfWorld*/false);

	UWorld* GameWorld = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld*/false, TEXT("SmartObjectsScriptEditingGameWorld"));
	TestEqual(TEXT("Building a play-session world raises"), CaptureScriptErrors([Subsystem, GameWorld]() { Subsystem->BuildWorldPartitionCollections(GameWorld); }),
		FString(TEXT("Smart Object collections are built for the editor world, not for a play session.")));
	GameWorld->DestroyWorld(/*bInformEngineOfWorld*/false);
	return true;
}

// Bindings authored from script: what the binding menu offers, its type checks, the value applied at once, removal and Promote to Parameter.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmartObjectsScriptEditingBindingsTest, "System.AI.SmartObjects.ScriptEditing.Bindings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmartObjectsScriptEditingBindingsTest::RunTest(const FString& Parameters)
{
	using namespace UE::SmartObject::Tests::ScriptEditing;

	for (const TCHAR* Name : { TEXT("GetBindableTargets"), TEXT("GetBindingSources"), TEXT("GetParametersBindingID"), TEXT("ResolveBindingPath"),
		TEXT("GetBindings"), TEXT("SetBinding"), TEXT("ClearBinding"), TEXT("PromoteToParameter") })
	{
		const UFunction* Function = USmartObjectsEditorSubsystem::StaticClass()->FindFunctionByName(Name);
		if (TestNotNull(Name, Function))
		{
			TestTrue(FString::Printf(TEXT("%s is exposed to Python, not Blueprint"), Name),
				Function->HasMetaData(TEXT("PythonCallable")) && !Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		}
	}

	USmartObjectsEditorSubsystem* Subsystem = GEditor != nullptr ? GEditor->GetEditorSubsystem<USmartObjectsEditorSubsystem>() : nullptr;
	if (Subsystem == nullptr)
	{
		AddError(TEXT("The Smart Objects editor subsystem exists"));
		return false;
	}

	const FScopedDefinitionAsset Asset;
	USmartObjectDefinition* Definition = Asset.Definition;
	TArray<FSmartObjectSlotDefinition> NewSlots;
	NewSlots.AddDefaulted();
	NewSlots[0].Offset = FVector3f(1.f, 7.f, 3.f);
	// Row 1 is empty, so compiling packs row 2 into compiled condition 1: only row 0 can be bound.
	NewSlots[0].SelectionPreconditions = MakeQuery(
		FWorldConditionEditable(0, EWorldConditionOperator::Copy, FConstStructView::Make(FSmartObjectWorldConditionObjectTagQuery())));
	NewSlots[0].SelectionPreconditions.AddCondition(FWorldConditionEditable());
	NewSlots[0].SelectionPreconditions.AddCondition(
		FWorldConditionEditable(0, EWorldConditionOperator::And, FConstStructView::Make(FSmartObjectWorldConditionObjectTagQuery())));
	if (!TestTrue(TEXT("The slots are set as a script sets them"), SetAsScript(*Definition, TEXT("Slots"), NewSlots)))
	{
		return false;
	}
	const FGuid SlotID = Definition->GetSlots()[0].ID;
	FInstancedPropertyBag& Bag = GetMutableParameters(*Definition);
	Bag.AddProperty(TEXT("Radius"), EPropertyBagPropertyType::Float);
	Bag.SetValueFloat(TEXT("Radius"), 250.f);
	Bag.AddProperty(TEXT("Tags"), EPropertyBagPropertyType::Struct, TBaseStructure<FGameplayTagQuery>::Get());
	const FGuid ParametersID = Subsystem->GetParametersBindingID(Definition);

	const TArray<FSmartObjectBindingEndpoint> Targets = Subsystem->GetBindableTargets(Definition);
	TestTrue(TEXT("A slot's vector members are offered"), HasTarget(Targets, SlotID, TEXT("Offset.X")));
	TestTrue(TEXT("A precondition's properties are offered"), HasTarget(Targets, SlotID, TEXT("SelectionPreconditions.EditableConditions[0].Condition.TagQuery")));
	TestFalse(TEXT("Hidden properties are not offered"), HasTarget(Targets, SlotID, TEXT("ID.A")));
	TestFalse(TEXT("A tag query is offered as one value"), HasTarget(Targets, SlotID, TEXT("UserTagFilter.TokenStreamVersion")));
	TestFalse(TEXT("A condition row is not a target itself"), HasTarget(Targets, SlotID, TEXT("SelectionPreconditions.EditableConditions[0]")));
	TestFalse(TEXT("Slots are addressed by their own ID"), Targets.ContainsByPredicate([](const FSmartObjectBindingEndpoint& Endpoint) { return Endpoint.Path.StartsWith(TEXT("Slots")); }));
	TestFalse(TEXT("A condition after an empty one is not offered"), HasTarget(Targets, SlotID, TEXT("SelectionPreconditions.EditableConditions[2].Condition.TagQuery")));
	TestFalse(TEXT("Editor-only properties are not offered"), Targets.ContainsByPredicate([](const FSmartObjectBindingEndpoint& Endpoint)
		{
			return Endpoint.Path.StartsWith(TEXT("PreviewData")) || Endpoint.Path.StartsWith(TEXT("DEBUG_"));
		}));

	const FPropertyBindingPath OffsetX = Subsystem->ResolveBindingPath(Definition, SlotID, TEXT("Offset.X"));
	const FPropertyBindingPath Radius = Subsystem->ResolveBindingPath(Definition, ParametersID, TEXT("Radius"));
	const TArray<FSmartObjectBindingEndpoint> Sources = Subsystem->GetBindingSources(Definition, OffsetX);
	TestTrue(TEXT("The float parameter is a source for a float"), Sources.ContainsByPredicate([](const FSmartObjectBindingEndpoint& Endpoint) { return Endpoint.Path == TEXT("Radius"); }));
	TestFalse(TEXT("The tag query parameter is not"), Sources.ContainsByPredicate([](const FSmartObjectBindingEndpoint& Endpoint) { return Endpoint.Path == TEXT("Tags"); }));

	TestEqual(TEXT("Binding does not raise"), CaptureScriptErrors([Subsystem, Definition, &OffsetX, &Radius]() { Subsystem->SetBinding(Definition, OffsetX, Radius); }), FString());
	TestEqual(TEXT("The parameter's value is applied at once"), Definition->GetSlots()[0].Offset.X, 250.f);
	TArray<FSmartObjectBindingInfo> Bindings = Subsystem->GetBindings(Definition);
	TestTrue(TEXT("The binding is listed"), Bindings.Num() == 1 && Bindings[0].Source.Path == TEXT("Radius") && Bindings[0].Target.Path == TEXT("Offset.X"));

	const FPropertyBindingPath TagQuery = Subsystem->ResolveBindingPath(Definition, SlotID, TEXT("SelectionPreconditions.EditableConditions[0].Condition.TagQuery"));
	const FPropertyBindingPath Tags = Subsystem->ResolveBindingPath(Definition, ParametersID, TEXT("Tags"));
	TestEqual(TEXT("Binding into a precondition does not raise"), CaptureScriptErrors([Subsystem, Definition, &TagQuery, &Tags]() { Subsystem->SetBinding(Definition, TagQuery, Tags); }), FString());
	TestEqual(TEXT("Each binding is listed once"), Subsystem->GetBindings(Definition).Num(), 2);

	const FPropertyBindingPath Enabled = Subsystem->ResolveBindingPath(Definition, SlotID, TEXT("bEnabled"));
	TestEqual(TEXT("An incompatible type is refused"), CaptureScriptErrors([Subsystem, Definition, &Enabled, &Radius]() { Subsystem->SetBinding(Definition, Enabled, Radius); }),
		FString(TEXT("'Radius' cannot be copied into 'bEnabled' (bool).")));
	TestEqual(TEXT("A parameter is not a target"), CaptureScriptErrors([Subsystem, Definition, &Radius]() { Subsystem->SetBinding(Definition, Radius, Radius); }),
		FString(TEXT("Parameters are binding sources; bind a property of the definition, a slot or slot data to them.")));
	const FPropertyBindingPath ShiftedCondition = Subsystem->ResolveBindingPath(Definition, SlotID, TEXT("SelectionPreconditions.EditableConditions[2].Condition.TagQuery"));
	TestEqual(TEXT("A condition compiled at another index is refused"), CaptureScriptErrors([Subsystem, Definition, &ShiftedCondition, &Tags]() { Subsystem->SetBinding(Definition, ShiftedCondition, Tags); }),
		FString(TEXT("Condition 2 cannot be bound: it or an earlier condition is empty or not allowed by the schema, so it is not compiled at that index.")));
	const FPropertyBindingPath IndexedScalar = Subsystem->ResolveBindingPath(Definition, SlotID, TEXT("Offset[0].Z"));
	TestEqual(TEXT("An index on a property that is not an array is refused"), CaptureScriptErrors([Subsystem, Definition, &IndexedScalar, &Radius]() { Subsystem->SetBinding(Definition, IndexedScalar, Radius); }),
		FString(TEXT("'Offset' is not an array; address it without an index.")));
	TestEqual(TEXT("A refused binding changes nothing"), Subsystem->GetBindings(Definition).Num(), 2);
	TestEqual(TEXT("A query's compiled half cannot be addressed"),
		CaptureScriptErrors([Subsystem, Definition, SlotID]() { Subsystem->ResolveBindingPath(Definition, SlotID, TEXT("SelectionPreconditions.SharedDefinition.Conditions[999].TagQuery")); }),
		FString(TEXT("'SharedDefinition' holds internal compiled data; address a condition through SelectionPreconditions.EditableConditions[i].Condition.")));
	TestEqual(TEXT("An index past the end of an array is refused before the path is resolved"),
		CaptureScriptErrors([Subsystem, Definition, SlotID]() { Subsystem->ResolveBindingPath(Definition, SlotID, TEXT("SelectionPreconditions.EditableConditions[9].Condition.TagQuery")); }),
		FString(TEXT("'EditableConditions[9]' is out of range; the array has 3 elements.")));

	{
		// A C++ caller (or an in-place container edit) can change condition rows without recompiling the query. Binding compiles the
		// target's query first, so the binding lands on the row's own condition.
		const FScopedDefinitionAsset StaleAsset;
		USmartObjectDefinition* StaleDefinition = StaleAsset.Definition;
		TArray<FSmartObjectSlotDefinition> StaleSlots;
		StaleSlots.AddDefaulted();
		StaleSlots[0].SelectionPreconditions = MakeQuery(
			FWorldConditionEditable(0, EWorldConditionOperator::Copy, FConstStructView::Make(FSmartObjectWorldConditionObjectTagQuery())));
		StaleSlots[0].SelectionPreconditions.AddCondition(
			FWorldConditionEditable(0, EWorldConditionOperator::And, FConstStructView::Make(FSmartObjectWorldConditionSlotTagQuery())));
		SetAsScript(*StaleDefinition, TEXT("Slots"), StaleSlots);
		FWorldConditionQueryDefinition& StaleQuery = const_cast<FSmartObjectSlotDefinition&>(StaleDefinition->GetSlots()[0]).SelectionPreconditions;
		const FArrayProperty* RowsProperty = CastField<FArrayProperty>(FWorldConditionQueryDefinition::StaticStruct()->FindPropertyByName(TEXT("EditableConditions")));
		if (RowsProperty == nullptr)
		{
			AddError(TEXT("FWorldConditionQueryDefinition::EditableConditions is reflected"));
			return false;
		}
		FScriptArrayHelper(RowsProperty, RowsProperty->ContainerPtrToValuePtr<void>(&StaleQuery)).SwapValues(0, 1);
		StaleQuery.AddCondition(FWorldConditionEditable(0, EWorldConditionOperator::And, FConstStructView::Make(FSmartObjectWorldConditionObjectTagQuery())));
		GetMutableParameters(*StaleDefinition).AddProperty(TEXT("Tags"), EPropertyBagPropertyType::Struct, TBaseStructure<FGameplayTagQuery>::Get());
		const FGuid StaleSlotID = StaleDefinition->GetSlots()[0].ID;
		const FPropertyBindingPath StaleSource = Subsystem->ResolveBindingPath(StaleDefinition, Subsystem->GetParametersBindingID(StaleDefinition), TEXT("Tags"));

		const FPropertyBindingPath SwappedRow = Subsystem->ResolveBindingPath(StaleDefinition, StaleSlotID, TEXT("SelectionPreconditions.EditableConditions[0].Condition.TagQuery"));
		TestEqual(TEXT("A row swapped without recompiling can be bound"),
			CaptureScriptErrors([Subsystem, StaleDefinition, &SwappedRow, &StaleSource]() { Subsystem->SetBinding(StaleDefinition, SwappedRow, StaleSource); }), FString());
		const FWorldConditionQuerySharedDefinition* Compiled = StaleQuery.GetSharedDefinition();
		TestTrue(TEXT("The query was compiled from the current rows, so the binding is retargeted to the row's own condition"),
			Compiled != nullptr && Compiled->GetConditions().Num() == 3
			&& Compiled->GetConditions()[0].GetScriptStruct() == FSmartObjectWorldConditionSlotTagQuery::StaticStruct());

		const FPropertyBindingPath AddedRow = Subsystem->ResolveBindingPath(StaleDefinition, StaleSlotID, TEXT("SelectionPreconditions.EditableConditions[2].Condition.TagQuery"));
		TestEqual(TEXT("A row added without recompiling can be bound"),
			CaptureScriptErrors([Subsystem, StaleDefinition, &AddedRow, &StaleSource]() { Subsystem->SetBinding(StaleDefinition, AddedRow, StaleSource); }), FString());
		TestEqual(TEXT("Both condition bindings are listed"), Subsystem->GetBindings(StaleDefinition).Num(), 2);

		// The path resolver follows object references; a path through one must be refused before it can reach a struct container.
		const TArray<TObjectPtr<USmartObjectBehaviorDefinition>> Behaviors = { NewObject<USmartObjectTestBehaviorDefinition>(StaleDefinition) };
		SetAsScript(*StaleDefinition, TEXT("DefaultBehaviorDefinitions"), Behaviors);
		const TArray<FSmartObjectBindingEndpoint> StaleTargets = Subsystem->GetBindableTargets(StaleDefinition);
		const FSmartObjectBindingEndpoint* RootTarget = StaleTargets.FindByPredicate([](const FSmartObjectBindingEndpoint& Endpoint) { return Endpoint.OwnerName == TEXT("Root"); });
		if (RootTarget == nullptr)
		{
			AddError(TEXT("The definition itself has bindable targets"));
			return false;
		}
		const FGuid RootID = RootTarget->OwnerID;
		TestEqual(TEXT("A path through an object reference is refused before it is resolved"),
			CaptureScriptErrors([Subsystem, StaleDefinition, RootID]() { Subsystem->ResolveBindingPath(StaleDefinition, RootID, TEXT("DefaultBehaviorDefinitions[0].Nodes[999].Value")); }),
			FString(TEXT("'DefaultBehaviorDefinitions' references an object; properties inside objects cannot be bound from a definition.")));
	}

	TestEqual(TEXT("Clearing does not raise"), CaptureScriptErrors([Subsystem, Definition, &OffsetX]() { Subsystem->ClearBinding(Definition, OffsetX); }), FString());
	TestEqual(TEXT("The cleared binding is gone"), Subsystem->GetBindings(Definition).Num(), 1);
	TestEqual(TEXT("Clearing again raises"), CaptureScriptErrors([Subsystem, Definition, &OffsetX]() { Subsystem->ClearBinding(Definition, OffsetX); }),
		FString(TEXT("The target has no binding to remove.")));

	const FPropertyBindingPath OffsetY = Subsystem->ResolveBindingPath(Definition, SlotID, TEXT("Offset.Y"));
	FPropertyBindingPath Promoted;
	TestEqual(TEXT("Promoting does not raise"), CaptureScriptErrors([Subsystem, Definition, &OffsetY, &Promoted]() { Promoted = Subsystem->PromoteToParameter(Definition, OffsetY, NAME_None); }), FString());
	TestNotNull(TEXT("The parameter is created with the property's name"), Definition->GetDefaultParameters().FindPropertyDescByName(TEXT("Y")));
	const TValueOrError<float, EPropertyBagResult> PromotedValue = Definition->GetDefaultParameters().GetValueFloat(TEXT("Y"));
	TestTrue(TEXT("The parameter takes the property's current value"), PromotedValue.HasValue() && PromotedValue.GetValue() == 7.f);
	TestTrue(TEXT("The target is bound to the returned parameter"), Subsystem->GetBindings(Definition).ContainsByPredicate([&Promoted](const FSmartObjectBindingInfo& Info)
		{
			return Info.Target.Path == TEXT("Offset.Y") && Info.Source.Path == TEXT("Y") && Info.Source.OwnerID == Promoted.GetStructID();
		}));
	TestEqual(TEXT("None raises"), CaptureScriptErrors([Subsystem]() { Subsystem->GetBindings(nullptr); }), FString(TEXT("Pass the Smart Object definition; got None.")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
