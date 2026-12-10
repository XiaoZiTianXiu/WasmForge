// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslTestFixture.h"
#include "BlueprintDslDocs.h"
#include "BlueprintDslShared.h"

#include "AI/Navigation/NavAgentSelector.h"
#include "BlueprintActionDatabase.h"
#include "BlueprintEditorLibrary.h"
#include "Editor.h"
#include "GameFramework/InputSettings.h"
#include "InputCoreTypes.h"
#include "K2Node_AddComponent.h"
#include "K2Node_AddDelegate.h"
#include "K2Node_BaseAsyncTask.h"
#include "K2Node_CallDelegate.h"
#include "K2Node_CallParentFunction.h"
#include "K2Node_ClearDelegate.h"
#include "K2Node_ComponentBoundEvent.h"
#include "K2Node_CreateDelegate.h"
#include "K2Node_Event.h"
#include "K2Node_InputAxisEvent.h"
#include "K2Node_InputKey.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_Message.h"
#include "K2Node_RemoveDelegate.h"
#include "Kismet/KismetMathLibrary.h"
#include "Misc/Guid.h"

namespace BlueprintDslTest
{
	/** An Add Component node the editor makes when a component is dragged into a graph. The text
	 *  never creates one; it anchors the existing node by its template name. */
	void AddComponentNode(UBlueprint& Blueprint, const TCHAR* TemplateName)
	{
		UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(&Blueprint);
		// The anchor id is the template pin's default, which the editor sets to the template's name.
		UStaticMeshComponent* Template = NewObject<UStaticMeshComponent>(
			Blueprint.GeneratedClass, FName(TemplateName), RF_ArchetypeObject | RF_Public);
		Blueprint.ComponentTemplates.Add(Template);
		UK2Node_AddComponent* Node = NewObject<UK2Node_AddComponent>(Graph);
		Node->FunctionReference.SetExternalMember(GET_FUNCTION_NAME_CHECKED(AActor, AddComponent), AActor::StaticClass());
		Node->TemplateType = UStaticMeshComponent::StaticClass();
		Graph->AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
		Node->CreateNewGuid();
		Node->PostPlacedNewNode();
		Node->AllocateDefaultPins();
		Node->GetTemplateNamePinChecked()->DefaultValue = Template->GetName();
	}

	const TCHAR* const DeadAnchorDoc = TEXT(
		"(event `DslDeadAnchor`\n"
		"  (for _index (range 3)\n"
		"    (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_BoolToString` (`KismetMathLibrary.Conv_IntToBool` _index)))))\n");

	static UK2Node_FunctionEntry* FunctionEntryOf(UBlueprint& Blueprint, const TCHAR* FunctionName)
	{
		UEdGraph* Graph = FindFunctionGraph(Blueprint, FunctionName);
		TArray<UK2Node_FunctionEntry*> Entries;
		if (Graph)
		{
			Graph->GetNodesOfClass(Entries);
		}
		return Entries.IsEmpty() ? nullptr : Entries[0];
	}

	static TArray<UK2Node_FunctionResult*> ResultNodesOf(UBlueprint& Blueprint, const TCHAR* FunctionName)
	{
		TArray<UK2Node_FunctionResult*> Results;
		if (UEdGraph* Graph = FindFunctionGraph(Blueprint, FunctionName))
		{
			Graph->GetNodesOfClass(Results);
		}
		return Results;
	}

	// The event-graph call to the Blueprint's own function, the caller a signature edit refreshes.
	static UK2Node_CallFunction* CallTo(UBlueprint& Blueprint, const TCHAR* FunctionName)
	{
		for (UEdGraphNode* Node : PageNodes(Blueprint))
		{
			UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
			if (Call && Call->FunctionReference.GetMemberName() == FName(FunctionName))
			{
				return Call;
			}
		}
		return nullptr;
	}

	static const FBPVariableDescription* LocalOf(UBlueprint& Blueprint, const TCHAR* FunctionName, const TCHAR* LocalName)
	{
		const UK2Node_FunctionEntry* Entry = FunctionEntryOf(Blueprint, FunctionName);
		return Entry ? Entry->LocalVariables.FindByPredicate([LocalName](const FBPVariableDescription& Local)
		{
			return Local.VarName == FName(LocalName);
		}) : nullptr;
	}

	static void AddLocal(UBlueprint& Blueprint, const TCHAR* FunctionName, const TCHAR* LocalName, const FEdGraphPinType& Type)
	{
		FBlueprintEditorUtils::AddLocalVariable(&Blueprint, FindFunctionGraph(Blueprint, FunctionName), FName(LocalName), Type);
	}

	// A function with an Integer output whose only result node no execution reaches.
	static void AddUnreachedOutput(UBlueprint& Blueprint)
	{
		AddOwnFunction(Blueprint, TEXT("DslUnreached"), TEXT("Test"), {}, { { TEXT("Total"), IntType() } });
		UK2Node_FunctionEntry* Entry = FunctionEntryOf(Blueprint, TEXT("DslUnreached"));
		if (UEdGraphPin* Then = Entry ? Entry->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output) : nullptr)
		{
			Then->BreakAllPinLinks();
		}
	}

	static void ExpectOutputKept(FAutomationTestBase& Test, UBlueprint& Blueprint)
	{
		const TArray<UK2Node_FunctionResult*> Results = ResultNodesOf(Blueprint, TEXT("DslUnreached"));
		Test.TestTrue(TEXT("a result node still carries Total"), Results.ContainsByPredicate([](const UK2Node_FunctionResult* Node)
		{
			return Node->UserDefinedPinExists(FName(TEXT("Total")));
		}));
	}

	// A function with a result node but no outputs, the shape the editor leaves after its last output is removed.
	static void AddResultWithoutOutputs(UBlueprint& Blueprint)
	{
		AddOwnFunction(Blueprint, TEXT("DslFirstOut"), TEXT("Test"));
		if (UK2Node_FunctionEntry* Entry = FunctionEntryOf(Blueprint, TEXT("DslFirstOut")))
		{
			FBlueprintEditorUtils::FindOrCreateFunctionResultNode(Entry);
		}
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
	}

	static void ExpectOneReachedResult(FAutomationTestBase& Test, UBlueprint& Blueprint)
	{
		const TArray<UK2Node_FunctionResult*> Results = ResultNodesOf(Blueprint, TEXT("DslFirstOut"));
		if (!Test.TestEqual(TEXT("one result node"), Results.Num(), 1))
		{
			return;
		}
		const UEdGraphPin* Execute = Results[0]->FindPin(UEdGraphSchema_K2::PN_Execute, EGPD_Input);
		Test.TestTrue(TEXT("execution reaches it"), Execute && !Execute->LinkedTo.IsEmpty());
		const UEdGraphPin* Total = Results[0]->FindPin(FName(TEXT("Total")), EGPD_Input);
		Test.TestTrue(TEXT("its Total output returns 5"), Total && Total->DefaultValue == TEXT("5"));
	}

	/** A function with an Integer parameter and an event-graph call to it, so a signature edit has a caller to refresh. The
	 *  call leaves the argument at its default: a caller holding a value keeps a removed pin as an orphan, as in the editor. */
	static void AddAmountWithCaller(UBlueprint& Blueprint)
	{
		ClearEventGraphs(Blueprint);
		AddOwnFunction(Blueprint, TEXT("DslAmount"), TEXT("Test"), { { TEXT("Amount"), IntType() } });
		WriteDoc(Blueprint, TEXT("(event `DslAmountCaller`\n  (`self.DslAmount`))\n"), GraphScope());
	}
}

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslRoundTripMembersTestScope
{

using namespace BlueprintDslTest;
using namespace UE::GraphDsl;

	// The Blueprint's event-graph text, or the error that stopped the read.
	static FString ReadEventGraph(FAutomationTestBase& Test, UBlueprint& Blueprint)
	{
		const TValueOrError<FGraphDslResult, FGraphDslError> Read = FGraphDslService::Get().Read(
			BlueprintDsl::FBlueprintDslDomain::Get(), Blueprint.GetPathName(), GraphScope(), /*bIncludePositions*/ false);
		if (Read.HasError())
		{
			Test.AddError(FString::Printf(TEXT("the read failed: %s"), *Read.GetError().FormatForModel()));
			return FString();
		}
		return Read.GetValue().Dsl;
	}

	static TArray<UK2Node_Event*> EventsOf(UBlueprint& Blueprint)
	{
		TArray<UK2Node_Event*> Events;
		for (UEdGraphNode* Node : PageNodes(Blueprint))
		{
			if (UK2Node_Event* Event = Cast<UK2Node_Event>(Node))
			{
				Events.Add(Event);
			}
		}
		return Events;
	}

	static int32 GhostNodeCount(UBlueprint& Blueprint)
	{
		return PageNodes(Blueprint).FilterByPredicate([](const UEdGraphNode* Node) { return Node->IsAutomaticallyPlacedGhostNode(); }).Num();
	}

	static int32 CallParentCount(UBlueprint& Blueprint)
	{
		return PageNodes(Blueprint).FilterByPredicate([](const UEdGraphNode* Node) { return Node->IsA<UK2Node_CallParentFunction>(); }).Num();
	}

	// A Blueprint whose parent implements Event, so its placeholder for Event calls the parent's.
	static UBlueprint* MakeChildWithGhostOverride(FTempBlueprints& Temp, FAutomationTestBase& Test, const TCHAR* Event = TEXT("ReceiveBeginPlay"))
	{
		UBlueprint* Parent = Temp.Make(TEXT("DslGhosts"), TEXT("Parent"));
		const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Parent, FString::Printf(TEXT("(event `self.%s`)\n"), Event), GraphScope());
		if (!Test.TestFalse(TEXT("the parent's BeginPlay is written"), Written.HasError()) || !Parent->GeneratedClass)
		{
			return nullptr;
		}
		UBlueprint* Child = Temp.MakeWithDefaultEvents(TEXT("DslGhosts"), TEXT("Child"), Parent->GeneratedClass);
		Test.TestTrue(TEXT("the child places a placeholder parent call"), CallParentCount(*Child) > 0);
		return Child;
	}

// Round trips for members, entries, parameters, delegates, components, input events, and macros.
BEGIN_DEFINE_SPEC(FBlueprintDslRoundTripMembersSpec, "GraphDsl.Blueprint.RoundTrip.Members", BlueprintDslTest::SpecFlags)
	FBlueprintFixtures Fixtures;
	// Blueprints the cases outside the round-trip table make for themselves.
	FTempBlueprints Temp;

	// Axis mappings a case added to the input settings; AfterEach removes them. Mapping names are unique, so the project's own mappings are never touched.
	TArray<FInputAxisKeyMapping> AddedAxisMappings;
	void AddAxisMapping(const FName AxisName)
	{
		const FInputAxisKeyMapping Mapping(AxisName, EKeys::MouseX);
		GetMutableDefault<UInputSettings>()->AddAxisMapping(Mapping, /*bForceRebuildKeymaps*/ false);
		AddedAxisMappings.Add(Mapping);
	}
	void RemoveAddedAxisMappings()
	{
		if (AddedAxisMappings.IsEmpty())
		{
			return;
		}
		for (const FInputAxisKeyMapping& Mapping : AddedAxisMappings)
		{
			GetMutableDefault<UInputSettings>()->RemoveAxisMapping(Mapping, /*bForceRebuildKeymaps*/ false);
		}
		AddedAxisMappings.Reset();
		// A palette refresh while the mapping existed would otherwise keep listing it.
		FBlueprintActionDatabase::Get().RefreshClassActions(UK2Node_InputAxisEvent::StaticClass());
	}
END_DEFINE_SPEC(FBlueprintDslRoundTripMembersSpec)

void FBlueprintDslRoundTripMembersSpec::Define()
{
	Describe(TEXT("Members"), [this]()
	{
		AfterEach([this]()
		{
			Fixtures.Release();
			Temp.Release();
			RemoveAddedAxisMappings();
		});

		FRoundTrip RoundTrip = MakeRoundTrip(Fixtures);

		const auto WholeGraph = [](UBlueprint& Blueprint) { ClearEventGraphs(Blueprint); };
		const auto WithDispatcher = [](UBlueprint& Blueprint) { AddOwnDispatcher(Blueprint, TEXT("DslOwnEvent")); };
		// The pre-existing entry nodes' identities, carried from a case's setup to its check.
		const TSharedRef<FGuid> PreexistingGuid = MakeShared<FGuid>();
		const TSharedRef<FGuid> PlainHandlerGuid = MakeShared<FGuid>();
		const auto WithDoubleIt = [](UBlueprint& Blueprint)
		{
			AddOwnFunction(Blueprint, TEXT("DslDoubleIt"), TEXT("Test"), { { TEXT("Value"), FloatType(), TEXT("5.0") } });
		};
		// An axis event names a mapping the input settings offer, so the case adds its own.
		const FString AxisName = FString::Printf(TEXT("DslMoveForward_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		const FString AxisEntry = TEXT("InputAxis|") + AxisName;
		// Parameter types spell as the pin type's display name.
		const FString DoubleItCanonical = TEXT(
			"(fn `DslDoubleIt`\n"
			"  (params (Value :type \"Float (double-precision)\" :default 5.0))\n"
			"  (`self.SetActorTickInterval` Value))\n");
		// The DELEGATES example of the dialect docs, which the case's check finds there verbatim.
		const FString DelegatesDocExample = TEXT(
			"(event `HandleDestroyed` :!signature `self.OnDestroyed`\n"
			"  (params (DestroyedActor :type \"Actor Object Reference\")))\n"
			"\n"
			"(event `self.ReceiveBeginPlay`\n"
			"  (add `self.OnDestroyed` (`|CreateDelegate` :!event `HandleDestroyed`)))\n");

		RoundTrip.RoundTripCases = {
			// Entries.
			{ TEXT("a print statement against the real palette"), TEXT(
				"(event `DslPrint`\n"
				"  (`KismetSystemLibrary.PrintString` \"hello\"))\n"), true, {}, {}, EntryScope(TEXT("DslPrint")) },

			{ TEXT("entries ordered by position and separated by blank lines"), TEXT(
				"(event `DslBar`)\n"
				"\n"
				"(event `DslFoo`)\n"), true, WholeGraph, {}, GraphScope() },

			/** A '|' is legal in an event's name and would read as an input family bare, so this
			 *  is the label shape that keeps the Custom| marker. */
			{ TEXT("a custom event whose name needs the marker"), TEXT(
				"(event `Custom|Dsl|Odd`\n"
				"  (`KismetSystemLibrary.PrintString` \"odd\"))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_CustomEvent* Event = SoleNode<UK2Node_CustomEvent>(Test, *Result.Asset);
					Test.TestTrue(TEXT("the event keeps its piped name"), Event && Event->CustomFunctionName == FName(TEXT("Dsl|Odd")));
				},
				EntryScope(TEXT("Custom|Dsl|Odd")) },

			// Parameters are declared by the graph; (params ...) describes them.
			{ TEXT("a spaced event parameter name delimited in its declaration"), TEXT(
				"(event `DslWeapon`\n"
				"  (params (NewWeapon :type \"Object Object Reference\") (`New Weapon` :type \"Object Object Reference\")))\n"), true,
				[](UBlueprint& Blueprint)
				{
					ClearEventGraphs(Blueprint);
					AddCustomEvent(Blueprint, TEXT("DslWeapon"), { { TEXT("NewWeapon"), ObjectType() }, { TEXT("New Weapon"), ObjectType() } });
				},
				{}, GraphScope() },

			// Functions.
			{ TEXT("an fn's parameter types and defaults"), DoubleItCanonical, true, WithDoubleIt, {}, TEXT("DslDoubleIt") },

			{ TEXT("a terse parameter declaration canonicalized to the live signature"), TEXT(
				"(fn `DslDoubleIt` (params (Value))\n"
				"  (`self.SetActorTickInterval` Value))\n"), true, WithDoubleIt,
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestTrue(TEXT("the terse declaration verifies clean"), Result.Warnings.IsEmpty());
				},
				TEXT("DslDoubleIt"), DoubleItCanonical },

			// A borrowed signature is not the entry's to edit, so its declaration only describes it.
			{ TEXT("a declaration disagreeing with an inherited signature, which wins with warnings"), TEXT(
				"(event `DslCueFancy` :!signature `self.SetOwner`\n"
				"  (params (NewOwner :type \"Integer\" :default 9.0))\n"
				"  (`KismetSystemLibrary.PrintString` \"fancy\"))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					const FString Joined = FString::Join(Result.Warnings, TEXT("\n"));
					Test.TestEqual(TEXT("two warnings"), Result.Warnings.Num(), 2);
					Test.TestTrue(FString::Printf(TEXT("type mismatch warned (got: %s)"), *Joined),
						Joined.Contains(TEXT("(event DslCueFancy) parameter \"NewOwner\" declares :type \"Integer\" but the entry has Actor Object Reference"), ESearchCase::CaseSensitive));
					Test.TestTrue(TEXT("default mismatch warned"),
						Joined.Contains(TEXT("declares :default 9.0 but the entry's default is null"), ESearchCase::CaseSensitive));
					Test.TestTrue(TEXT("the warning names where the signature comes from"),
						Joined.Contains(TEXT("inherited from `self.SetOwner`"), ESearchCase::CaseSensitive));
				},
				EntryScope(TEXT("DslCueFancy")), TEXT(
				"(event `DslCueFancy` :!signature `self.SetOwner`\n"
				"  (params (NewOwner :type \"Actor Object Reference\"))\n"
				"  (`KismetSystemLibrary.PrintString` \"fancy\"))\n") },

			{ TEXT("a numerically equal :default across the Int/Float kinds"), TEXT(
				"(fn `DslDoubleIt` (params (Value :type \"Float (double-precision)\" :default 5))\n"
				"  (`self.SetActorTickInterval` Value))\n"), true, WithDoubleIt,
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestTrue(TEXT("no spelling warning"), Result.Warnings.IsEmpty());
				},
				TEXT("DslDoubleIt"), DoubleItCanonical },

			{ TEXT("a stray declaration token warned about instead of ignored"), TEXT(
				"(fn `DslDoubleIt` (params (Value float))\n"
				"  (`self.SetActorTickInterval` Value))\n"), true, WithDoubleIt,
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestEqual(TEXT("one warning"), Result.Warnings.Num(), 1);
					Test.TestTrue(TEXT("names the stray token"),
						Result.Warnings.Num() == 1 && Result.Warnings[0].Contains(TEXT("stray token float"), ESearchCase::CaseSensitive));
				},
				TEXT("DslDoubleIt"), DoubleItCanonical },

			{ TEXT("an empty (params) canonicalized away"), TEXT(
				"(event `DslNoParams` (params)\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestTrue(TEXT("no warnings"), Result.Warnings.IsEmpty());
				},
				EntryScope(TEXT("DslNoParams")), TEXT(
				"(event `DslNoParams`\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n") },

			// A default that equals the type's zero is omitted from the declaration.
			{ TEXT("parameter defaults through the zero-omission rule"), TEXT(
				"(fn `DslScale`\n"
				"  (params (Factor :type \"Float (double-precision)\" :default 5.0) (Count :type Integer) (Enabled :type Boolean :default true) (Target :type \"Object Object Reference\") (Label :type String :default \"hi\")))\n"), true,
				[](UBlueprint& Blueprint)
				{
					AddOwnFunction(Blueprint, TEXT("DslScale"), TEXT("Test"), {
						{ TEXT("Factor"), FloatType(), TEXT("5.0") },
						{ TEXT("Count"), IntType(), TEXT("0") },
						{ TEXT("Enabled"), BoolType(), TEXT("true") },
						{ TEXT("Target"), ObjectType() },
						{ TEXT("Label"), StringType(), TEXT("hi") } });
				},
				{}, TEXT("DslScale") },

			{ TEXT("multi-value returns"), TEXT(
				"(fn `DslPair`\n"
				"  (returns (A :type Integer) (B :type Integer))\n"
				"  (return 1 2))\n"), true,
				[](UBlueprint& Blueprint)
				{
					AddOwnFunction(Blueprint, TEXT("DslPair"), TEXT("Test"), {}, { { TEXT("A"), IntType() }, { TEXT("B"), IntType() } });
				},
				{}, TEXT("DslPair") },

			// Signatures declared from text: the sections a function declares itself are the exact set.
			{ TEXT("a param declared in text"), TEXT(
				"(fn `DslDeclare`\n"
				"  (params (Amount :type Integer :default 2)))\n"), true,
				[](UBlueprint& Blueprint) { AddOwnFunction(Blueprint, TEXT("DslDeclare"), TEXT("Test")); },
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					const UK2Node_FunctionEntry* Entry = FunctionEntryOf(*Result.Asset, TEXT("DslDeclare"));
					const UEdGraphPin* Param = Entry ? Entry->FindPin(FName(TEXT("Amount")), EGPD_Output) : nullptr;
					Test.TestTrue(TEXT("the entry has an Integer Amount"), Param && Param->PinType.PinCategory == UEdGraphSchema_K2::PC_Int);
					Test.TestTrue(TEXT("its default is 2"), Param && Param->DefaultValue == TEXT("2"));
				},
				TEXT("DslDeclare") },

			{ TEXT("a param retyped in text refreshes callers"), TEXT(
				"(fn `DslAmount`\n"
				"  (params (Amount :type \"Float (double-precision)\")))\n"), true, AddAmountWithCaller,
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					const UK2Node_FunctionEntry* Entry = FunctionEntryOf(*Result.Asset, TEXT("DslAmount"));
					const UEdGraphPin* Param = Entry ? Entry->FindPin(FName(TEXT("Amount")), EGPD_Output) : nullptr;
					Test.TestTrue(TEXT("the entry's pin is a float"), Param && Param->PinType.PinCategory == UEdGraphSchema_K2::PC_Real);
					const UK2Node_CallFunction* Call = CallTo(*Result.Asset, TEXT("DslAmount"));
					const UEdGraphPin* Argument = Call ? Call->FindPin(FName(TEXT("Amount")), EGPD_Input) : nullptr;
					Test.TestTrue(TEXT("the caller's pin is a float"), Argument && Argument->PinType.PinCategory == UEdGraphSchema_K2::PC_Real);
				},
				TEXT("DslAmount") },

			// An empty section is present, so it removes every parameter; the read omits an empty one.
			{ TEXT("a param removed in text refreshes callers"), TEXT(
				"(fn `DslAmount` (params))\n"), true, AddAmountWithCaller,
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					const UK2Node_FunctionEntry* Entry = FunctionEntryOf(*Result.Asset, TEXT("DslAmount"));
					Test.TestTrue(TEXT("the entry lost the pin"), Entry && !Entry->FindPin(FName(TEXT("Amount")), EGPD_Output));
					const UK2Node_CallFunction* Call = CallTo(*Result.Asset, TEXT("DslAmount"));
					Test.TestTrue(TEXT("the caller lost the pin"), Call && !Call->FindPin(FName(TEXT("Amount")), EGPD_Input));
				},
				TEXT("DslAmount"), TEXT("(fn `DslAmount`)\n") },

			// Text written before sections existed never deletes what it does not mention.
			{ TEXT("absent sections leaving the signature alone"), TEXT(
				"(fn `DslKeep`\n"
				"  (return 5))\n"), true,
				[](UBlueprint& Blueprint)
				{
					AddOwnFunction(Blueprint, TEXT("DslKeep"), TEXT("Test"), { { TEXT("Amount"), IntType() } }, { { TEXT("Total"), IntType() } });
					AddLocal(Blueprint, TEXT("DslKeep"), TEXT("Count"), IntType());
				},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					const UK2Node_FunctionEntry* Entry = FunctionEntryOf(*Result.Asset, TEXT("DslKeep"));
					Test.TestTrue(TEXT("the parameter remains"), Entry && Entry->FindPin(FName(TEXT("Amount")), EGPD_Output));
					const TArray<UK2Node_FunctionResult*> Results = ResultNodesOf(*Result.Asset, TEXT("DslKeep"));
					Test.TestTrue(TEXT("the output remains"), !Results.IsEmpty() && Results[0]->FindPin(FName(TEXT("Total")), EGPD_Input));
					Test.TestNotNull(TEXT("the local remains"), LocalOf(*Result.Asset, TEXT("DslKeep"), TEXT("Count")));
				},
				TEXT("DslKeep"), TEXT(
				"(fn `DslKeep`\n"
				"  (params (Amount :type Integer))\n"
				"  (returns (Total :type Integer))\n"
				"  (locals (Count :type Integer))\n"
				"  (return 5))\n") },

			{ TEXT("an output declared in text"), TEXT(
				"(fn `DslTotal`\n"
				"  (returns (Total :type Integer))\n"
				"  (return 5))\n"), true,
				[](UBlueprint& Blueprint) { AddOwnFunction(Blueprint, TEXT("DslTotal"), TEXT("Test")); },
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					const TArray<UK2Node_FunctionResult*> Results = ResultNodesOf(*Result.Asset, TEXT("DslTotal"));
					if (!Test.TestEqual(TEXT("one result node"), Results.Num(), 1))
					{
						return;
					}
					const UEdGraphPin* Total = Results[0]->FindPin(FName(TEXT("Total")), EGPD_Input);
					Test.TestTrue(TEXT("its Total output returns 5"), Total && Total->PinType.PinCategory == UEdGraphSchema_K2::PC_Int && Total->DefaultValue == TEXT("5"));
				},
				TEXT("DslTotal") },

			{ TEXT("a first output declared by a write scoped to the function's entry"), TEXT(
				"(fn `DslFirstOut`\n"
				"  (returns (Total :type Integer))\n"
				"  (return 5))\n"), true,
				[](UBlueprint& Blueprint) { AddOwnFunction(Blueprint, TEXT("DslFirstOut"), TEXT("Test")); },
				[](FAutomationTestBase& Test, const FCaseResult& Result) { ExpectOneReachedResult(Test, *Result.Asset); },
				TEXT("DslFirstOut/DslFirstOut") },

			{ TEXT("a first output declared by a scoped write onto a result node without outputs"), TEXT(
				"(fn `DslFirstOut`\n"
				"  (returns (Total :type Integer))\n"
				"  (return 5))\n"), true, AddResultWithoutOutputs,
				[](FAutomationTestBase& Test, const FCaseResult& Result) { ExpectOneReachedResult(Test, *Result.Asset); },
				TEXT("DslFirstOut/DslFirstOut") },

			// Outputs belong to the function, so a result node the body never reaches still keeps them.
			{ TEXT("an output on an unreached result node, declared"), TEXT(
				"(fn `DslUnreached`\n"
				"  (returns (Total :type Integer))\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), true, AddUnreachedOutput,
				[](FAutomationTestBase& Test, const FCaseResult& Result) { ExpectOutputKept(Test, *Result.Asset); },
				TEXT("DslUnreached") },

			{ TEXT("an output on an unreached result node, with the section absent"), TEXT(
				"(fn `DslUnreached`\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), true, AddUnreachedOutput,
				[](FAutomationTestBase& Test, const FCaseResult& Result) { ExpectOutputKept(Test, *Result.Asset); },
				TEXT("DslUnreached"), TEXT(
				"(fn `DslUnreached`\n"
				"  (returns (Total :type Integer))\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n") },

			// A type the type words cannot spell prints no :type, so the read still writes back; older text that spelled it still writes.
			{ TEXT("a Self-typed event parameter whose type has no spelling"), TEXT(
				"(event `DslSelfParam`\n"
				"  (params (Target :type \"Self Object Reference\"))\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), true,
				[](UBlueprint& Blueprint)
				{
					ClearEventGraphs(Blueprint);
					AddCustomEvent(Blueprint, TEXT("DslSelfParam"), { { TEXT("Target"), PinType(UEdGraphSchema_K2::PC_Object, nullptr, UEdGraphSchema_K2::PSC_Self) } });
				},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestTrue(TEXT("no warnings"), Result.Warnings.IsEmpty());
					const UEdGraphNode* Event = EventOf(*Result.Asset, TEXT("DslSelfParam"));
					const UEdGraphPin* Target = Event ? Event->FindPin(FName(TEXT("Target")), EGPD_Output) : nullptr;
					Test.TestTrue(TEXT("Target is still a Self reference"), Target && Target->PinType.PinSubCategory == UEdGraphSchema_K2::PSC_Self);
				},
				EntryScope(TEXT("DslSelfParam")), TEXT(
				"(event `DslSelfParam`\n"
				"  (params (Target))\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n") },

			{ TEXT("a delegate function parameter whose type has no spelling"), TEXT(
				"(fn `DslDelegateParam`\n"
				"  (params (Callback)))\n"), true,
				[](UBlueprint& Blueprint)
				{
					// A timer callback, as a function that sets a timer takes one; the type word has no spelling for its signature.
					FEdGraphPinType Callback = PinType(UEdGraphSchema_K2::PC_Delegate);
					FMemberReference::FillSimpleMemberReference<UFunction>(
						FindObject<UFunction>(nullptr, TEXT("/Script/Engine.TimerDynamicDelegate__DelegateSignature")), Callback.PinSubCategoryMemberReference);
					AddOwnFunction(Blueprint, TEXT("DslDelegateParam"), TEXT("Test"), { { TEXT("Callback"), Callback } });
				},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestTrue(TEXT("no warnings"), Result.Warnings.IsEmpty());
					const UK2Node_FunctionEntry* Entry = FunctionEntryOf(*Result.Asset, TEXT("DslDelegateParam"));
					Test.TestTrue(TEXT("Callback is still a delegate"), Entry && Entry->UserDefinedPins.Num() == 1
						&& Entry->UserDefinedPins[0]->PinType.PinCategory == UEdGraphSchema_K2::PC_Delegate);
				},
				TEXT("DslDelegateParam") },

			{ TEXT("an array-of-soft-object local with no class"), TEXT(
				"(fn `DslSoftLocal`\n"
				"  (locals (Assets)))\n"), true,
				[](UBlueprint& Blueprint)
				{
					AddOwnFunction(Blueprint, TEXT("DslSoftLocal"), TEXT("Test"));
					FEdGraphPinType Soft = PinType(UEdGraphSchema_K2::PC_SoftObject);
					Soft.ContainerType = EPinContainerType::Array;
					AddLocal(Blueprint, TEXT("DslSoftLocal"), TEXT("Assets"), Soft);
				},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestTrue(TEXT("no warnings"), Result.Warnings.IsEmpty());
					const FBPVariableDescription* Assets = LocalOf(*Result.Asset, TEXT("DslSoftLocal"), TEXT("Assets"));
					Test.TestTrue(TEXT("Assets is still an array of soft objects"), Assets
						&& Assets->VarType.PinCategory == UEdGraphSchema_K2::PC_SoftObject && Assets->VarType.IsArray());
				},
				TEXT("DslSoftLocal") },

			{ TEXT("an output removed in text"), TEXT(
				"(fn `DslPair`\n"
				"  (returns (A :type Integer))\n"
				"  (return 1))\n"), true,
				[](UBlueprint& Blueprint)
				{
					AddOwnFunction(Blueprint, TEXT("DslPair"), TEXT("Test"), {}, { { TEXT("A"), IntType() }, { TEXT("B"), IntType() } });
				},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					const TArray<UK2Node_FunctionResult*> Results = ResultNodesOf(*Result.Asset, TEXT("DslPair"));
					Test.TestFalse(TEXT("a result node remains"), Results.IsEmpty());
					for (const UK2Node_FunctionResult* Node : Results)
					{
						Test.TestNull(TEXT("no result node has B"), Node->FindPin(FName(TEXT("B")), EGPD_Input));
						Test.TestFalse(TEXT("no result node keeps B in its signature"), Node->UserDefinedPinExists(FName(TEXT("B"))));
					}
				},
				TEXT("DslPair") },

			// The skeleton sees a local the write declares before the body resolves local.Count.
			{ TEXT("a local declared and used in one write"), TEXT(
				"(fn `DslCount`\n"
				"  (locals (Count :type Integer :default 0))\n"
				"  (set `local.Count` 1))\n"), true,
				[](UBlueprint& Blueprint) { AddOwnFunction(Blueprint, TEXT("DslCount"), TEXT("Test")); },
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					const FBPVariableDescription* Count = LocalOf(*Result.Asset, TEXT("DslCount"), TEXT("Count"));
					Test.TestTrue(TEXT("an Integer local Count defaulting to 0"),
						Count && Count->VarType.PinCategory == UEdGraphSchema_K2::PC_Int && Count->DefaultValue == TEXT("0"));
				},
				TEXT("DslCount") },

			{ TEXT("a local retyped and a local removed"), TEXT(
				"(fn `DslLocalEdit`\n"
				"  (locals (Keep :type Integer) (Change :type String)))\n"), true,
				[](UBlueprint& Blueprint)
				{
					AddOwnFunction(Blueprint, TEXT("DslLocalEdit"), TEXT("Test"));
					AddLocal(Blueprint, TEXT("DslLocalEdit"), TEXT("Keep"), IntType());
					AddLocal(Blueprint, TEXT("DslLocalEdit"), TEXT("Drop"), StringType());
					AddLocal(Blueprint, TEXT("DslLocalEdit"), TEXT("Change"), IntType());
				},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestNull(TEXT("Drop is gone"), LocalOf(*Result.Asset, TEXT("DslLocalEdit"), TEXT("Drop")));
					const FBPVariableDescription* Change = LocalOf(*Result.Asset, TEXT("DslLocalEdit"), TEXT("Change"));
					Test.TestTrue(TEXT("Change is a String"), Change && Change->VarType.PinCategory == UEdGraphSchema_K2::PC_String);
				},
				TEXT("DslLocalEdit") },

			{ TEXT("a custom event created with params"), TEXT(
				"(event `DslNewEvent`\n"
				"  (params (Amount :type Integer))\n"
				"  (`KismetSystemLibrary.PrintString` \"new\"))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					const UEdGraphNode* Event = EventOf(*Result.Asset, TEXT("DslNewEvent"));
					const UEdGraphPin* Amount = Event ? Event->FindPin(FName(TEXT("Amount")), EGPD_Output) : nullptr;
					Test.TestTrue(TEXT("the created event has an Integer Amount"), Amount && Amount->PinType.PinCategory == UEdGraphSchema_K2::PC_Int);
				},
				EntryScope(TEXT("DslNewEvent")) },

			// An override's parameters come from the function it overrides; its read text writes back as it is.
			{ TEXT("an inherited signature's read text written back"), TEXT(
				"(event `self.ReceiveTick`\n"
				"  (params (DeltaSeconds :type \"Float (single-precision)\"))\n"
				"  (`KismetSystemLibrary.PrintString` \"tick\"))\n"), true,
				[](UBlueprint& Blueprint) { ClearEventGraphs(Blueprint); },
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestTrue(TEXT("no warnings"), Result.Warnings.IsEmpty());
				},
				EntryScope(TEXT("self.ReceiveTick")) },

			// A self reference resolves the categorized function on the skeleton, not the palette.
			{ TEXT("a self call spelled as a reference, category notwithstanding"), TEXT(
				"(event `DslSelfCall`\n"
				"  (`self.DslOwnFn`))\n"), true,
				[](UBlueprint& Blueprint) { AddOwnFunction(Blueprint, TEXT("DslOwnFn"), TEXT("Shared")); },
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_CallFunction* Call = SoleNode<UK2Node_CallFunction>(Test, *Result.Asset);
					Test.TestTrue(TEXT("the spawned call is self-context and targets the own function"),
						Call && Call->FunctionReference.IsSelfContext() && Call->FunctionReference.GetMemberName() == FName(TEXT("DslOwnFn")));
				},
				EntryScope(TEXT("DslSelfCall")) },

			// Dispatchers and delegates.
			{ TEXT("a self dispatcher call spelled as a reference"), TEXT(
				"(event `DslSelfDispatch`\n"
				"  (`self.DslOwnEvent`))\n"), true, WithDispatcher,
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_CallDelegate* Call = SoleNode<UK2Node_CallDelegate>(Test, *Result.Asset);
					Test.TestTrue(TEXT("the delegate call is built as the editor builds it and targets the own dispatcher"),
						Call && !Call->DelegateReference.IsSelfContext() && Call->DelegateReference.GetMemberName() == FName(TEXT("DslOwnEvent")));
				},
				EntryScope(TEXT("DslSelfDispatch")) },

			/** The add and remove verbs bind and unbind a same-graph handler over one reference. The
			 *  delegate wire makes the handler entry and the verbs' entry share nodes, so the case
			 *  reads the whole graph instead of one scoped entry. */
			{ TEXT("a handler added and removed with the delegate verbs"), TEXT(
				"(event `DslHandler`)\n"
				"\n"
				"(event `DslAddRemove`\n"
				"  (add `self.DslOwnEvent` (delegate `DslHandler`))\n"
				"  (remove `self.DslOwnEvent` (delegate `DslHandler`)))\n"), true,
				[](UBlueprint& Blueprint) { ClearEventGraphs(Blueprint); AddOwnDispatcher(Blueprint, TEXT("DslOwnEvent")); },
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_AddDelegate* Add = nullptr;
					UK2Node_RemoveDelegate* Remove = SoleNode<UK2Node_RemoveDelegate>(Test, *Result.Asset);
					for (UEdGraphNode* Node : PageNodes(*Result.Asset))
					{
						if (Node && Node->GetClass() == UK2Node_AddDelegate::StaticClass())
						{
							Add = Cast<UK2Node_AddDelegate>(Node);
						}
					}
					if (!Test.TestNotNull(TEXT("exactly one plain AddDelegate on the page"), Add) || !Remove)
					{
						return;
					}
					check(Add);
					Test.TestTrue(TEXT("the add targets the own dispatcher"),
						!Add->DelegateReference.IsSelfContext() && Add->DelegateReference.GetMemberName() == FName(TEXT("DslOwnEvent")));
					Test.TestTrue(TEXT("the remove targets the own dispatcher"),
						!Remove->DelegateReference.IsSelfContext() && Remove->DelegateReference.GetMemberName() == FName(TEXT("DslOwnEvent")));
				},
				GraphScope() },

			// The clear verb asks for the delegate node kind the plain reference cannot.
			{ TEXT("a dispatcher cleared with the clear verb"), TEXT(
				"(event `DslDispatchClear`\n"
				"  (clear `self.DslOwnEvent`))\n"), true, WithDispatcher,
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_ClearDelegate* Clear = SoleNode<UK2Node_ClearDelegate>(Test, *Result.Asset);
					Test.TestTrue(TEXT("the clear targets the own dispatcher"),
						Clear && !Clear->DelegateReference.IsSelfContext() && Clear->DelegateReference.GetMemberName() == FName(TEXT("DslOwnEvent")));
				},
				EntryScope(TEXT("DslDispatchClear")) },

			/** A Create Event node wraps the entry named by :!event. The wrap is by function name,
			 *  not by wire, so the whole page reads together and the label spells from the entry. */
			{ TEXT("a created delegate bound through the create-delegate token"), TEXT(
				"(event `DslWrapped`)\n"
				"\n"
				"(event `DslCreateBind`\n"
				"  (add `self.DslOwnEvent` (`|CreateDelegate` :!event `DslWrapped`)))\n"), true,
				[](UBlueprint& Blueprint) { ClearEventGraphs(Blueprint); AddOwnDispatcher(Blueprint, TEXT("DslOwnEvent")); },
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_CreateDelegate* Created = SoleNode<UK2Node_CreateDelegate>(Test, *Result.Asset);
					Test.TestTrue(TEXT("the node wraps the handler function"), Created && Created->GetFunctionName() == FName(TEXT("DslWrapped")));
				},
				GraphScope() },

			// A spaced event name reaches :!event delimited.
			{ TEXT("a created delegate over a spaced event name"), TEXT(
				"(event `On Foo`)\n"
				"\n"
				"(event `DslCreateSpaced`\n"
				"  (add `self.DslOwnEvent` (`|CreateDelegate` :!event `On Foo`)))\n"), true,
				[](UBlueprint& Blueprint) { ClearEventGraphs(Blueprint); AddOwnDispatcher(Blueprint, TEXT("DslOwnEvent")); },
				{}, GraphScope() },

			// An inherited engine dispatcher bound to a handler that borrows its signature.
			{ TEXT("the docs' delegates example"), DelegatesDocExample, true, WholeGraph,
				[DelegatesDocExample](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					TArray<FString> Lines;
					DelegatesDocExample.ParseIntoArray(Lines, TEXT("\n"), /*InCullEmpty*/ false);
					for (FString& Line : Lines)
					{
						Line = Line.IsEmpty() ? Line : TEXT("    ") + Line;
					}
					Test.TestTrue(TEXT("the docs carry the example as written"),
						BlueprintDsl::UsageDocs().Contains(FString::Join(Lines, TEXT("\n")), ESearchCase::CaseSensitive));
					UK2Node_CreateDelegate* Created = SoleNode<UK2Node_CreateDelegate>(Test, *Result.Asset);
					UK2Node_AddDelegate* Add = SoleNode<UK2Node_AddDelegate>(Test, *Result.Asset);
					Test.TestTrue(TEXT("the node wraps the handler"), Created && Created->GetFunctionName() == FName(TEXT("HandleDestroyed")));
					Test.TestTrue(TEXT("the add targets the inherited dispatcher"), Add && Add->DelegateReference.GetMemberName() == FName(TEXT("OnDestroyed")));
				},
				GraphScope() },

			/** A bound event names its own component property and the delegate on that component's
			 *  class; the two-dot reference restores the binding. The terse declaration reads back
			 *  with the delegate's parameter types. */
			{ TEXT("a component bound event spelled as a member chain"), TEXT(
				"(event `self.DslMeshComp.OnComponentHit` (params (HitComponent) (OtherActor) (OtherComp) (NormalImpulse) (Hit))\n"
				"  (`self.K2_SetActorLocation` NormalImpulse))\n"), true,
				[](UBlueprint& Blueprint) { AddMeshComponent(Blueprint, TEXT("DslMeshComp")); },
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_ComponentBoundEvent* Bound = SoleNode<UK2Node_ComponentBoundEvent>(Test, *Result.Asset);
					if (!Bound)
					{
						return;
					}
					Test.TestEqual(TEXT("the node binds the component property"), Bound->ComponentPropertyName, FName(TEXT("DslMeshComp")));
					Test.TestEqual(TEXT("the node binds the hit delegate"), Bound->DelegatePropertyName, FName(TEXT("OnComponentHit")));
					Test.TestNotNull(TEXT("the binding resolves live"), Bound->GetTargetDelegateProperty());
				},
				EntryScope(TEXT("self.DslMeshComp.OnComponentHit")), TEXT(
				"(event `self.DslMeshComp.OnComponentHit`\n"
				"  (params (HitComponent :type \"PrimitiveComponent Object Reference\") (OtherActor :type \"Actor Object Reference\") (OtherComp :type \"PrimitiveComponent Object Reference\") (NormalImpulse :type \"Vector Structure\") (Hit :type \"HitResult Structure (by ref)\"))\n"
				"  (`self.K2_SetActorLocation` NormalImpulse))\n") },

			// Handler labels remain distinct while :!signature shares their parameter source.
			{ TEXT("two handler events borrowing one function's signature"), TEXT(
				"(event `DslCueAlpha` :!signature `self.ForceNetUpdate`\n"
				"  (`KismetSystemLibrary.PrintString` \"alpha\"))\n"
				"\n"
				"(event `DslCueBeta` :!signature `self.ForceNetUpdate`\n"
				"  (`KismetSystemLibrary.PrintString` \"beta\"))\n"), true, WholeGraph,
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					TMap<FName, UK2Node_Event*> Handlers;
					for (UEdGraphNode* Node : PageNodes(*Result.Asset))
					{
						UK2Node_Event* Event = Cast<UK2Node_Event>(Node);
						if (Event && !Event->CustomFunctionName.IsNone())
						{
							Handlers.Add(Event->CustomFunctionName, Event);
						}
					}
					for (const TCHAR* Label : { TEXT("DslCueAlpha"), TEXT("DslCueBeta") })
					{
						UK2Node_Event** Found = Handlers.Find(FName(Label));
						if (!Test.TestTrue(FString::Printf(TEXT("the handler %s exists"), Label), Found != nullptr))
						{
							continue;
						}
						check(Found);
						Test.TestFalse(FString::Printf(TEXT("%s overrides nothing"), Label), (*Found)->bOverrideFunction != 0);
						const UFunction* Signature = (*Found)->FindEventSignatureFunction();
						Test.TestTrue(FString::Printf(TEXT("%s borrows the named function"), Label),
							Signature && Signature->GetFName() == FName(TEXT("ForceNetUpdate")));
					}
				},
				GraphScope() },

			// A borrowed signature with a parameter: the pin and its (params ...) section round-trip.
			{ TEXT("a handler borrowing a parameterized signature"), TEXT(
				"(event `DslCueFancy` :!signature `self.SetOwner`\n"
				"  (params (NewOwner :type \"Actor Object Reference\"))\n"
				"  (`KismetSystemLibrary.PrintString` \"fancy\"))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					for (UEdGraphNode* Node : PageNodes(*Result.Asset))
					{
						UK2Node_Event* Event = Cast<UK2Node_Event>(Node);
						if (Event && Event->CustomFunctionName == FName(TEXT("DslCueFancy")))
						{
							const UFunction* Signature = Event->FindEventSignatureFunction();
							Test.TestTrue(TEXT("the handler borrows SetOwner"), Signature && Signature->GetFName() == FName(TEXT("SetOwner")));
							Test.TestNotNull(TEXT("the borrowed parameter appears as an event pin"), Event->FindPin(FName(TEXT("NewOwner")), EGPD_Output));
							return;
						}
					}
					Test.AddError(TEXT("no handler node found"));
				},
				EntryScope(TEXT("DslCueFancy")) },

			// Input events.
			/** An input key entry owns one section per exec pin and spells its flags as keyword
			 *  arguments; unmentioned flags keep their defaults. */
			{ TEXT("an input key event with sections and a flag"), TEXT(
				"(event `Key|F5` :consume false\n"
				"  (params (Key :type \"Key Structure\"))\n"
				"  (:`Pressed`\n"
				"    (`KismetSystemLibrary.PrintString` \"down\"))\n"
				"  (:`Released`\n"
				"    (`KismetSystemLibrary.PrintString` \"up\")))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_InputKey* KeyNode = SoleNode<UK2Node_InputKey>(Test, *Result.Asset);
					if (!KeyNode)
					{
						return;
					}
					Test.TestEqual(TEXT("the node binds the key"), KeyNode->InputKey.GetFName(), FName(TEXT("F5")));
					Test.TestFalse(TEXT("the consume flag applied"), (bool)KeyNode->bConsumeInput);
					Test.TestTrue(TEXT("unmentioned flags keep their defaults"), (bool)KeyNode->bOverrideParentBinding);
				},
				EntryScope(TEXT("Key|F5")) },

			// A pure value both sections read hoists ahead of them; the write accepts that order.
			{ TEXT("a hoisted pure bind preceding input sections"), TEXT(
				"(event `Key|LeftShift`\n"
				"  (params (Key :type \"Key Structure\"))\n"
				"  (bind _returnvalue (`KismetSystemLibrary.GetDisplayName` self))\n"
				"  (:`Pressed`\n"
				"    (`KismetSystemLibrary.PrintString` _returnvalue))\n"
				"  (:`Released`\n"
				"    (`KismetSystemLibrary.PrintString` _returnvalue)))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestEqual(TEXT("one shared pure node serves both sections"), CountCallsTo(*Result.Asset, TEXT("GetDisplayName")), 1);
				},
				EntryScope(TEXT("Key|LeftShift")) },

			// Sections that converge continue as trailing statements joined from every dangling end.
			{ TEXT("input sections converging on a shared statement"), TEXT(
				"(event `Key|SpaceBar`\n"
				"  (params (Key :type \"Key Structure\"))\n"
				"  (:`Pressed`\n"
				"    (`KismetSystemLibrary.PrintString` \"down\"))\n"
				"  (:`Released`\n"
				"    (`KismetSystemLibrary.PrintString` \"up\"))\n"
				"  (`KismetSystemLibrary.PrintString` \"either\"))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestEqual(TEXT("three print statements exist"), CountCallsTo(*Result.Asset, TEXT("PrintString")), 3);
				},
				EntryScope(TEXT("Key|SpaceBar")) },

			// An axis input has one exec output and therefore uses a plain entry body.
			{ TEXT("a legacy input axis event"), FString::Printf(TEXT(
				"(event `%s`\n"
				"  (params (AxisValue :type \"Float (single-precision)\"))\n"
				"  (`self.SetActorTickInterval` AxisValue))\n"), *AxisEntry), true,
				[this, AxisName](UBlueprint&) { AddAxisMapping(FName(*AxisName)); },
				[AxisName](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_InputAxisEvent* AxisNode = SoleNode<UK2Node_InputAxisEvent>(Test, *Result.Asset);
					Test.TestTrue(TEXT("the node binds the axis name"), AxisNode && AxisNode->InputAxisName == FName(*AxisName));
				},
				EntryScope(*AxisEntry) },

			// Interfaces, macros, tasks.
			// A message permits a target that does not implement the interface statically.
			{ TEXT("an interface message spelled as a verb over the reference"), TEXT(
				"(event `DslMessage`\n"
				"  (message `CameraLensEffectInterface.GetPrimaryParticleComponent` self))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_Message* Message = SoleNode<UK2Node_Message>(Test, *Result.Asset);
					Test.TestTrue(TEXT("the message targets the interface function"),
						Message && Message->FunctionReference.GetMemberName() == FName(TEXT("GetPrimaryParticleComponent")));
				},
				EntryScope(TEXT("DslMessage")) },

			// A standard macro is a graph of the engine's macro library, spelled as its reference.
			{ TEXT("a standard macro spelled as its library reference"), TEXT(
				"(event `DslMacro`\n"
				"  (`/Engine/EditorBlueprintResources/StandardMacros.Gate` true))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_MacroInstance* Macro = SoleNode<UK2Node_MacroInstance>(Test, *Result.Asset);
					const UEdGraph* MacroGraph = Macro ? Macro->GetMacroGraph() : nullptr;
					Test.TestTrue(TEXT("the instance wraps the library's Gate graph"), MacroGraph && MacroGraph->GetFName() == FName(TEXT("Gate")));
				},
				EntryScope(TEXT("DslMacro")) },

			/** An async task node's identity is its factory function; the reference recreates the
			 *  registered task node, not a plain call to the BlueprintInternalUseOnly factory. */
			{ TEXT("an async task spelled as its factory reference"), TEXT(
				"(event `DslAsync`\n"
				"  (`AsyncTaskDownloadImage.DownloadImage` \"http://x\"))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_BaseAsyncTask* Task = SoleNode<UK2Node_BaseAsyncTask>(Test, *Result.Asset);
					const UFunction* Factory = Task ? Task->GetFactoryFunction() : nullptr;
					Test.TestTrue(TEXT("the node wraps the factory"), Factory && Factory->GetFName() == FName(TEXT("DownloadImage")));
				},
				EntryScope(TEXT("DslAsync")) },

			// Function-local variables spell local.Name: reads are references, writes the set verb.
			{ TEXT("function-local variables spelled as local references"), TEXT(
				"(fn WithLocals\n"
				"  (set local.Counter \"x\")\n"
				"  (set `local.My Spaced` (local.Counter))\n"
				"  (KismetSystemLibrary.PrintString (`local.My Spaced`)))\n"), true,
				[](UBlueprint& Blueprint)
				{
					AddOwnFunction(Blueprint, TEXT("WithLocals"), TEXT("Test"));
					UEdGraph* Graph = FindFunctionGraph(Blueprint, TEXT("WithLocals"));
					FBlueprintEditorUtils::AddLocalVariable(&Blueprint, Graph, FName(TEXT("Counter")), StringType());
					FBlueprintEditorUtils::AddLocalVariable(&Blueprint, Graph, FName(TEXT("My Spaced")), StringType());
				},
				{}, TEXT("WithLocals"), TEXT(
				"(fn `WithLocals`\n"
				"  (locals (Counter :type String) (`My Spaced` :type String))\n"
				"  (set `local.Counter` \"x\")\n"
				"  (set `local.My Spaced` (`local.Counter`))\n"
				"  (`KismetSystemLibrary.PrintString` (`local.My Spaced`)))\n") },

			// Documents upsert: entries they omit stay, with a warning naming each one.
			{ TEXT("an omitted entry kept and warned about"), TEXT(
				"(event `Second`\n"
				"  (`KismetSystemLibrary.PrintString` \"second\"))\n"), true,
				[](UBlueprint& Blueprint) { ClearEventGraphs(Blueprint); WriteDoc(Blueprint, TEXT("(event DoThing\n\t(KismetSystemLibrary.PrintString \"hello\"))\n"), GraphScope()); },
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestTrue(TEXT("kept warning"), Result.Warnings.ContainsByPredicate([](const FString& Warning)
					{
						return Warning.Contains(TEXT("DoThing")) && Warning.Contains(TEXT("kept"));
					}));
				},
				// Entries read in vertical order; the layout places the written entry above the kept one.
				GraphScope(), TEXT(
				"(event `Second`\n"
				"  (`KismetSystemLibrary.PrintString` \"second\"))\n"
				"\n"
				"(event `DoThing`\n"
				"  (`KismetSystemLibrary.PrintString` \"hello\"))\n") },

			{ TEXT("entries of graphs the document never routes to warned about too"), TEXT(
				"(event `DoThing`\n"
				"  (`KismetSystemLibrary.PrintString` \"hello\"))\n"), true,
				[](UBlueprint& Blueprint) { ClearEventGraphs(Blueprint); AddOwnFunction(Blueprint, TEXT("Orphaned"), TEXT("Test")); },
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestTrue(TEXT("kept warning"), Result.Warnings.ContainsByPredicate([](const FString& Warning)
					{
						return Warning.Contains(TEXT("Orphaned")) && Warning.Contains(TEXT("kept"));
					}));
				},
				// Function graphs sort by internal name, and the construction script's is UserConstructionScript.
				FString(), TEXT(
				"(event `DoThing`\n"
				"  (`KismetSystemLibrary.PrintString` \"hello\"))\n"
				"\n"
				"(fn `Orphaned`)\n"
				"\n"
				"(fn `UserConstructionScript`)\n") },

			// Deletion is the explicit tombstone; the entry and its statements go, siblings stay.
			{ TEXT("an event deleted with the tombstone"), TEXT("(event Doomed :!delete)\n"), true,
				[](UBlueprint& Blueprint)
				{
					ClearEventGraphs(Blueprint);
					WriteDoc(Blueprint, TEXT("(event Doomed\n\t(KismetSystemLibrary.PrintString \"doomed\"))\n(event Kept\n\t(KismetSystemLibrary.PrintString \"kept\"))\n"), GraphScope());
				},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestTrue(TEXT("kept warning names the tombstone"), Result.Warnings.ContainsByPredicate([](const FString& Warning)
					{
						return Warning.Contains(TEXT("Kept")) && Warning.Contains(TEXT(":!delete"));
					}));
				},
				GraphScope(), TEXT(
				"(event `Kept`\n"
				"  (`KismetSystemLibrary.PrintString` \"kept\"))\n") },

			{ TEXT("a repeated tombstone warned about, changing nothing"), TEXT("(event Doomed :!delete)\n"), true,
				[](UBlueprint& Blueprint)
				{
					ClearEventGraphs(Blueprint);
					WriteDoc(Blueprint, TEXT("(event Kept\n\t(KismetSystemLibrary.PrintString \"kept\"))\n"), GraphScope());
				},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestTrue(TEXT("nothing to delete"), Result.Warnings.ContainsByPredicate([](const FString& Warning)
					{
						return Warning.Contains(TEXT("no (event) named 'Doomed' to delete"));
					}));
				},
				GraphScope(), TEXT(
				"(event `Kept`\n"
				"  (`KismetSystemLibrary.PrintString` \"kept\"))\n") },

			{ TEXT("a function graph deleted with the tombstone"), TEXT("(fn Doomed :!delete)\n"), true,
				[](UBlueprint& Blueprint) { ClearEventGraphs(Blueprint); AddOwnFunction(Blueprint, TEXT("Doomed"), TEXT("Test")); },
				{}, FString(), TEXT("(fn `UserConstructionScript`)\n") },

			// An entry-scoped write rebuilds that entry and leaves its siblings untouched.
			{ TEXT("an entry-scoped write leaving siblings alone"), TEXT(
				"(event `DoThing`\n"
				"  (`KismetSystemLibrary.PrintString` \"changed\"))\n"), true,
				[](UBlueprint& Blueprint)
				{
					ClearEventGraphs(Blueprint);
					WriteDoc(Blueprint, TEXT("(event DoThing\n\t(KismetSystemLibrary.PrintString \"hello\"))\n(event Other\n\t(KismetSystemLibrary.PrintString \"other\"))\n"), GraphScope());
				},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestEqual(TEXT("both statements remain"), CountCallsTo(*Result.Asset, TEXT("PrintString")), 2);
				},
				EntryScope(TEXT("DoThing")) },

			// Components.
			// The existing node is anchored by name; its live pins spell as keyword arguments.
			{ TEXT("an add-component node anchored by its template name"), TEXT(
				"(event `DslAnchor`\n"
				"  (bind _returnvalue (`AddComponent|Fx_smoke` :`bManualAttachment` true))\n"
				"  (`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetDisplayName` _returnvalue)))\n"), true,
				[](UBlueprint& Blueprint) { ClearEventGraphs(Blueprint); AddComponentNode(Blueprint, TEXT("Fx_smoke")); },
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					const UK2Node_AddComponent* Node = SoleNode<UK2Node_AddComponent>(Test, *Result.Asset);
					const UEdGraphPin* Manual = Node ? Node->FindPin(FName(TEXT("bManualAttachment")), EGPD_Input) : nullptr;
					Test.TestTrue(TEXT("the keyword landed on the anchored node's pin"), Manual && Manual->DefaultValue == TEXT("true"));
				},
				GraphScope() },

			// An add-component node nothing runs, reading a value from inside a loop, keeps no old nodes alive.
			{ TEXT("a dead add-component node reading a loop value"), DeadAnchorDoc, true,
				[](UBlueprint& Blueprint)
				{
					ClearEventGraphs(Blueprint);
					WriteDoc(Blueprint, DeadAnchorDoc, GraphScope());
					AddComponentNode(Blueprint, TEXT("Fx_smoke"));
					UEdGraphPin* Value = nullptr;
					UEdGraphPin* Manual = nullptr;
					for (UEdGraphNode* Node : PageNodes(Blueprint))
					{
						UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
						if (Call && Call->GetTargetFunction() && Call->GetTargetFunction()->GetFName() == FName(TEXT("Conv_IntToBool")))
						{
							Value = Call->GetReturnValuePin();
						}
						if (UK2Node_AddComponent* Add = Cast<UK2Node_AddComponent>(Node))
						{
							Manual = Add->FindPin(FName(TEXT("bManualAttachment")), EGPD_Input);
						}
					}
					ensureAlways(Value && Manual && GetDefault<UEdGraphSchema_K2>()->TryCreateConnection(Value, Manual));
				},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					TSet<const UEdGraphNode*> Reached;
					TArray<const UEdGraphNode*> Stack;
					const auto IsExec = [](const UEdGraphPin* Pin, EEdGraphPinDirection Direction)
					{
						return Pin->Direction == Direction && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec;
					};
					for (const UEdGraphNode* Node : PageNodes(*Result.Asset))
					{
						if (!Node->Pins.ContainsByPredicate([&IsExec](const UEdGraphPin* Pin) { return IsExec(Pin, EGPD_Input); }))
						{
							Stack.Add(Node);
						}
					}
					while (!Stack.IsEmpty())
					{
						const UEdGraphNode* Node = Stack.Pop();
						if (!Reached.Contains(Node))
						{
							Reached.Add(Node);
							for (const UEdGraphPin* Pin : Node->Pins)
							{
								if (IsExec(Pin, EGPD_Output))
								{
									for (const UEdGraphPin* Linked : Pin->LinkedTo)
									{
										Stack.Add(Linked->GetOwningNode());
									}
								}
							}
						}
					}
					for (const UEdGraphNode* Node : PageNodes(*Result.Asset))
					{
						Test.TestTrue(FString::Printf(TEXT("%s runs or is an anchor"), *Node->GetName()), Reached.Contains(Node) || Node->IsA<UK2Node_AddComponent>());
					}
				},
				GraphScope() },

			// Entries the library creates.
			// The library refuses a second node for an entry, so rewriting an entry that exists adopts its node.
			{ TEXT("an existing override entry adopted rather than created again"), TEXT(
				"(event `self.ReceiveBeginPlay`\n"
				"  (`KismetSystemLibrary.PrintString` \"begin\"))\n"), true,
				[PreexistingGuid](UBlueprint& Blueprint)
				{
					ClearEventGraphs(Blueprint);
					FString Error;
					UEdGraphNode* Existing = UE::BlueprintReferences::CreateEntryPoint(*FBlueprintEditorUtils::FindEventGraph(&Blueprint),
						TEXT("self.ReceiveBeginPlay"), FVector2D::ZeroVector, Error);
					ensureAlwaysMsgf(Existing, TEXT("%s"), *Error);
					*PreexistingGuid = Existing ? Existing->NodeGuid : FGuid();
				},
				[PreexistingGuid](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					TArray<UK2Node_Event*> Overrides;
					for (UEdGraphNode* Node : PageNodes(*Result.Asset))
					{
						UK2Node_Event* Event = Cast<UK2Node_Event>(Node);
						if (Event && Event->bOverrideFunction && Event->EventReference.GetMemberName() == FName(TEXT("ReceiveBeginPlay")))
						{
							Overrides.Add(Event);
						}
					}
					if (Test.TestEqual(TEXT("one BeginPlay override"), Overrides.Num(), 1))
					{
						Test.TestTrue(TEXT("it is the node that existed before the write"), PreexistingGuid->IsValid() && Overrides[0]->NodeGuid == *PreexistingGuid);
					}
				},
				EntryScope(TEXT("self.ReceiveBeginPlay")) },

			// A call reads by its authored name, and writing that name back makes the same node.
			{ TEXT("a call to a function with a display name written by its authored name"), TEXT(
				"(event `DslMove`\n"
				"  (`self.K2_SetActorLocation` (1.0 2.0 3.0)))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_CallFunction* Call = SoleNode<UK2Node_CallFunction>(Test, *Result.Asset);
					Test.TestTrue(TEXT("the call targets K2_SetActorLocation"),
						Call && Call->GetTargetFunction() && Call->GetTargetFunction()->GetFName() == GET_FUNCTION_NAME_CHECKED(AActor, K2_SetActorLocation));
				},
				EntryScope(TEXT("DslMove")) },

			// The modifiers are part of a key event's identity, so two chords of one key are two entries.
			{ TEXT("two key events that differ only by their modifiers"), TEXT(
				"(event `Key|Ctrl+F5`\n"
				"  (params (Key :type \"Key Structure\"))\n"
				"  (:`Pressed`\n"
				"    (`KismetSystemLibrary.PrintString` \"chord\")))\n"
				"\n"
				"(event `Key|F5`\n"
				"  (params (Key :type \"Key Structure\"))\n"
				"  (:`Pressed`\n"
				"    (`KismetSystemLibrary.PrintString` \"plain\")))\n"), true, WholeGraph,
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					int32 Chorded = 0;
					int32 Plain = 0;
					for (UEdGraphNode* Node : PageNodes(*Result.Asset))
					{
						if (const UK2Node_InputKey* KeyNode = Cast<UK2Node_InputKey>(Node))
						{
							Test.TestEqual(TEXT("both nodes bind F5"), KeyNode->InputKey.GetFName(), FName(TEXT("F5")));
							++(KeyNode->bControl ? Chorded : Plain);
						}
					}
					Test.TestEqual(TEXT("one Ctrl+F5 node"), Chorded, 1);
					Test.TestEqual(TEXT("one plain F5 node"), Plain, 1);
				},
				GraphScope() },

			// The editor places as many events for one key as asked, and each one binds, so the label may repeat.
			{ TEXT("two key events for the same key"), TEXT(
				"(event `Key|F5`\n"
				"  (params (Key :type \"Key Structure\"))\n"
				"  (:`Pressed`\n"
				"    (`KismetSystemLibrary.PrintString` \"first\")))\n"
				"\n"
				"(event `Key|F5`\n"
				"  (params (Key :type \"Key Structure\"))\n"
				"  (:`Released`\n"
				"    (`KismetSystemLibrary.PrintString` \"second\")))\n"), true, WholeGraph,
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					int32 KeyNodes = 0;
					for (UEdGraphNode* Node : PageNodes(*Result.Asset))
					{
						if (const UK2Node_InputKey* KeyNode = Cast<UK2Node_InputKey>(Node))
						{
							Test.TestEqual(TEXT("each node binds F5"), KeyNode->InputKey.GetFName(), FName(TEXT("F5")));
							Test.TestFalse(TEXT("without modifiers"), KeyNode->bControl || KeyNode->bAlt || KeyNode->bShift || KeyNode->bCommand);
							++KeyNodes;
						}
					}
					Test.TestEqual(TEXT("two F5 nodes"), KeyNodes, 2);
				},
				GraphScope() },

			// Operator sugar with a promotable form creates the promotable operator node, never a plain call.
			{ TEXT("promotable operator sugar creating promotable operator nodes"), TEXT(
				"(event `DslPromotable`\n"
				"  (`self.SetActorTickInterval` (/ (* (- (+ 1.0 2.0) 3.0) 4.0) 5.0))\n"
				"  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_BoolToString` (== 1 2)))\n"
				"  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_BoolToString` (!= 1 2)))\n"
				"  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_BoolToString` (< 1 2)))\n"
				"  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_BoolToString` (<= 1 2)))\n"
				"  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_BoolToString` (> 1 2)))\n"
				"  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_BoolToString` (>= 1 2))))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					TSet<FName> Operations;
					for (UEdGraphNode* Node : PageNodes(*Result.Asset))
					{
						if (const UK2Node_PromotableOperator* Operator = Cast<UK2Node_PromotableOperator>(Node))
						{
							Operations.Add(Operator->GetOperationName());
						}
					}
					for (const TCHAR* Operation : { TEXT("Add"), TEXT("Subtract"), TEXT("Multiply"), TEXT("Divide"), TEXT("EqualEqual"),
						TEXT("NotEqual"), TEXT("Less"), TEXT("LessEqual"), TEXT("Greater"), TEXT("GreaterEqual") })
					{
						Test.TestTrue(FString::Printf(TEXT("a promotable %s node"), Operation), Operations.Contains(FName(Operation)));
					}
				},
				EntryScope(TEXT("DslPromotable")) },

			// Operator sugar with fixed overloads creates the authored function each one reads as.
			{ TEXT("fixed operator sugar creating its authored functions"), TEXT(
				"(event `DslFixedOps`\n"
				"  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_IntToString` (mod 7 3)))\n"
				"  (if (xor (and (`KismetMathLibrary.RandomBool`) (`KismetMathLibrary.RandomBool`)) (or (not (`KismetMathLibrary.RandomBool`)) (`KismetMathLibrary.RandomBool`)))\n"
				"    (`KismetSystemLibrary.PrintString` \"x\")))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					for (const FName Function : { GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, Percent_IntInt), GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, BooleanAND),
						GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, BooleanOR), GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, BooleanXOR),
						GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, Not_PreBool) })
					{
						Test.TestEqual(FString::Printf(TEXT("one call to %s"), *Function.ToString()), CountCallsTo(*Result.Asset, *Function.ToString()), 1);
					}
				},
				EntryScope(TEXT("DslFixedOps")) },

			/** A custom event whose pins match an own dispatcher reads as that dispatcher's handler. It is
			 *  still the custom event the plain text describes, so text without :!signature edits it. */
			{ TEXT("a dispatcher handler written as the plain custom event it is"), TEXT(
				"(event `DslPlainHandler` (params (Damage))\n"
				"  (`KismetSystemLibrary.PrintString` \"hit\"))\n"), true,
				[PlainHandlerGuid](UBlueprint& Blueprint)
				{
					ClearEventGraphs(Blueprint);
					UBlueprintEditorLibrary::AddEventDispatcher(&Blueprint, TEXT("DslDied"));
					UBlueprintEditorLibrary::AddEventDispatcherParameter(&Blueprint, TEXT("DslDied"), TEXT("Damage"), IntType());
					UBlueprintEditorLibrary::CompileBlueprint(&Blueprint);
					FString Error;
					UEdGraphNode* Existing = UE::BlueprintReferences::CreateEntryPoint(*FBlueprintEditorUtils::FindEventGraph(&Blueprint),
						TEXT("Signature|self.DslDied|DslPlainHandler"), FVector2D::ZeroVector, Error);
					ensureAlwaysMsgf(Existing, TEXT("%s"), *Error);
					*PlainHandlerGuid = Existing ? Existing->NodeGuid : FGuid();
				},
				[PlainHandlerGuid](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					const UEdGraphNode* Event = EventOf(*Result.Asset, TEXT("DslPlainHandler"));
					Test.TestTrue(TEXT("the custom event that existed before the write survives it"),
						Event && PlainHandlerGuid->IsValid() && Event->NodeGuid == *PlainHandlerGuid);
				},
				EntryScope(TEXT("DslPlainHandler")), TEXT(
				"(event `DslPlainHandler` :!signature `self.DslDied`\n"
				"  (params (Damage :type Integer))\n"
				"  (`KismetSystemLibrary.PrintString` \"hit\"))\n") },
		};

		RoundTrip.RefusedCases = {
			// Delegates.
			{ TEXT("a delegate reference to a missing event"), TEXT(
				"(event `DslBad`\n"
				"  (add `self.DslOwnEvent` (delegate `Nope`)))\n"), BlueprintDsl::ErrorCodes::UnknownDelegateEvent, FString(), WithDispatcher, EntryScope(TEXT("DslBad")) },

			{ TEXT("a delegate reference without an event"), TEXT(
				"(event `DslBad`\n"
				"  (add `self.DslOwnEvent` (delegate)))\n"), BlueprintDsl::ErrorCodes::MalformedDelegate, FString(), WithDispatcher, EntryScope(TEXT("DslBad")) },

			// A function lives in its own graph, and a delegate reference cannot cross graphs.
			{ TEXT("a delegate reference to a function"), TEXT(
				"(fn `DslOwnFn`)\n"
				"\n"
				"(event `DslBad`\n"
				"  (add `self.DslOwnEvent` (delegate `DslOwnFn`)))\n"), BlueprintDsl::ErrorCodes::UnknownDelegateEvent, TEXT("cannot cross graphs"),
				[](UBlueprint& Blueprint)
				{
					ClearEventGraphs(Blueprint);
					AddOwnFunction(Blueprint, TEXT("DslOwnFn"), TEXT("Test"));
					AddOwnDispatcher(Blueprint, TEXT("DslOwnEvent"));
				},
				FString() },

			// Invalid event metadata must fail because it determines the delegate target.
			{ TEXT("a non-name :!event"), TEXT(
				"(event `DslBad`\n"
				"  (add `self.DslOwnEvent` (`|CreateDelegate` :!event 42)))\n"), BlueprintDsl::ErrorCodes::MalformedMeta, TEXT(":!event"), WithDispatcher, EntryScope(TEXT("DslBad")) },

			// Entries and documents.
			{ TEXT("a local. spelling naming nothing, listing the graph's locals"), TEXT(
				"(fn WithLocals\n"
				"  (KismetSystemLibrary.PrintString (local.Nope)))\n"), NAME_None, TEXT("names no local variable"),
				[](UBlueprint& Blueprint)
				{
					AddOwnFunction(Blueprint, TEXT("WithLocals"), TEXT("Test"));
					FBlueprintEditorUtils::AddLocalVariable(&Blueprint, FindFunctionGraph(Blueprint, TEXT("WithLocals")), FName(TEXT("Counter")), StringType());
				},
				TEXT("WithLocals") },

			{ TEXT("a function the Blueprint lacks"), TEXT("(fn NoSuchFunction (params)\n  (return))\n"), NAME_None, TEXT("NoSuchFunction"), WholeGraph, FString() },

			// (fn X ...) must never route to a custom event named X.
			{ TEXT("a function head with only a same-named event to route to"), TEXT("(fn Twin (params)\n  (return))\n"), NAME_None, TEXT("Twin"),
				[](UBlueprint& Blueprint) { ClearEventGraphs(Blueprint); WriteDoc(Blueprint, TEXT("(event Twin\n\t(KismetSystemLibrary.PrintString \"event\"))\n"), GraphScope()); },
				FString() },

			{ TEXT("duplicate entry names, case-insensitively"), TEXT(
				"(event Dup\n  (KismetSystemLibrary.PrintString \"a\"))\n"
				"(event DUP\n  (KismetSystemLibrary.PrintString \"b\"))\n"), NAME_None, TEXT("duplicate"), WholeGraph, GraphScope() },

			{ TEXT("a tombstone beside the same entry"), TEXT(
				"(event Clash\n  (KismetSystemLibrary.PrintString \"x\"))\n"
				"(event Clash :!delete)\n"), NAME_None, TEXT("cannot both appear"), WholeGraph, GraphScope() },

			{ TEXT("an unknown graph scope"), TEXT("(event DoThing\n  (KismetSystemLibrary.PrintString \"hello\"))\n"), NAME_None, TEXT("NoSuchGraph"), WholeGraph, TEXT("NoSuchGraph") },

			// Scopes are non-empty names separated by '/', rejected before any graph is resolved.
			{ TEXT("a malformed scope spelling"), TEXT("(event DoThing\n  (KismetSystemLibrary.PrintString \"hello\"))\n"), NAME_None, TEXT("empty segment"), WholeGraph, TEXT("EventGraph/") },

			{ TEXT("a literal entry name"), TEXT(
				"(event 42\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), BlueprintDsl::ErrorCodes::InvalidDocumentName, TEXT("got: 42"), WholeGraph, FString() },

			{ TEXT("a top-level literal"), TEXT("42\n"), BlueprintDsl::ErrorCodes::UnknownTopLevelForm, FString(), WholeGraph, FString() },

			{ TEXT("an unknown top-level head"), TEXT("(nope Foo)\n"), BlueprintDsl::ErrorCodes::UnknownTopLevelForm, TEXT("nope"), WholeGraph, FString() },

			// Parameters.
			{ TEXT("a new parameter without a type"), TEXT(
				"(fn `DslDoubleIt` (params (Value) (Nope))\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), BlueprintDsl::ErrorCodes::DeclarationNeedsType, TEXT("\"Nope\""), WithDoubleIt, TEXT("DslDoubleIt") },

			{ TEXT("a parameter type that names no type"), TEXT(
				"(fn `DslDoubleIt` (params (Value :type \"NoSuchType Structure\"))\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), BlueprintDsl::ErrorCodes::TypeMetaNotApplicable, TEXT("NoSuchType"), WithDoubleIt, TEXT("DslDoubleIt") },

			{ TEXT("an inherited signature given a parameter"), TEXT(
				"(event `self.ReceiveTick` (params (DeltaSeconds) (Extra :type Integer))\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), BlueprintDsl::ErrorCodes::SignatureNotEditable, TEXT("inherited from `self.ReceiveTick`"),
				[](UBlueprint& Blueprint) { ClearEventGraphs(Blueprint); }, EntryScope(TEXT("self.ReceiveTick")) },

			{ TEXT("a (returns ...) section on an event"), TEXT(
				"(event `DslBad` (returns (A :type Integer))\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), BlueprintDsl::ErrorCodes::SectionNotApplicable, TEXT("(returns ...)"), {}, EntryScope(TEXT("DslBad")) },

			{ TEXT("a (locals ...) section in the body"), TEXT(
				"(fn `DslDoubleIt`\n"
				"  (`KismetSystemLibrary.PrintString` \"x\")\n"
				"  (locals (A :type Integer)))\n"), BlueprintDsl::ErrorCodes::SectionMisplaced, TEXT("(locals ...)"), WithDoubleIt, TEXT("DslDoubleIt") },

			{ TEXT("a default on an output declaration"), TEXT(
				"(fn `DslDoubleIt` (returns (Total :type Integer :default 1))\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), BlueprintDsl::ErrorCodes::MalformedParamDecl, TEXT(":default"), WithDoubleIt, TEXT("DslDoubleIt") },

			{ TEXT("duplicate parameter declarations"), TEXT(
				"(event `DslBad` (params (A) (A))\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), BlueprintDsl::ErrorCodes::DuplicateParam, TEXT("\"A\""), {}, EntryScope(TEXT("DslBad")) },

			// Signature pins and locals are FNames, so declarations differing only in case collide.
			{ TEXT("parameter declarations differing only in case"), TEXT(
				"(fn `DslDoubleIt` (params (Speed :type Integer) (speed :type Boolean))\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), BlueprintDsl::ErrorCodes::DuplicateParam, TEXT("\"speed\""), WithDoubleIt, TEXT("DslDoubleIt") },

			{ TEXT("output declarations differing only in case"), TEXT(
				"(fn `DslDoubleIt` (returns (Total :type Integer) (TOTAL :type Boolean))\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), BlueprintDsl::ErrorCodes::DuplicateParam, TEXT("\"TOTAL\""), WithDoubleIt, TEXT("DslDoubleIt") },

			{ TEXT("local declarations differing only in case"), TEXT(
				"(fn `DslDoubleIt` (locals (Count :type Integer) (count :type Boolean))\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), BlueprintDsl::ErrorCodes::DuplicateParam, TEXT("\"count\""), WithDoubleIt, TEXT("DslDoubleIt") },

			{ TEXT("a (params ...) that is not the leading section"), TEXT(
				"(event `DslBad`\n"
				"  (`KismetSystemLibrary.PrintString` \"x\")\n"
				"  (params (A)))\n"), BlueprintDsl::ErrorCodes::ParamsMisplaced, FString(), {}, EntryScope(TEXT("DslBad")) },

			{ TEXT("a literal parameter declaration"), TEXT(
				"(event `DslBad`\n"
				"  (params 42))\n"), BlueprintDsl::ErrorCodes::MalformedParamDecl, TEXT("got: 42"), {}, EntryScope(TEXT("DslBad")) },

			// Signatures.
			// A signature that resolves to no function refuses; a handler cannot invent its own pins.
			{ TEXT("an entry whose :!signature names no function"), TEXT(
				"(event `DslCueBogus` :!signature `Bogus.Function`\n"
				"  (`KismetSystemLibrary.PrintString` \"nope\"))\n"), NAME_None, TEXT("Bogus"), {}, EntryScope(TEXT("DslCueBogus")) },

			// An event returns nothing; a borrowed signature with a return value refuses at write time.
			{ TEXT("a :!signature whose function has an output"), TEXT(
				"(event `DslCueReturns` :!signature `GameplayStatics.GetObjectClass`\n"
				"  (`KismetSystemLibrary.PrintString` \"nope\"))\n"), NAME_None, TEXT("cannot return values"), {}, EntryScope(TEXT("DslCueReturns")) },

			// A callable function that no Blueprint can override heads no entry.
			{ TEXT("an event head naming a callable function that is no event"), TEXT(
				"(event `Actor.ForceNetUpdate`\n"
				"  (`KismetSystemLibrary.PrintString` \"nope\"))\n"), NAME_None, TEXT("not overridable"), {}, EntryScope(TEXT("Actor.ForceNetUpdate")) },

			// The ownership rule applies when the borrowed function is overridable; no Tick node exists to adopt.
			{ TEXT("the override spelling of an overridable event a handler borrows"), TEXT(
				"(event `self.ReceiveTick`\n"
				"  (`KismetSystemLibrary.PrintString` \"nope\"))\n"), NAME_None, TEXT("DslCueTicker"),
				[](UBlueprint& Blueprint)
				{
					ClearEventGraphs(Blueprint);
					WriteDoc(Blueprint, TEXT(
						"(event `DslCueTicker` :!signature `self.ReceiveTick`\n"
						"  (`KismetSystemLibrary.PrintString` \"tick\"))\n"), EntryScope(TEXT("DslCueTicker")));
				},
				EntryScope(TEXT("self.ReceiveTick")) },

			// Components.
			{ TEXT("a positional argument on an anchored node"), TEXT(
				"(event `DslBad`\n"
				"  (`AddComponent|Fx_smoke` 5))\n"), BlueprintDsl::ErrorCodes::NodeRefTakesKeywordsOnly, FString(),
				[](UBlueprint& Blueprint) { ClearEventGraphs(Blueprint); AddComponentNode(Blueprint, TEXT("Fx_smoke")); }, FString() },

			{ TEXT("a second statement for one add-component node"), TEXT(
				"(event `DslBad`\n"
				"  (`AddComponent|Fx_smoke`)\n"
				"  (`AddComponent|Fx_smoke`))\n"), BlueprintDsl::ErrorCodes::AddComponentExhausted, FString(),
				[](UBlueprint& Blueprint) { ClearEventGraphs(Blueprint); AddComponentNode(Blueprint, TEXT("Fx_smoke")); }, FString() },

			// References.
			// A display name is not a reference; the refusal names the authored one it stands for.
			{ TEXT("a call spelled by its function's display name"), TEXT(
				"(event `DslBad`\n"
				"  (`self.SetActorLocation` (1.0 2.0 3.0)))\n"), NAME_None, TEXT("K2_SetActorLocation"), {}, EntryScope(TEXT("DslBad")) },

			// A reference that resolves to nothing lists the palette's references that contain it.
			{ TEXT("a misspelled reference, answered with the references like it"), TEXT(
				"(event `DslBad`\n"
				"  (`KismetSystemLibrary.PrintStrin` \"x\"))\n"), NAME_None, TEXT("`KismetSystemLibrary.PrintString`"), {}, EntryScope(TEXT("DslBad")) },

			// A dispatcher handler carries its own name, so the dispatcher alone heads no entry.
			{ TEXT("an event head naming a dispatcher without a handler name"), TEXT(
				"(event `self.DslOwnEvent`\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), NAME_None, TEXT(":!signature `self.DslOwnEvent`"), WithDispatcher, EntryScope(TEXT("self.DslOwnEvent")) },
		};

		RoundTrip.Register(*this);
	});

	Describe(TEXT("Signatures"), [this]()
	{
		AfterEach([this]()
		{
			Temp.Release();
		});

		// A declaration gets the toolset's type refusals, in its wording, before anything is written.
		It(TEXT("refuses a declared type the toolset refuses"), [this]()
		{
			const TPair<const TCHAR*, const TCHAR*> Cases[] = {
				{ TEXT("a local set of Boolean"), TEXT("(fn `DslTyped` (locals (S :type \"Set of Boolean\")))\n") },
				{ TEXT("a param set of Text"), TEXT("(fn `DslTyped` (params (K :type \"Set of Text\")))\n") },
			};
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(Cases); ++Index)
			{
				const TPair<const TCHAR*, const TCHAR*>& Case = Cases[Index];
				UBlueprint* Blueprint = Temp.Make(TEXT("DslSignatures"), *FString::Printf(TEXT("RefusedType%d"), Index));
				AddOwnFunction(*Blueprint, TEXT("DslTyped"), TEXT("Test"));
				FKismetEditorUtilities::CompileBlueprint(Blueprint);
				const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Blueprint, Case.Value, TEXT("DslTyped"));
				const FString Message = Written.HasError() ? Written.GetError().FormatForModel() : FString();
				const UK2Node_FunctionEntry* Entry = FunctionEntryOf(*Blueprint, TEXT("DslTyped"));
				AddInfo(FString::Printf(TEXT("%s: refused %d, Blueprint status %d, params %d, locals %d, message: %s"), Case.Key,
					Written.HasError() ? 1 : 0, static_cast<int32>(Blueprint->Status), Entry ? Entry->UserDefinedPins.Num() : -1,
					Entry ? Entry->LocalVariables.Num() : -1, *Message));
				TestTrue(FString::Printf(TEXT("%s: the refusal is the type refusal (got: %s)"), Case.Key, *Message),
					TestKit::HasErrorCode(Message, BlueprintDsl::ErrorCodes::TypeMetaNotApplicable));
				TestTrue(FString::Printf(TEXT("%s: the toolset's wording (got: %s)"), Case.Key, *Message),
					Message.Contains(TEXT("and it can't be. Use an Array"), ESearchCase::CaseSensitive));
				TestTrue(FString::Printf(TEXT("%s: nothing was declared"), Case.Key),
					Entry && Entry->UserDefinedPins.IsEmpty() && Entry->LocalVariables.IsEmpty());
				TestTrue(FString::Printf(TEXT("%s: the Blueprint is not left in error"), Case.Key), Blueprint->Status != BS_Error);
				Temp.Release();
			}
		});

		// A live type the toolset would refuse is kept however the declaration spells it.
		It(TEXT("keeps a live type that is not a Blueprint type when the declaration spells it another way"), [this]()
		{
			const TCHAR* const Spellings[] = { TEXT("NavAgentSelector Structure"), TEXT("/Script/Engine.NavAgentSelector Structure") };
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(Spellings); ++Index)
			{
				UBlueprint* Blueprint = Temp.Make(TEXT("DslSignatures"), *FString::Printf(TEXT("LiveSpelling%d"), Index));
				AddOwnFunction(*Blueprint, TEXT("DslTyped"), TEXT("Test"));
				FEdGraphPinType SelectorType;
				SelectorType.PinCategory = UEdGraphSchema_K2::PC_Struct;
				SelectorType.PinSubCategoryObject = FNavAgentSelector::StaticStruct();
				AddLocal(*Blueprint, TEXT("DslTyped"), TEXT("Selector"), SelectorType);
				FKismetEditorUtilities::CompileBlueprint(Blueprint);
				const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Blueprint,
					FString::Printf(TEXT("(fn `DslTyped` (locals (Selector :type \"%s\")))\n"), Spellings[Index]), TEXT("DslTyped"));
				const FString Message = Written.HasError() ? Written.GetError().FormatForModel() : FString();
				TestFalse(FString::Printf(TEXT("%s: the declaration is accepted (got: %s)"), Spellings[Index], *Message), Written.HasError());
				const FBPVariableDescription* Selector = LocalOf(*Blueprint, TEXT("DslTyped"), TEXT("Selector"));
				TestTrue(FString::Printf(TEXT("%s: the local keeps its type"), Spellings[Index]), Selector && Selector->VarType == SelectorType);
				Temp.Release();
			}
		});

		/** Some types read back in a spelling other than the one they were declared with, so a write that
		 *  compared spellings would retype them. A round trip must leave every pin and local as it was. */
		It(TEXT("leaves a rich signature untouched by a round trip"), [this]()
		{
			UBlueprint* Blueprint = Temp.Make(TEXT("DslSignatures"), TEXT("RichSignature"));
			FEdGraphPinType Actors = ObjectType(AActor::StaticClass());
			Actors.ContainerType = EPinContainerType::Array;
			AddOwnFunction(*Blueprint, TEXT("DslRich"), TEXT("Test"), {
					{ TEXT("Where"), VectorType() },
					{ TEXT("Target"), ObjectType(AActor::StaticClass()) },
					{ TEXT("Targets"), Actors },
					{ TEXT("Reason"), PinType(UEdGraphSchema_K2::PC_Byte, StaticEnum<EEndPlayReason::Type>()) } },
				{ { TEXT("Total"), IntType() } });
			AddLocal(*Blueprint, TEXT("DslRich"), TEXT("Count"), IntType());
			FKismetEditorUtilities::CompileBlueprint(Blueprint);
			const UK2Node_FunctionEntry* Entry = FunctionEntryOf(*Blueprint, TEXT("DslRich"));
			if (!TestNotNull(TEXT("the entry exists"), Entry) || !TestEqual(TEXT("one local"), Entry->LocalVariables.Num(), 1))
			{
				return;
			}
			const TArray<UEdGraphPin*> EntryPins = Entry->Pins;
			TArray<FEdGraphPinType> ParamTypes;
			for (const TSharedPtr<FUserPinInfo>& Pin : Entry->UserDefinedPins)
			{
				ParamTypes.Add(Pin->PinType);
			}
			const FBPVariableDescription Local = Entry->LocalVariables[0];

			const TValueOrError<FGraphDslResult, FGraphDslError> Read = FGraphDslService::Get().Read(
				BlueprintDsl::FBlueprintDslDomain::Get(), Blueprint->GetPathName(), TEXT("DslRich"), /*bIncludePositions*/ false);
			if (!TestFalse(TEXT("the read succeeds"), Read.HasError()))
			{
				return;
			}
			const FString Text = Read.GetValue().Dsl;
			TestTrue(FString::Printf(TEXT("the read declares the output (got: %s)"), *Text),
				Text.Contains(TEXT("(returns (Total :type Integer))"), ESearchCase::CaseSensitive));
			TestTrue(TEXT("the read declares the local"), Text.Contains(TEXT("(locals (Count :type Integer))"), ESearchCase::CaseSensitive));

			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Blueprint, Text, TEXT("DslRich"));
			if (!TestFalse(FString::Printf(TEXT("the read writes back (got: %s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")),
				Written.HasError()))
			{
				return;
			}
			TestTrue(FString::Printf(TEXT("no warnings (got: %s)"), *FString::Join(Written.GetValue().Warnings, TEXT("\n"))),
				Written.GetValue().Warnings.IsEmpty());
			TestTrue(TEXT("the entry was not reconstructed"), Entry->Pins == EntryPins);
			TArray<FEdGraphPinType> ParamTypesAfter;
			for (const TSharedPtr<FUserPinInfo>& Pin : Entry->UserDefinedPins)
			{
				ParamTypesAfter.Add(Pin->PinType);
			}
			TestTrue(TEXT("no parameter was retyped"), ParamTypesAfter == ParamTypes);
			for (const UK2Node_FunctionResult* Result : ResultNodesOf(*Blueprint, TEXT("DslRich")))
			{
				const UEdGraphPin* Total = Result->FindPin(FName(TEXT("Total")), EGPD_Input);
				TestTrue(TEXT("the output keeps its type"), Total && Total->PinType == IntType());
			}
			const FBPVariableDescription* LocalAfter = LocalOf(*Blueprint, TEXT("DslRich"), TEXT("Count"));
			TestTrue(TEXT("the local is the same variable with the same type"),
				LocalAfter && LocalAfter->VarGuid == Local.VarGuid && LocalAfter->VarType == Local.VarType);
		});

		// The write's transaction undoes what the declarations changed once the body refuses.
		It(TEXT("rolls back the declarations of a write that fails later"), [this]()
		{
			UBlueprint* Blueprint = Temp.Make(TEXT("DslSignatures"), TEXT("Rollback"));
			AddOwnFunction(*Blueprint, TEXT("DslRoll"), TEXT("Test"), { { TEXT("Amount"), IntType() } });
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Blueprint, TEXT(
				"(fn `DslRoll`\n"
				"  (params (Amount :type Integer) (Extra :type Integer))\n"
				"  (locals (Scratch :type Integer))\n"
				"  (`KismetSystemLibrary.NoSuchFunction`))\n"), TEXT("DslRoll"));
			if (!TestTrue(TEXT("the write is refused"), Written.HasError()))
			{
				return;
			}
			const FString Error = Written.GetError().FormatForModel();
			TestTrue(FString::Printf(TEXT("for the unknown node, after the declarations applied (got: %s)"), *Error),
				Error.Contains(TEXT("NoSuchFunction"), ESearchCase::CaseSensitive));
			const UK2Node_FunctionEntry* Entry = FunctionEntryOf(*Blueprint, TEXT("DslRoll"));
			if (!TestNotNull(TEXT("the entry exists"), Entry))
			{
				return;
			}
			check(Entry);
			TestEqual(TEXT("the entry keeps only its own parameter"), Entry->UserDefinedPins.Num(), 1);
			TestNull(TEXT("the declared parameter is gone"), Entry->FindPin(FName(TEXT("Extra")), EGPD_Output));
			TestTrue(TEXT("the declared local is gone"), Entry->LocalVariables.IsEmpty());

			// The skeleton must not keep the rolled-back local for a later write to resolve against.
			const TValueOrError<FGraphDslResult, FGraphDslError> Undeclared = WriteDoc(*Blueprint, TEXT(
				"(fn `DslRoll`\n"
				"  (params (Amount :type Integer))\n"
				"  (set `local.Scratch` 1))\n"), TEXT("DslRoll"));
			TestTrue(TEXT("a later write using the rolled-back local is refused"), Undeclared.HasError());
		});

		/** Text from before signature sections listed a split parameter by its members. Those describe the
		 *  split pin, so writing such text back neither adds the members nor removes the pin. */
		It(TEXT("reads a split parameter's members in older text as the split pin"), [this]()
		{
			UBlueprint* Blueprint = Temp.Make(TEXT("DslSignatures"), TEXT("SplitParam"));
			AddOwnFunction(*Blueprint, TEXT("DslSplit"), TEXT("Test"), { { TEXT("Hit"), VectorType() } });
			UK2Node_FunctionEntry* Entry = FunctionEntryOf(*Blueprint, TEXT("DslSplit"));
			UEdGraphPin* Hit = Entry ? Entry->FindPin(FName(TEXT("Hit")), EGPD_Output) : nullptr;
			if (!TestNotNull(TEXT("the entry's Hit pin exists"), Hit))
			{
				return;
			}
			check(Entry);
			GetDefault<UEdGraphSchema_K2>()->SplitPin(Hit, /*bNotify*/ false);
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Blueprint, TEXT(
				"(fn `DslSplit`\n"
				"  (params (Hit_X :type \"Float (double-precision)\") (Hit_Y :type \"Float (double-precision)\") (Hit_Z :type \"Float (double-precision)\")))\n"),
				TEXT("DslSplit"));
			if (!TestFalse(FString::Printf(TEXT("the older text writes (got: %s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")),
				Written.HasError()))
			{
				return;
			}
			const FString Warnings = FString::Join(Written.GetValue().Warnings, TEXT("\n"));
			TestTrue(FString::Printf(TEXT("one warning names the split parameter (got: %s)"), *Warnings),
				Written.GetValue().Warnings.FilterByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("split parameter \"Hit\"")); }).Num() == 1);
			TestEqual(TEXT("the entry keeps one parameter"), Entry->UserDefinedPins.Num(), 1);
			TestTrue(TEXT("that parameter is still the Vector Hit"), Entry->UserDefinedPins.Num() == 1
				&& Entry->UserDefinedPins[0]->PinName == FName(TEXT("Hit")) && Entry->UserDefinedPins[0]->PinType == VectorType());
			TestTrue(TEXT("the read lists the split pin itself"),
				Written.GetValue().Dsl.Contains(TEXT("(params (Hit :type \"Vector Structure\"))"), ESearchCase::CaseSensitive));
		});

		// An override's split parameter verifies through its members as it did before sections, rather than refusing them.
		It(TEXT("verifies an override's split parameter through its members"), [this]()
		{
			UBlueprint* Blueprint = Temp.Make(TEXT("DslSignatures"), TEXT("SplitOverride"));
			FString Error;
			UEdGraphNode* Override = UE::BlueprintReferences::CreateEntryPoint(*FBlueprintEditorUtils::FindEventGraph(Blueprint),
				TEXT("self.ReceiveHit"), FVector2D::ZeroVector, Error);
			UEdGraphPin* Location = Override ? Override->FindPin(FName(TEXT("HitLocation")), EGPD_Output) : nullptr;
			if (!TestNotNull(FString::Printf(TEXT("the override's HitLocation pin exists (%s)"), *Error), Location))
			{
				return;
			}
			GetDefault<UEdGraphSchema_K2>()->SplitPin(Location, /*bNotify*/ false);
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Blueprint, TEXT(
				"(event `self.ReceiveHit`\n"
				"  (params (HitLocation_X) (HitLocation_Y) (HitLocation_Z))\n"
				"  (`KismetSystemLibrary.PrintString` \"hit\"))\n"), EntryScope(TEXT("self.ReceiveHit")));
			if (!TestFalse(FString::Printf(TEXT("the older text writes (got: %s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")),
				Written.HasError()))
			{
				return;
			}
			const FString Warnings = FString::Join(Written.GetValue().Warnings, TEXT("\n"));
			TestTrue(FString::Printf(TEXT("a warning names the split parameter (got: %s)"), *Warnings),
				Warnings.Contains(TEXT("split parameter \"HitLocation\""), ESearchCase::CaseSensitive));
		});

		/** A struct local whose default sets an enum field to its zero value, which differs from the constructed default
		 *  (a brush drawn as nothing rather than an image), keeps that default text through a round trip. */
		It(TEXT("keeps a struct local's default with a zero enum field through a round trip"), [this]()
		{
			// Found by path, since this module does not link SlateCore.
			UScriptStruct* BrushStruct = FindObject<UScriptStruct>(nullptr, TEXT("/Script/SlateCore.SlateBrush"));
			if (!TestNotNull(TEXT("the brush struct is loaded"), BrushStruct))
			{
				return;
			}
			UBlueprint* Blueprint = Temp.Make(TEXT("DslSignatures"), TEXT("StructLocal"));
			AddOwnFunction(*Blueprint, TEXT("DslBrush"), TEXT("Test"));
			FBlueprintEditorUtils::AddLocalVariable(Blueprint, FindFunctionGraph(*Blueprint, TEXT("DslBrush")), FName(TEXT("Brush")),
				StructType(BrushStruct), TEXT("(DrawAs=NoDrawType)"));
			FKismetEditorUtilities::CompileBlueprint(Blueprint);
			const FBPVariableDescription* Brush = LocalOf(*Blueprint, TEXT("DslBrush"), TEXT("Brush"));
			if (!TestNotNull(TEXT("the local exists"), Brush))
			{
				return;
			}
			check(Brush);
			const FString DefaultBefore = Brush->DefaultValue;
			const TValueOrError<FGraphDslResult, FGraphDslError> Read = FGraphDslService::Get().Read(
				BlueprintDsl::FBlueprintDslDomain::Get(), Blueprint->GetPathName(), TEXT("DslBrush"), /*bIncludePositions*/ false);
			if (!TestFalse(TEXT("the read succeeds"), Read.HasError()))
			{
				return;
			}
			TestTrue(FString::Printf(TEXT("the read spells the drawn-as-nothing default (got: %s)"), *Read.GetValue().Dsl),
				Read.GetValue().Dsl.Contains(TEXT("NoDrawType"), ESearchCase::CaseSensitive));
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Blueprint, Read.GetValue().Dsl, TEXT("DslBrush"));
			if (!TestFalse(FString::Printf(TEXT("the read writes back (got: %s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")),
				Written.HasError()))
			{
				return;
			}
			Brush = LocalOf(*Blueprint, TEXT("DslBrush"), TEXT("Brush"));
			TestEqual(TEXT("the default text is untouched"), Brush ? Brush->DefaultValue : FString(), DefaultBefore);
			TestEqual(TEXT("the read after the write is the same"), Written.GetValue().Dsl, Read.GetValue().Dsl);
		});

		// A type the editor refuses to add is refused as a retype too, leaving the parameter as it was.
		It(TEXT("refuses retyping a parameter to Exec"), [this]()
		{
			UBlueprint* Blueprint = Temp.Make(TEXT("DslSignatures"), TEXT("ExecRetype"));
			AddOwnFunction(*Blueprint, TEXT("DslExec"), TEXT("Test"), { { TEXT("Amount"), IntType() } });
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Blueprint,
				TEXT("(fn `DslExec` (params (Amount :type \"Exec\")))\n"), TEXT("DslExec"));
			TestTrue(TEXT("the retype is refused"), Written.HasError());
			const UK2Node_FunctionEntry* Entry = FunctionEntryOf(*Blueprint, TEXT("DslExec"));
			TestTrue(TEXT("Amount is still an Integer"), Entry && Entry->UserDefinedPins.Num() == 1
				&& Entry->UserDefinedPins[0]->PinType.PinCategory == UEdGraphSchema_K2::PC_Int);
		});

		// A Transform constructs with a unit scale, so a zero scale axis is a field that differs from it.
		It(TEXT("keeps a zero scale axis in a Transform local's default"), [this]()
		{
			UBlueprint* Blueprint = Temp.Make(TEXT("DslSignatures"), TEXT("TransformLocal"));
			AddOwnFunction(*Blueprint, TEXT("DslXform"), TEXT("Test"));
			FKismetEditorUtilities::CompileBlueprint(Blueprint);
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Blueprint, TEXT(
				"(fn `DslXform`\n"
				"  (locals (Xform :type \"Transform Structure\" :default \"0,0,0|0,0,0|1,1,0\")))\n"), TEXT("DslXform"));
			if (!TestFalse(FString::Printf(TEXT("the write succeeds (got: %s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")),
				Written.HasError()))
			{
				return;
			}
			const FBPVariableDescription* Xform = LocalOf(*Blueprint, TEXT("DslXform"), TEXT("Xform"));
			FTransform Stored;
			const bool bImported = Xform && TBaseStructure<FTransform>::Get()->ImportText(*Xform->DefaultValue, &Stored, nullptr, PPF_None,
				GLog, TBaseStructure<FTransform>::Get()->GetName()) != nullptr;
			TestTrue(FString::Printf(TEXT("the stored default has a zero Z scale (got: %s)"), Xform ? *Xform->DefaultValue : TEXT("no local")),
				bImported && Stored.GetScale3D().Z == 0.0);
			TestTrue(FString::Printf(TEXT("the read spells the zero scale (got: %s)"), *Written.GetValue().Dsl),
				Written.GetValue().Dsl.Contains(TEXT(":`Scale` (1.0 1.0 0.0)"), ESearchCase::CaseSensitive));
		});

		/** A local's default the value forms cannot spell is left out of the read rather than failing it,
		 *  and a write of that text, which omits :default, keeps the stored default. */
		It(TEXT("reads a local whose default has no spelling"), [this]()
		{
			UBlueprint* Blueprint = Temp.Make(TEXT("DslSignatures"), TEXT("UnreadableLocal"));
			AddOwnFunction(*Blueprint, TEXT("DslOdd"), TEXT("Test"));
			FBlueprintEditorUtils::AddLocalVariable(Blueprint, FindFunctionGraph(*Blueprint, TEXT("DslOdd")), FName(TEXT("Odd")),
				StructType(TBaseStructure<FVector2D>::Get()), TEXT("not a vector"));
			FKismetEditorUtilities::CompileBlueprint(Blueprint);
			const FBPVariableDescription* Odd = LocalOf(*Blueprint, TEXT("DslOdd"), TEXT("Odd"));
			if (!TestNotNull(TEXT("the local exists"), Odd))
			{
				return;
			}
			check(Odd);
			const FString DefaultBefore = Odd->DefaultValue;
			const TValueOrError<FGraphDslResult, FGraphDslError> Read = FGraphDslService::Get().Read(
				BlueprintDsl::FBlueprintDslDomain::Get(), Blueprint->GetPathName(), TEXT("DslOdd"), /*bIncludePositions*/ false);
			if (!TestFalse(FString::Printf(TEXT("the read succeeds (got: %s)"), Read.HasError() ? *Read.GetError().FormatForModel() : TEXT("")),
				Read.HasError()))
			{
				return;
			}
			TestFalse(FString::Printf(TEXT("the read leaves out the default (got: %s)"), *Read.GetValue().Dsl),
				Read.GetValue().Dsl.Contains(TEXT(":default"), ESearchCase::CaseSensitive));
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Blueprint, Read.GetValue().Dsl, TEXT("DslOdd"));
			if (!TestFalse(FString::Printf(TEXT("the read writes back (got: %s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")),
				Written.HasError()))
			{
				return;
			}
			Odd = LocalOf(*Blueprint, TEXT("DslOdd"), TEXT("Odd"));
			TestEqual(TEXT("the stored default is untouched"), Odd ? Odd->DefaultValue : FString(), DefaultBefore);
		});

		It(TEXT("reads container locals without their stored defaults"), [this]()
		{
			UBlueprint* Blueprint = Temp.Make(TEXT("DslSignatures"), TEXT("ContainerLocals"));
			AddOwnFunction(*Blueprint, TEXT("DslLists"), TEXT("Test"));
			FEdGraphPinType Flags = BoolType();
			Flags.ContainerType = EPinContainerType::Array;
			FEdGraphPinType Labels = StringType();
			Labels.ContainerType = EPinContainerType::Array;
			UEdGraph* Graph = FindFunctionGraph(*Blueprint, TEXT("DslLists"));
			FBlueprintEditorUtils::AddLocalVariable(Blueprint, Graph, FName(TEXT("Flags")), Flags, TEXT("(True,False)"));
			FBlueprintEditorUtils::AddLocalVariable(Blueprint, Graph, FName(TEXT("Labels")), Labels, TEXT("(\"a\",\"b\")"));
			FKismetEditorUtilities::CompileBlueprint(Blueprint);
			const FBPVariableDescription* FlagsLocal = LocalOf(*Blueprint, TEXT("DslLists"), TEXT("Flags"));
			const FBPVariableDescription* LabelsLocal = LocalOf(*Blueprint, TEXT("DslLists"), TEXT("Labels"));
			if (!TestNotNull(TEXT("the Flags local exists"), FlagsLocal) || !TestNotNull(TEXT("the Labels local exists"), LabelsLocal))
			{
				return;
			}
			check(FlagsLocal);
			check(LabelsLocal);
			const FString FlagsBefore = FlagsLocal->DefaultValue;
			const FString LabelsBefore = LabelsLocal->DefaultValue;
			const TValueOrError<FGraphDslResult, FGraphDslError> Read = FGraphDslService::Get().Read(
				BlueprintDsl::FBlueprintDslDomain::Get(), Blueprint->GetPathName(), TEXT("DslLists"), /*bIncludePositions*/ false);
			if (!TestFalse(FString::Printf(TEXT("the read succeeds (got: %s)"), Read.HasError() ? *Read.GetError().FormatForModel() : TEXT("")),
				Read.HasError()))
			{
				return;
			}
			TestFalse(FString::Printf(TEXT("the read leaves out both defaults (got: %s)"), *Read.GetValue().Dsl),
				Read.GetValue().Dsl.Contains(TEXT(":default"), ESearchCase::CaseSensitive));
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Blueprint, Read.GetValue().Dsl, TEXT("DslLists"));
			if (!TestFalse(FString::Printf(TEXT("the read writes back (got: %s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")),
				Written.HasError()))
			{
				return;
			}
			FlagsLocal = LocalOf(*Blueprint, TEXT("DslLists"), TEXT("Flags"));
			LabelsLocal = LocalOf(*Blueprint, TEXT("DslLists"), TEXT("Labels"));
			TestEqual(TEXT("the Flags default is untouched"), FlagsLocal ? FlagsLocal->DefaultValue : FString(), FlagsBefore);
			TestEqual(TEXT("the Labels default is untouched"), LabelsLocal ? LabelsLocal->DefaultValue : FString(), LabelsBefore);
			TestEqual(TEXT("the read after the write is the same"), Written.GetValue().Dsl, Read.GetValue().Dsl);
		});

		It(TEXT("refuses a declared default on a container local"), [this]()
		{
			UBlueprint* Blueprint = Temp.Make(TEXT("DslSignatures"), TEXT("ContainerLocalDefault"));
			AddOwnFunction(*Blueprint, TEXT("DslLists"), TEXT("Test"));
			FEdGraphPinType Flags = BoolType();
			Flags.ContainerType = EPinContainerType::Array;
			FEdGraphPinType Labels = StringType();
			Labels.ContainerType = EPinContainerType::Array;
			UEdGraph* Graph = FindFunctionGraph(*Blueprint, TEXT("DslLists"));
			FBlueprintEditorUtils::AddLocalVariable(Blueprint, Graph, FName(TEXT("Flags")), Flags, TEXT("(True,False)"));
			FBlueprintEditorUtils::AddLocalVariable(Blueprint, Graph, FName(TEXT("Labels")), Labels, TEXT("(\"a\",\"b\")"));
			FKismetEditorUtilities::CompileBlueprint(Blueprint);
			for (const TCHAR* Doc : {
				TEXT("(fn `DslLists` (locals (Flags :default false) (Labels)))\n"),
				TEXT("(fn `DslLists` (locals (Flags) (Labels :default \"x\")))\n") })
			{
				const FBPVariableDescription* FlagsLocal = LocalOf(*Blueprint, TEXT("DslLists"), TEXT("Flags"));
				const FBPVariableDescription* LabelsLocal = LocalOf(*Blueprint, TEXT("DslLists"), TEXT("Labels"));
				const FString FlagsBefore = FlagsLocal ? FlagsLocal->DefaultValue : FString();
				const FString LabelsBefore = LabelsLocal ? LabelsLocal->DefaultValue : FString();
				const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Blueprint, Doc, TEXT("DslLists"));
				if (TestTrue(FString::Printf(TEXT("the write of %s is refused"), Doc), Written.HasError()))
				{
					const FString Error = Written.GetError().FormatForModel();
					TestTrue(FString::Printf(TEXT("as a rejected value (got: %s)"), *Error),
						TestKit::HasErrorCode(Error, BlueprintDsl::ErrorCodes::PinValueRejected));
				}
				FlagsLocal = LocalOf(*Blueprint, TEXT("DslLists"), TEXT("Flags"));
				LabelsLocal = LocalOf(*Blueprint, TEXT("DslLists"), TEXT("Labels"));
				TestEqual(TEXT("the Flags default is untouched"), FlagsLocal ? FlagsLocal->DefaultValue : FString(), FlagsBefore);
				TestEqual(TEXT("the Labels default is untouched"), LabelsLocal ? LabelsLocal->DefaultValue : FString(), LabelsBefore);
			}
		});

		// Above 2^53 neighboring Int64 values share a double, so a default change between them must still apply.
		It(TEXT("applies an Int64 parameter default change beyond double precision"), [this]()
		{
			UBlueprint* Blueprint = Temp.Make(TEXT("DslSignatures"), TEXT("Int64Default"));
			AddOwnFunction(*Blueprint, TEXT("DslBig"), TEXT("Test"),
				{ { TEXT("Big"), PinType(UEdGraphSchema_K2::PC_Int64), TEXT("9007199254740992") } });
			const TValueOrError<FGraphDslResult, FGraphDslError> Read = FGraphDslService::Get().Read(
				BlueprintDsl::FBlueprintDslDomain::Get(), Blueprint->GetPathName(), TEXT("DslBig"), /*bIncludePositions*/ false);
			if (!TestFalse(TEXT("the read succeeds"), Read.HasError())
				|| !TestTrue(FString::Printf(TEXT("the read spells the default (got: %s)"), *Read.GetValue().Dsl),
					Read.GetValue().Dsl.Contains(TEXT(":default 9007199254740992"), ESearchCase::CaseSensitive)))
			{
				return;
			}
			const FString Changed = Read.GetValue().Dsl.Replace(TEXT("9007199254740992"), TEXT("9007199254740993"), ESearchCase::CaseSensitive);
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Blueprint, Changed, TEXT("DslBig"));
			if (!TestFalse(FString::Printf(TEXT("the write succeeds (got: %s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")),
				Written.HasError()))
			{
				return;
			}
			const UK2Node_FunctionEntry* Entry = FunctionEntryOf(*Blueprint, TEXT("DslBig"));
			const UEdGraphPin* Big = Entry ? Entry->FindPin(FName(TEXT("Big")), EGPD_Output) : nullptr;
			TestEqual(TEXT("the parameter's default changed"), Big ? Big->DefaultValue : FString(), FString(TEXT("9007199254740993")));
		});
	});

	Describe(TEXT("Placeholder events"), [this]()
	{
		AfterEach([this]()
		{
			Temp.Release();
		});

		It(TEXT("a new actor Blueprint reads with no entries"), [this]()
		{
			UBlueprint* Blueprint = Temp.MakeWithDefaultEvents(TEXT("DslGhosts"), TEXT("Fresh"));
			TestTrue(TEXT("the editor placed disabled events"), GhostNodeCount(*Blueprint) > 0);
			const FString Text = ReadEventGraph(*this, *Blueprint);
			TestFalse(FString::Printf(TEXT("the read lists no entry (got: %s)"), *Text), Text.Contains(TEXT("(event"), ESearchCase::CaseSensitive));
		});

		It(TEXT("a child Blueprint's ghost override reads empty"), [this]()
		{
			UBlueprint* Child = MakeChildWithGhostOverride(Temp, *this);
			if (!Child)
			{
				return;
			}
			const FString Text = ReadEventGraph(*this, *Child);
			TestFalse(FString::Printf(TEXT("the read lists no entry (got: %s)"), *Text), Text.Contains(TEXT("(event"), ESearchCase::CaseSensitive));
		});

		It(TEXT("writing an event claims its ghost"), [this]()
		{
			UBlueprint* Child = MakeChildWithGhostOverride(Temp, *this);
			if (!Child)
			{
				return;
			}
			const int32 GhostsBefore = GhostNodeCount(*Child);
			const int32 NodesBefore = PageNodes(*Child).Num();
			const FString Doc = TEXT("(event `self.ReceiveBeginPlay`\n  (`KismetSystemLibrary.PrintString` \"hi\"))\n");
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Child, Doc, GraphScope());
			if (!TestFalse(FString::Printf(TEXT("the write succeeds (got: %s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError()))
			{
				return;
			}
			const TArray<UK2Node_Event*> Events = EventsOf(*Child).FilterByPredicate([](const UK2Node_Event* Event)
			{
				return Event->EventReference.GetMemberName() == FName(TEXT("ReceiveBeginPlay"));
			});
			if (TestEqual(TEXT("one BeginPlay event"), Events.Num(), 1))
			{
				TestTrue(TEXT("the event is enabled"), Events[0]->IsNodeEnabled());
				TestFalse(TEXT("the event is no longer a placeholder"), Events[0]->IsAutomaticallyPlacedGhostNode());
				TestTrue(TEXT("the placeholder's comment is cleared"), Events[0]->NodeComment.IsEmpty());
			}
			TestEqual(TEXT("no node calls the parent's BeginPlay"), CallParentCount(*Child), 0);
			TestEqual(TEXT("the other placeholders are untouched"), GhostNodeCount(*Child), GhostsBefore - 2);
			// The placeholder parent call is replaced by the print.
			TestEqual(TEXT("one node per wire the text names"), PageNodes(*Child).Num(), NodesBefore);

			const FString Read = ReadEventGraph(*this, *Child);
			TestEqual(TEXT("the read spells the written text"), Read, Doc);
			const TValueOrError<FGraphDslResult, FGraphDslError> Again = WriteDoc(*Child, Read, GraphScope());
			if (TestFalse(TEXT("the second write succeeds"), Again.HasError()))
			{
				TestEqual(TEXT("a second round trip is stable"), ReadEventGraph(*this, *Child), Doc);
			}
		});

		It(TEXT("writing an event with a spelled enabled state claims its ghost"), [this]()
		{
			for (const TPair<const TCHAR*, ENodeEnabledState>& State : {
				TPair<const TCHAR*, ENodeEnabledState>(TEXT("Disabled"), ENodeEnabledState::Disabled),
				TPair<const TCHAR*, ENodeEnabledState>(TEXT("DevelopmentOnly"), ENodeEnabledState::DevelopmentOnly) })
			{
				// Each state starts from a fresh child; the Blueprints share their package names.
				Temp.Release();
				UBlueprint* Child = MakeChildWithGhostOverride(Temp, *this);
				if (!Child)
				{
					return;
				}
				const FString Doc = FString::Printf(TEXT("(event `self.ReceiveBeginPlay` :!enabledstate %s\n  (`KismetSystemLibrary.PrintString` \"hi\"))\n"), State.Key);
				const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Child, Doc, GraphScope());
				if (!TestFalse(FString::Printf(TEXT("%s: the write succeeds (got: %s)"), State.Key, Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError()))
				{
					continue;
				}
				const TArray<UK2Node_Event*> Events = EventsOf(*Child).FilterByPredicate([](const UK2Node_Event* Event)
				{
					return Event->EventReference.GetMemberName() == FName(TEXT("ReceiveBeginPlay"));
				});
				if (TestEqual(FString::Printf(TEXT("%s: one BeginPlay event"), State.Key), Events.Num(), 1))
				{
					TestEqual(FString::Printf(TEXT("%s: the event takes the spelled state"), State.Key), Events[0]->GetDesiredEnabledState(), State.Value);
					TestFalse(FString::Printf(TEXT("%s: the event is no longer a placeholder"), State.Key), Events[0]->IsAutomaticallyPlacedGhostNode());
					TestTrue(FString::Printf(TEXT("%s: the placeholder's comment is cleared"), State.Key), Events[0]->NodeComment.IsEmpty());
				}
				TestEqual(FString::Printf(TEXT("%s: no node calls the parent's BeginPlay"), State.Key), CallParentCount(*Child), 0);
				const FString Read = ReadEventGraph(*this, *Child);
				TestEqual(FString::Printf(TEXT("%s: the read spells the written text"), State.Key), Read, Doc);
				const TValueOrError<FGraphDslResult, FGraphDslError> Again = WriteDoc(*Child, Read, GraphScope());
				if (TestFalse(FString::Printf(TEXT("%s: the second write succeeds"), State.Key), Again.HasError()))
				{
					TestEqual(FString::Printf(TEXT("%s: a second round trip is stable"), State.Key), ReadEventGraph(*this, *Child), Doc);
				}
			}
		});

		It(TEXT("writing an event with parameters deletes its placeholder parent call"), [this]()
		{
			// The parent call is linked through DeltaSeconds as well as exec, and wiring the body enables linked placeholders.
			UBlueprint* Child = MakeChildWithGhostOverride(Temp, *this, TEXT("ReceiveTick"));
			if (!Child)
			{
				return;
			}
			const FString Doc = TEXT("(event `self.ReceiveTick`\n  (`KismetSystemLibrary.PrintString` \"hi\"))\n");
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Child, Doc, GraphScope());
			if (TestFalse(FString::Printf(TEXT("the write succeeds (got: %s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError()))
			{
				TestEqual(TEXT("no node calls the parent's Tick"), CallParentCount(*Child), 0);
			}
		});

		It(TEXT("a body that reads the placeholder's parameter still deletes its parent call"), [this]()
		{
			// Wiring DeltaSeconds converts the placeholder, and through its links the parent call, into real nodes.
			UBlueprint* Child = MakeChildWithGhostOverride(Temp, *this, TEXT("ReceiveTick"));
			if (!Child)
			{
				return;
			}
			const FString Doc = TEXT("(event `self.ReceiveTick`\n  (`self.SetActorTickInterval` DeltaSeconds))\n");
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Child, Doc, GraphScope());
			if (TestFalse(FString::Printf(TEXT("the write succeeds (got: %s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError()))
			{
				TestEqual(TEXT("no node calls the parent's Tick"), CallParentCount(*Child), 0);
			}
		});

		It(TEXT("a failed write keeps an existing entry's enabled state"), [this]()
		{
			UBlueprint* Blueprint = Temp.Make(TEXT("DslGhosts"), TEXT("EntryRollback"));
			if (!TestFalse(TEXT("the entry is written"), WriteDoc(*Blueprint, TEXT("(event `DslKeep`)\n"), GraphScope()).HasError()))
			{
				return;
			}
			const FString Doc = TEXT(
				"(event `DslKeep` :!enabledstate Disabled)\n"
				"\n"
				"(event `DslBroken`\n"
				"  (goto _nowhere))\n");
			TestTrue(TEXT("the write is refused"), WriteDoc(*Blueprint, Doc, GraphScope()).HasError());
			const TArray<UK2Node_Event*> Kept = EventsOf(*Blueprint).FilterByPredicate([](const UK2Node_Event* Event)
			{
				return Event->CustomFunctionName == FName(TEXT("DslKeep"));
			});
			if (TestEqual(TEXT("one DslKeep event"), Kept.Num(), 1))
			{
				TestEqual(TEXT("it is still enabled"), Kept[0]->GetDesiredEnabledState(), ENodeEnabledState::Enabled);
			}
		});

		It(TEXT("undoing a write restores an entry's enabled state"), [this]()
		{
			UBlueprint* Blueprint = Temp.Make(TEXT("DslGhosts"), TEXT("EntryUndo"));
			if (!TestFalse(TEXT("the entry is written"), WriteDoc(*Blueprint, TEXT("(event `DslKeep`)\n"), GraphScope()).HasError())
				|| !TestFalse(TEXT("the disabled entry is written"), WriteDoc(*Blueprint, TEXT("(event `DslKeep` :!enabledstate Disabled)\n"), GraphScope()).HasError())
				|| !TestNotNull(TEXT("the editor"), GEditor))
			{
				return;
			}
			GEditor->UndoTransaction();
			const TArray<UK2Node_Event*> Kept = EventsOf(*Blueprint).FilterByPredicate([](const UK2Node_Event* Event)
			{
				return Event->CustomFunctionName == FName(TEXT("DslKeep"));
			});
			if (TestEqual(TEXT("one DslKeep event"), Kept.Num(), 1))
			{
				TestEqual(TEXT("it is enabled again"), Kept[0]->GetDesiredEnabledState(), ENodeEnabledState::Enabled);
			}
		});

		It(TEXT("a full write that omits ghosts keeps them"), [this]()
		{
			UBlueprint* Blueprint = Temp.MakeWithDefaultEvents(TEXT("DslGhosts"), TEXT("Omitted"));
			const int32 GhostsBefore = GhostNodeCount(*Blueprint);
			if (!TestTrue(TEXT("the editor placed disabled events"), GhostsBefore > 0))
			{
				return;
			}
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Blueprint, TEXT("(event `DslCustom`)\n"), GraphScope());
			if (!TestFalse(FString::Printf(TEXT("the write succeeds (got: %s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError()))
			{
				return;
			}
			TestEqual(TEXT("every placeholder is still a placeholder"), GhostNodeCount(*Blueprint), GhostsBefore);
		});

		It(TEXT("a failed write leaves a claimed ghost intact"), [this]()
		{
			UBlueprint* Child = MakeChildWithGhostOverride(Temp, *this);
			if (!Child)
			{
				return;
			}
			const int32 GhostsBefore = GhostNodeCount(*Child);
			const int32 ParentCallsBefore = CallParentCount(*Child);
			const FString Doc = TEXT(
				"(event `self.ReceiveBeginPlay`\n"
				"  (`KismetSystemLibrary.PrintString` \"hi\"))\n"
				"\n"
				"(event `DslBroken`\n"
				"  (goto _nowhere))\n");
			TestTrue(TEXT("the write is refused"), WriteDoc(*Child, Doc, GraphScope()).HasError());
			TestEqual(TEXT("both placeholders are still there"), GhostNodeCount(*Child), GhostsBefore);
			TestEqual(TEXT("the placeholder parent call is still there"), CallParentCount(*Child), ParentCallsBefore);
			const TArray<UK2Node_Event*> BeginPlays = EventsOf(*Child).FilterByPredicate([](const UK2Node_Event* Event)
			{
				return Event->EventReference.GetMemberName() == FName(TEXT("ReceiveBeginPlay"));
			});
			if (TestEqual(TEXT("one BeginPlay event"), BeginPlays.Num(), 1))
			{
				TestTrue(TEXT("it is still a placeholder"), BeginPlays[0]->IsAutomaticallyPlacedGhostNode());
			}
		});

		It(TEXT("a ghost linked to a non-ghost reads its disabled state"), [this]()
		{
			UBlueprint* Child = MakeChildWithGhostOverride(Temp, *this);
			if (!Child)
			{
				return;
			}
			for (UEdGraphNode* Node : PageNodes(*Child))
			{
				if (Node->IsA<UK2Node_CallParentFunction>())
				{
					Node->SetEnabledState(ENodeEnabledState::Enabled, /*bUserAction*/ true);
				}
			}
			const FString Text = ReadEventGraph(*this, *Child);
			TestTrue(FString::Printf(TEXT("the read spells the disabled event (got: %s)"), *Text),
				Text.Contains(TEXT("(event `self.ReceiveBeginPlay` :!enabledstate Disabled"), ESearchCase::CaseSensitive));
		});

		It(TEXT("a ghost entry written disabled becomes a user-set disabled node"), [this]()
		{
			UBlueprint* Blueprint = Temp.MakeWithDefaultEvents(TEXT("DslGhosts"), TEXT("SpelledDisabled"));
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Blueprint,
				TEXT("(event `self.ReceiveBeginPlay` :!enabledstate Disabled)\n"), GraphScope());
			if (!TestFalse(FString::Printf(TEXT("the write succeeds (got: %s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError()))
			{
				return;
			}
			const TArray<UK2Node_Event*> BeginPlays = EventsOf(*Blueprint).FilterByPredicate([](const UK2Node_Event* Event)
			{
				return Event->EventReference.GetMemberName() == FName(TEXT("ReceiveBeginPlay"));
			});
			if (TestEqual(TEXT("one BeginPlay event"), BeginPlays.Num(), 1))
			{
				TestEqual(TEXT("it is disabled"), BeginPlays[0]->GetDesiredEnabledState(), ENodeEnabledState::Disabled);
				TestTrue(TEXT("by the user"), BeginPlays[0]->HasUserSetTheEnabledState());
				TestFalse(TEXT("so it is not a placeholder"), BeginPlays[0]->IsAutomaticallyPlacedGhostNode());
			}
		});

		It(TEXT("an unknown enabled state on an entry head is refused"), [this]()
		{
			UBlueprint* Blueprint = Temp.Make(TEXT("DslGhosts"), TEXT("EntryUnknown"));
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Blueprint,
				TEXT("(event `DslUnknownState` :!enabledstate Off)\n"), GraphScope());
			if (TestTrue(TEXT("the write is refused"), Written.HasError()))
			{
				const FString Error = Written.GetError().FormatForModel();
				TestTrue(FString::Printf(TEXT("as malformed metadata (got: %s)"), *Error),
					TestKit::HasErrorCode(Error, BlueprintDsl::ErrorCodes::MalformedMeta));
			}
		});
	});
}
} // namespace BlueprintDslRoundTripMembersTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
