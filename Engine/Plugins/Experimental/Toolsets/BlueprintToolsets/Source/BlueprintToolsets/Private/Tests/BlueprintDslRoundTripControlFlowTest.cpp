// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslTestFixture.h"
#include "BlueprintDslShared.h"

#include "GameFramework/Pawn.h"
#include "GameplayTagContainer.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_Event.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_ForEachElementInEnum.h"
#include "K2Node_GetNumEnumEntries.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_Switch.h"
#include "K2Node_SwitchEnum.h"
#include "K2Node_SwitchInteger.h"
#include "GameplayTagsManager.h"

namespace BlueprintDslTest
{
	/** Tag-switch case pins import their tags through the tag manager, which refuses unregistered
	 *  names. The tag registers at runtime; an editor module may not define a native tag. */
	void AddTagVariable(UBlueprint& Blueprint, const TCHAR* VariableName)
	{
		UGameplayTagsManager::Get().AddNativeGameplayTag(FName(TEXT("BlueprintDsl.Test.SwitchA")));
		AddVariable(Blueprint, VariableName, StructType(FGameplayTag::StaticStruct()));
	}

	// A macro whose non-default exec inputs (Open, Close, Toggle) give :!via a real target.
	constexpr const TCHAR* GateType = TEXT("/Engine/EditorBlueprintResources/StandardMacros.Gate");

	// Whether From's then pin links straight to To's exec input.
	bool ExecLinksTo(const UEdGraphNode* From, const UEdGraphNode* To)
	{
		const UEdGraphPin* OutPin = From ? From->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output) : nullptr;
		const UEdGraphPin* InPin = To ? To->FindPin(UEdGraphSchema_K2::PN_Execute, EGPD_Input) : nullptr;
		return OutPin && InPin && OutPin->LinkedTo.Contains(InPin);
	}

	// The nodes of TNode in the named function graph.
	template <typename TNode>
	TArray<TNode*> FunctionNodesOf(UBlueprint& Blueprint, const TCHAR* FunctionName)
	{
		TArray<TNode*> Found;
		if (UEdGraph* Graph = FindFunctionGraph(Blueprint, FunctionName))
		{
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				if (TNode* Typed = Cast<TNode>(Node))
				{
					Found.Add(Typed);
				}
			}
		}
		return Found;
	}

	// The one call to FunctionName in the named function graph, or null.
	UK2Node_CallFunction* SoleCallIn(UBlueprint& Blueprint, const TCHAR* GraphName, const TCHAR* FunctionName)
	{
		const TArray<UK2Node_CallFunction*> Calls = FunctionNodesOf<UK2Node_CallFunction>(Blueprint, GraphName).FilterByPredicate(
			[FunctionName](const UK2Node_CallFunction* Call) { return Call->FunctionReference.GetMemberName() == FName(FunctionName); });
		return Calls.Num() == 1 ? Calls[0] : nullptr;
	}
}

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslRoundTripControlFlowTestScope
{

using namespace BlueprintDslTest;
using namespace UE::GraphDsl;

// Round trips for branches, loops, switches, continuations, gotos, labels, and timelines.
BEGIN_DEFINE_SPEC(FBlueprintDslRoundTripControlFlowSpec, "GraphDsl.Blueprint.RoundTrip.ControlFlow", BlueprintDslTest::SpecFlags)
	FBlueprintFixtures Fixtures;
END_DEFINE_SPEC(FBlueprintDslRoundTripControlFlowSpec)

void FBlueprintDslRoundTripControlFlowSpec::Define()
{
	Describe(TEXT("ControlFlow"), [this]()
	{
		AfterEach([this]() { Fixtures.Release(); });

		FRoundTrip RoundTrip = MakeRoundTrip(Fixtures);

		const auto WholeGraph = [](UBlueprint& Blueprint) { ClearEventGraphs(Blueprint); };
		const auto WithTimeline = [](UBlueprint& Blueprint) { ClearEventGraphs(Blueprint); AddTimelineNode(Blueprint, TEXT("TL")); };
		const auto WithBounds = [](UBlueprint& Blueprint) { AddBoundsFunction(Blueprint); };
		const auto WithIntFunction = [](UBlueprint& Blueprint)
		{
			AddOwnFunction(Blueprint, TEXT("DslPick"), TEXT("Test"), {}, { { TEXT("Out"), IntType() } });
		};
		// Own Blueprint functions are impure, so a return reading DslImpureInt has a call to chain first.
		const auto WithImpureInt = [](UBlueprint& Blueprint)
		{
			AddVariable(Blueprint, TEXT("DslFlag"), BoolType());
			AddOwnFunction(Blueprint, TEXT("DslImpureInt"), TEXT("Test"), {}, { { TEXT("Out"), IntType() } });
			AddOwnFunction(Blueprint, TEXT("DslPick"), TEXT("Test"), {}, { { TEXT("Out"), IntType() } });
		};
		const auto WithNoOutputFunction = [](UBlueprint& Blueprint) { AddOwnFunction(Blueprint, TEXT("DslNoOut"), TEXT("Test")); };
		const auto WithFlag = [](UBlueprint& Blueprint) { AddVariable(Blueprint, TEXT("DslFlag"), BoolType()); };
		const auto WithTarget = [](UBlueprint& Blueprint) { AddVariable(Blueprint, TEXT("DslTarget"), ObjectType(AActor::StaticClass())); };
		// Is Valid / Is Not Valid exec outputs and no data output.
		const FString IsValidMacro = FString(UE::BlueprintGraph::StandardMacrosLibraryPath) + UE::BlueprintReferences::MemberSeparator + TEXT("IsValid");

		RoundTrip.RoundTripCases = {
			// Branches.
			{ TEXT("if with else"), TEXT(
				"(event `DslIfElse`\n"
				"  (if true\n"
				"    (`KismetSystemLibrary.PrintString` \"a\")\n"
				"    (else\n"
				"      (`KismetSystemLibrary.PrintString` \"b\"))))\n"), true, {}, {}, EntryScope(TEXT("DslIfElse")) },

			{ TEXT("an elif chain with a final else"), TEXT(
				"(event `DslElif`\n"
				"  (if true\n"
				"    (`KismetSystemLibrary.PrintString` \"a\")\n"
				"    (elif false\n"
				"      (`KismetSystemLibrary.PrintString` \"b\")\n"
				"      (else\n"
				"        (`KismetSystemLibrary.PrintString` \"c\")))))\n"), true, {}, {}, EntryScope(TEXT("DslElif")) },

			// An empty then arm reads back as the inverted condition around the else arm.
			{ TEXT("an inverted condition around the only arm"), TEXT(
				"(event `DslFlip`\n"
				"  (if (not true)\n"
				"    (`KismetSystemLibrary.PrintString` \"cool\")))\n"), true, {}, {}, EntryScope(TEXT("DslFlip")) },

			{ TEXT("a shared statement after both arms"), TEXT(
				"(event `DslJoin`\n"
				"  (if true\n"
				"    (`KismetSystemLibrary.PrintString` \"then\")\n"
				"    (else\n"
				"      (`KismetSystemLibrary.PrintString` \"else\")))\n"
				"  (`KismetSystemLibrary.PrintString` \"end\"))\n"), true, {}, {}, EntryScope(TEXT("DslJoin")) },

			{ TEXT("an authored empty else placeholder canonicalizing away"), TEXT(
				"(event `DslEmptyElse`\n"
				"  (if false\n"
				"    (`KismetSystemLibrary.PrintString` \"a\")\n"
				"    (else\n"
				"      _)))\n"), true, {}, {}, EntryScope(TEXT("DslEmptyElse")), TEXT(
				"(event `DslEmptyElse`\n"
				"  (if false\n"
				"    (`KismetSystemLibrary.PrintString` \"a\")))\n") },

			// A bind made inside an arm stays readable after the join.
			{ TEXT("an arm bind read past the join"), TEXT(
				"(event `DslArmBind`\n"
				"  (if true\n"
				"    (bind _origin (`self.DslBounds`)))\n"
				"  (`self.K2_SetActorLocation` _origin))\n"), true, WithBounds, {}, EntryScope(TEXT("DslArmBind")) },

			// Loops.
			{ TEXT("while with an operator condition"), TEXT(
				"(event `DslWhile`\n"
				"  (while (< 1 2)\n"
				"    (`KismetSystemLibrary.PrintString` \"again\")))\n"), true, {}, {}, EntryScope(TEXT("DslWhile")) },

			{ TEXT("the empty loop body placeholder"), TEXT(
				"(event `DslEmptyWhile`\n"
				"  (while true\n"
				"    _))\n"), true, {}, {}, EntryScope(TEXT("DslEmptyWhile")) },

			{ TEXT("a for range with break"), TEXT(
				"(event `DslForBreak`\n"
				"  (for _ (range 5)\n"
				"    (`KismetSystemLibrary.PrintString` \"once\")\n"
				"    (break)))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					const UK2Node_MacroInstance* Loop = SoleNode<UK2Node_MacroInstance>(Test, *Result.Asset);
					Test.TestTrue(TEXT("the loop takes the break-capable macro"),
						Loop && Loop->GetMacroGraph() && Loop->GetMacroGraph()->GetFName() == FName(TEXT("ForLoopWithBreak")));
				},
				EntryScope(TEXT("DslForBreak")) },

			{ TEXT("a nonzero-start range"), TEXT(
				"(event `DslRange`\n"
				"  (for _ (range 2 10)\n"
				"    (`KismetSystemLibrary.PrintString` \"x\")))\n"), true, {}, {}, EntryScope(TEXT("DslRange")) },

			{ TEXT("a conditional break inside a loop arm"), TEXT(
				"(event `DslCondBreak`\n"
				"  (for _ (range 5)\n"
				"    (if true\n"
				"      (break))))\n"), true, {}, {}, EntryScope(TEXT("DslCondBreak")) },

			// The inner loop's break must not upgrade the outer loop to the break-capable macro.
			{ TEXT("an inner break leaving the outer loop plain"), TEXT(
				"(event `DslNestedBreak`\n"
				"  (for _ (range 2)\n"
				"    (for _ (range 3)\n"
				"      (`KismetSystemLibrary.PrintString` \"inner\")\n"
				"      (break))\n"
				"    (`KismetSystemLibrary.PrintString` \"outer\")))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					int32 Plain = 0;
					int32 Breakable = 0;
					for (UEdGraphNode* Node : PageNodes(*Result.Asset))
					{
						const UK2Node_MacroInstance* Loop = Cast<UK2Node_MacroInstance>(Node);
						const UEdGraph* Macro = Loop ? Loop->GetMacroGraph() : nullptr;
						Plain += Macro && Macro->GetFName() == FName(TEXT("ForLoop"));
						Breakable += Macro && Macro->GetFName() == FName(TEXT("ForLoopWithBreak"));
					}
					Test.TestEqual(TEXT("only the inner loop takes the break variant"), Breakable, 1);
					Test.TestEqual(TEXT("the outer loop stays a plain ForLoop"), Plain, 1);
				},
				EntryScope(TEXT("DslNestedBreak")) },

			{ TEXT("a for-each loop binding the element and index pair"), TEXT(
				"(event `DslForIndex`\n"
				"  (for (_ _array_index) (`self.GetAttachedActors` true)\n"
				"    (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_IntToString` _array_index))))\n"), true, {}, {},
				EntryScope(TEXT("DslForIndex")) },

			{ TEXT("a post-loop read of the loop index"), TEXT(
				"(event `DslLoopIndexAfter`\n"
				"  (for _index (range 1)\n"
				"    _)\n"
				"  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_IntToString` (stale _index))))\n"), true, {}, {},
				EntryScope(TEXT("DslLoopIndexAfter")) },

			{ TEXT("a switch whose first case breaks the loop"), TEXT(
				"(event `DslSwitchBreak`\n"
				"  (for _index (range 5)\n"
				"    (switch `int` _index\n"
				"      (:`0`\n"
				"        (break))\n"
				"      (:`1`\n"
				"        (`KismetSystemLibrary.PrintString` \"a\"))\n"
				"      (:`2`\n"
				"        (`KismetSystemLibrary.PrintString` \"b\")))\n"
				"    (`KismetSystemLibrary.PrintString` \"j\")))\n"), true, {}, {}, EntryScope(TEXT("DslSwitchBreak")) },

			// The while has no Break input, so the inner break belongs to the for.
			{ TEXT("a break in a for nested in a while"), TEXT(
				"(event `DslWhileFor`\n"
				"  (while (`self.DslFlag`)\n"
				"    (for _ (range 3)\n"
				"      (`KismetSystemLibrary.PrintString` \"once\")\n"
				"      (break))))\n"), true, WithFlag,
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					const UK2Node_MacroInstance* ForLoop = nullptr;
					for (UEdGraphNode* Node : PageNodes(*Result.Asset))
					{
						const UK2Node_MacroInstance* Loop = Cast<UK2Node_MacroInstance>(Node);
						if (Loop && Loop->GetMacroGraph() && Loop->GetMacroGraph()->GetFName() == FName(TEXT("ForLoopWithBreak")))
						{
							ForLoop = Loop;
						}
					}
					const UEdGraphPin* BreakPin = ForLoop ? ForLoop->FindPin(TEXT("Break"), EGPD_Input) : nullptr;
					if (Test.TestNotNull(TEXT("the for takes the break-capable macro"), BreakPin) && BreakPin)
					{
						Test.TestEqual(TEXT("the for's Break is wired"), BreakPin->LinkedTo.Num(), 1);
					}
				},
				EntryScope(TEXT("DslWhileFor")) },

			// Switches. Cases print in pin order, and the Default pin comes first on every switch node.
			{ TEXT("an int switch with grown case and default"), TEXT(
				"(event `DslSwitchInt`\n"
				"  (switch `int` 1\n"
				"    (:`Default`\n"
				"      (`KismetSystemLibrary.PrintString` \"other\"))\n"
				"    (:`0`\n"
				"      (`KismetSystemLibrary.PrintString` \"zero\"))\n"
				"    (:`1`\n"
				"      (`KismetSystemLibrary.PrintString` \"one\"))))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					SoleNode<UK2Node_SwitchInteger>(Test, *Result.Asset);
				},
				EntryScope(TEXT("DslSwitchInt")) },

			{ TEXT("string and name switches with named cases"), TEXT(
				"(event `DslSwitchText`\n"
				"  (switch `string` \"a\"\n"
				"    (:`Default`\n"
				"      (`KismetSystemLibrary.PrintString` \"other\"))\n"
				"    (:`Red`\n"
				"      (`KismetSystemLibrary.PrintString` \"red\"))\n"
				"    (:`Blue`\n"
				"      (`KismetSystemLibrary.PrintString` \"blue\")))\n"
				"  (switch `name` \"n\"\n"
				"    (:`Alpha`\n"
				"      (`KismetSystemLibrary.PrintString` \"alpha\"))))\n"), true, {}, {}, EntryScope(TEXT("DslSwitchText")) },

			/** An override event names the function it implements; an enum switch names its enum
			 *  type. EndPlay's reason parameter exercises both spellings in one entry. */
			{ TEXT("an event override switching on its enum parameter"), TEXT(
				"(event `self.ReceiveEndPlay`\n"
				"  (params (EndPlayReason :type \"EEndPlayReason Enum\" :default \"Destroyed\"))\n"
				"  (switch `EEndPlayReason` EndPlayReason\n"
				"    (:`Destroyed`\n"
				"      (`KismetSystemLibrary.PrintString` \"gone\"))))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_SwitchEnum* Switch = SoleNode<UK2Node_SwitchEnum>(Test, *Result.Asset);
					if (!Switch)
					{
						return;
					}
					Test.TestTrue(TEXT("the switch wraps the reason enum"),
						Switch->GetEnum() != nullptr && Switch->GetEnum()->GetFName() == FName(TEXT("EEndPlayReason")));
					UK2Node_Event* Override = nullptr;
					for (UEdGraphNode* Node : PageNodes(*Result.Asset))
					{
						UK2Node_Event* Event = Cast<UK2Node_Event>(Node);
						if (Event && Event->EventReference.GetMemberName() == FName(TEXT("ReceiveEndPlay")))
						{
							Override = Event;
						}
					}
					Test.TestNotNull(TEXT("the EndPlay override exists"), Override);
				},
				EntryScope(TEXT("self.ReceiveEndPlay")) },

			/** A gameplay-tag switch names its selection type; its case pins are registered tag
			 *  names. The node class lives in GameplayTagsEditor, so identity checks stay on the
			 *  UK2Node_Switch base and the pin names. */
			{ TEXT("a gameplay tag switch spelled as its type"), TEXT(
				"(event `DslTagSwitch`\n"
				"  (switch `GameplayTag` (`self.DslTagVar`)\n"
				"    (:`Default`\n"
				"      (`KismetSystemLibrary.PrintString` \"other\"))\n"
				"    (:`BlueprintDsl.Test.SwitchA`\n"
				"      (`KismetSystemLibrary.PrintString` \"a\"))))\n"), true,
				[](UBlueprint& Blueprint) { AddTagVariable(Blueprint, TEXT("DslTagVar")); },
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_Switch* SwitchNode = SoleNode<UK2Node_Switch>(Test, *Result.Asset);
					if (!SwitchNode)
					{
						return;
					}
					Test.TestEqual(TEXT("the node is the gameplay-tag switch"),
						SwitchNode->GetClass()->GetName(), FString(TEXT("GameplayTagsK2Node_SwitchGameplayTag")));
					Test.TestNotNull(TEXT("the case pin carries the tag name"),
						SwitchNode->FindPin(FName(TEXT("BlueprintDsl.Test.SwitchA")), EGPD_Output));
				},
				EntryScope(TEXT("DslTagSwitch")) },

			/** The enum utilities are verbs over the enum reference, like the switch head. A
			 *  statement AFTER a continuation-carrying call joins its dangling arm ends (the
			 *  switch rule), so completion is spelled as an explicit then arm. */
			{ TEXT("enum count and foreach as verbs over the enum reference"), TEXT(
				"(event `DslEnumOps`\n"
				"  (foreach `EEndPlayReason` true\n"
				"    (:`LoopBody`\n"
				"      (`KismetSystemLibrary.PrintString` \"tick\"))\n"
				"    (:`then`\n"
				"      (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_IntToString` (enumcount `EEndPlayReason`))))))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_GetNumEnumEntries* CountNode = SoleNode<UK2Node_GetNumEnumEntries>(Test, *Result.Asset);
					UK2Node_ForEachElementInEnum* ForEachNode = SoleNode<UK2Node_ForEachElementInEnum>(Test, *Result.Asset);
					if (!CountNode || !ForEachNode)
					{
						return;
					}
					Test.TestEqual(TEXT("both nodes carry the enum"),
						FString::Printf(TEXT("%s, %s"), *GetNameSafe(CountNode->Enum), *GetNameSafe(ForEachNode->Enum)),
						TEXT("EEndPlayReason, EEndPlayReason"));
					const UEdGraphPin* ThenPin = ForEachNode->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output);
					if (Test.TestNotNull(TEXT("the Completed pin exists"), ThenPin))
					{
						Test.TestEqual(TEXT("the then arm wires Completed"), ThenPin->LinkedTo.Num(), 1);
					}
				},
				EntryScope(TEXT("DslEnumOps")) },

			// Continuations.
			{ TEXT("a dynamic cast statement with both exec continuations"), TEXT(
				"(event `DslCast`\n"
				"  (cast `Pawn` self\n"
				"    (:`then`\n"
				"      (`KismetSystemLibrary.PrintString` \"pawn\"))\n"
				"    (:`CastFailed`\n"
				"      (`KismetSystemLibrary.PrintString` \"not a pawn\"))))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_DynamicCast* CastNode = SoleNode<UK2Node_DynamicCast>(Test, *Result.Asset);
					if (!CastNode)
					{
						return;
					}
					Test.TestTrue(TEXT("the cast targets Pawn"), CastNode->TargetType == APawn::StaticClass());
					Test.TestFalse(TEXT("the cast stays impure"), CastNode->IsNodePure());
					// The engine names the result pin from the class's display name in the current language.
					Test.TestEqual(TEXT("visible cast outputs"),
						VisiblePinNames(*CastNode, EGPD_Output), TEXT("then, CastFailed, ") + CastResultPinName(APawn::StaticClass()));
					const UEdGraphPin* Success = CastNode->FindPin(FName(TEXT("bSuccess")), EGPD_Output);
					if (Test.TestNotNull(TEXT("the success pin exists"), Success))
					{
						Test.TestTrue(TEXT("the success pin is hidden while impure"), Success->bHidden);
					}
				},
				EntryScope(TEXT("DslCast")) },

			/** Without :!pure a bound cast stays the exec cast, as most assets have it: the bind
			 *  takes the typed value, the next statement runs on success, and failure is unwired. */
			{ TEXT("an exec cast with no failure branch"), TEXT(
				"(event `DslCast`\n"
				"  (bind _aspawn (cast `Pawn` (`self.DslTarget`)))\n"
				"  (`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetDisplayName` _aspawn)))\n"), true, WithTarget,
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_DynamicCast* CastNode = SoleNode<UK2Node_DynamicCast>(Test, *Result.Asset);
					if (!CastNode)
					{
						return;
					}
					Test.TestFalse(TEXT("the cast is the exec form"), CastNode->IsNodePure());
					const UEdGraphPin* Failed = CastNode->FindPin(FName(TEXT("CastFailed")), EGPD_Output);
					Test.TestTrue(TEXT("CastFailed exists and stays unwired"), Failed && Failed->LinkedTo.IsEmpty());
					const UEdGraphPin* Then = CastNode->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output);
					Test.TestTrue(TEXT("the print runs on success"), Then && Then->LinkedTo.Num() == 1);
				},
				EntryScope(TEXT("DslCast")) },

			{ TEXT("an exec cast with a failure branch"), TEXT(
				"(event `DslCast`\n"
				"  (cast `Pawn` (`self.DslTarget`)\n"
				"    (:`CastFailed`\n"
				"      (`KismetSystemLibrary.PrintString` \"not a pawn\"))))\n"), true, WithTarget,
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_DynamicCast* CastNode = SoleNode<UK2Node_DynamicCast>(Test, *Result.Asset);
					const UEdGraphPin* Failed = CastNode ? CastNode->FindPin(FName(TEXT("CastFailed")), EGPD_Output) : nullptr;
					Test.TestTrue(TEXT("the exec cast wires its failure branch"),
						CastNode && !CastNode->IsNodePure() && Failed && Failed->LinkedTo.Num() == 1);
				},
				EntryScope(TEXT("DslCast")) },

			/** Continuation output locals reserve their `_<pin>` names. The inner cast must
			 *  therefore retain its explicit bind instead of colliding with `_aspawn`. Both casts
			 *  read one self node, which stays spelled self. */
			{ TEXT("a bind nested inside a call that carries continuations"), TEXT(
				"(event `DslContNames`\n"
				"  (cast `Pawn` self\n"
				"    (:`then`\n"
				"      (bind _aspawn_2 (cast `Pawn` self))\n"
				"      (cast `Pawn` _aspawn_2))\n"
				"    (:`CastFailed`\n"
				"      (`KismetSystemLibrary.PrintString` \"no pawn\"))))\n"), true, {}, {}, EntryScope(TEXT("DslContNames")) },

			{ TEXT("continuations rejoining at a shared tail"), TEXT(
				"(event `DslContJoin`\n"
				"  (cast `Pawn` self\n"
				"    (:`then`\n"
				"      _)\n"
				"    (:`CastFailed`\n"
				"      (bind _origin (`self.DslBounds`))))\n"
				"  (`self.K2_SetActorLocation` _origin))\n"), true, WithBounds, {}, EntryScope(TEXT("DslContJoin")) },

			{ TEXT("multi-exec continuations on an async task"), TEXT(
				"(event `DslAsyncConts`\n"
				"  (`AsyncTaskDownloadImage.DownloadImage` \"http://x\"\n"
				"    (:`OnSuccess`\n"
				"      (`KismetSystemLibrary.PrintString` \"ok\"))\n"
				"    (:`OnFail`\n"
				"      (`KismetSystemLibrary.PrintString` \"fail\"))))\n"), true, {}, {}, EntryScope(TEXT("DslAsyncConts")) },

			{ TEXT("a sequence written through its class token"), TEXT(
				"(event `DslSequence`\n"
				"  (`|ExecutionSequence`\n"
				"    (:`then_0`\n"
				"      (`KismetSystemLibrary.PrintString` \"first\"))\n"
				"    (:`then_1`\n"
				"      (`KismetSystemLibrary.PrintString` \"second\"))))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					SoleNode<UK2Node_ExecutionSequence>(Test, *Result.Asset);
				},
				EntryScope(TEXT("DslSequence")) },

			// Sibling continuations share one binding scope, so an earlier arm's bind reads later.
			{ TEXT("an earlier continuation's bind read in a later sibling"), TEXT(
				"(event `DslSiblingBind`\n"
				"  (`|ExecutionSequence`\n"
				"    (:`then_0`\n"
				"      (bind _origin (`self.DslBounds`)))\n"
				"    (:`then_1`\n"
				"      (`self.K2_SetActorLocation` _origin))))\n"), true, WithBounds, {}, EntryScope(TEXT("DslSiblingBind")) },

			{ TEXT("a spaced exec pin name delimited in its continuation keyword"), TEXT(
				"(event `DslSpacedCont`\n"
				"  (`/Engine/EditorBlueprintResources/StandardMacros.IsValid` self\n"
				"    (:`Is Valid`\n"
				"      (`KismetSystemLibrary.PrintString` \"valid\"))))\n"), true, {}, {}, EntryScope(TEXT("DslSpacedCont")) },

			{ TEXT("a multi-exec macro as a statement with continuations"), FString::Printf(TEXT(
				"(event `DslMultiExec`\n"
				"  (`%s` self\n"
				"    (:`Is Valid`\n"
				"      (`KismetSystemLibrary.PrintString` \"valid\"))\n"
				"    (:`Is Not Valid`\n"
				"      (`KismetSystemLibrary.PrintString` \"not valid\"))))\n"), *IsValidMacro), true, {}, {}, EntryScope(TEXT("DslMultiExec")) },

			// Execution continuations turn a pure variable getter into a validated getter.
			{ TEXT("a validated get with then and else continuations"), TEXT(
				"(event `DslValidatedGet`\n"
				"  (bind _dslowner (`self.DslOwner`)\n"
				"    (:`then`\n"
				"      (`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetDisplayName` _dslowner)))\n"
				"    (:`else`)))\n"), true,
				[](UBlueprint& Blueprint) { AddObjectVariable(Blueprint, TEXT("DslOwner"), AActor::StaticClass(), false); },
				{}, EntryScope(TEXT("DslValidatedGet")) },

			// Returns inside continuation arms, each arm's return a self-contained form.
			{ TEXT("per-arm returns beside a placeholder rejoin"), TEXT(
				"(fn `DslPick`\n"
				"  (returns (Out :type Integer))\n"
				"  (switch `int` 2\n"
				"    (:`0`\n"
				"      _)\n"
				"    (:`1`\n"
				"      (return 2))\n"
				"    (:`2`\n"
				"      _)\n"
				"    (:`3`\n"
				"      (return 2)))\n"
				"  (return 1))\n"), true, WithIntFunction, {}, TEXT("DslPick") },

			// An exiting arm does not hide the join shared by the remaining live paths.
			{ TEXT("arms joining past a guard-clause return"), TEXT(
				"(fn `DslPick`\n"
				"  (returns (Out :type Integer))\n"
				"  (`|ExecutionSequence`\n"
				"    (:`then_0`\n"
				"      (if true\n"
				"        (return 1)\n"
				"        (else\n"
				"          _)))\n"
				"    (:`then_1`\n"
				"      _))\n"
				"  (return 0))\n"), true, WithIntFunction, {}, TEXT("DslPick") },

			// An impure value reads back bound by its own statement.
			{ TEXT("an impure call as a return value"), TEXT(
				"(fn `DslPick`\n"
				"  (returns (Out :type Integer))\n"
				"  (return (`self.DslImpureInt`)))\n"), true, WithImpureInt,
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_CallFunction* Call = SoleCallIn(*Result.Asset, TEXT("DslPick"), TEXT("DslImpureInt"));
					const TArray<UK2Node_FunctionEntry*> Entries = FunctionNodesOf<UK2Node_FunctionEntry>(*Result.Asset, TEXT("DslPick"));
					const TArray<UK2Node_FunctionResult*> Results = FunctionNodesOf<UK2Node_FunctionResult>(*Result.Asset, TEXT("DslPick"));
					if (!Test.TestNotNull(TEXT("the impure call exists"), Call)
						|| !Test.TestEqual(TEXT("one entry"), Entries.Num(), 1)
						|| !Test.TestEqual(TEXT("one result"), Results.Num(), 1))
					{
						return;
					}
					Test.TestFalse(TEXT("the call is impure"), Call->IsNodePure());
					Test.TestTrue(TEXT("the entry runs the call"), ExecLinksTo(Entries[0], Call));
					Test.TestTrue(TEXT("the call runs the result"), ExecLinksTo(Call, Results[0]));
				},
				TEXT("DslPick"), TEXT(
				"(fn `DslPick`\n"
				"  (returns (Out :type Integer))\n"
				"  (bind _out (`self.DslImpureInt`))\n"
				"  (return _out))\n") },

			// The exiting then arm reads back with the fall-through return as its else.
			{ TEXT("an impure call inside a return inside an if"), TEXT(
				"(fn `DslPick`\n"
				"  (returns (Out :type Integer))\n"
				"  (if (`self.DslFlag`)\n"
				"    (return (`self.DslImpureInt`)))\n"
				"  (return 0))\n"), true, WithImpureInt,
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					UK2Node_CallFunction* Call = SoleCallIn(*Result.Asset, TEXT("DslPick"), TEXT("DslImpureInt"));
					const TArray<UK2Node_IfThenElse*> Branches = FunctionNodesOf<UK2Node_IfThenElse>(*Result.Asset, TEXT("DslPick"));
					const TArray<UK2Node_FunctionResult*> Results = FunctionNodesOf<UK2Node_FunctionResult>(*Result.Asset, TEXT("DslPick"));
					if (!Test.TestNotNull(TEXT("the impure call exists"), Call)
						|| !Test.TestEqual(TEXT("one branch"), Branches.Num(), 1)
						|| !Test.TestEqual(TEXT("two results"), Results.Num(), 2))
					{
						return;
					}
					Test.TestTrue(TEXT("the then arm runs the call"), ExecLinksTo(Branches[0], Call));
					Test.TestTrue(TEXT("the call runs a result"),
						ExecLinksTo(Call, Results[0]) || ExecLinksTo(Call, Results[1]));
				},
				TEXT("DslPick"), TEXT(
				"(fn `DslPick`\n"
				"  (returns (Out :type Integer))\n"
				"  (if (`self.DslFlag`)\n"
				"    (bind _out (`self.DslImpureInt`))\n"
				"    (return _out)\n"
				"    (else\n"
				"      (return 0))))\n") },

			// With no result node a bare return is only an exec terminator, so it reads back as nothing.
			{ TEXT("a bare return in a function with no outputs"), TEXT(
				"(fn `DslNoOut`\n"
				"  (return))\n"), true, WithNoOutputFunction, {}, TEXT("DslNoOut"), TEXT(
				"(fn `DslNoOut`)\n") },

			// Gotos and labels. K2 refuses a node wired to itself, so the smallest cycle has two statements.
			{ TEXT("a goto cycle back to a labeled statement"), TEXT(
				"(event `DslGotoCycle`\n"
				"  (`KismetSystemLibrary.PrintString` \"tick\" :!label _label)\n"
				"  (`KismetSystemLibrary.PrintString` \"tock\")\n"
				"  (goto _label))\n"), true, {}, {}, EntryScope(TEXT("DslGotoCycle")) },

			{ TEXT("a conditional goto to an earlier statement"), TEXT(
				"(event `DslGotoBack`\n"
				"  (`KismetSystemLibrary.PrintString` \"a\" :!label _label)\n"
				"  (`KismetSystemLibrary.PrintString` \"b\")\n"
				"  (if true\n"
				"    (goto _label)))\n"), true, {}, {}, EntryScope(TEXT("DslGotoBack")) },

			{ TEXT("both branch arms converging on one goto"), TEXT(
				"(event `DslGotoShared`\n"
				"  (`KismetSystemLibrary.PrintString` \"tail\" :!label _label)\n"
				"  (if true\n"
				"    _)\n"
				"  (goto _label))\n"), true, {}, {}, EntryScope(TEXT("DslGotoShared")) },

			{ TEXT("a label on a control statement's signature line"), TEXT(
				"(event `DslGotoIf`\n"
				"  (if true :!label _label\n"
				"    (`KismetSystemLibrary.PrintString` \"again\")\n"
				"    (goto _label)))\n"), true, {}, {}, EntryScope(TEXT("DslGotoIf")) },

			// The nearer join emits normally; the farther convergence becomes a goto.
			{ TEXT("a three-arm statement's staggered second join as a goto"), TEXT(
				"(event `DslStaggered`\n"
				"  (switch `int` 0\n"
				"    (:`0`\n"
				"      (`KismetSystemLibrary.PrintString` \"a\"))\n"
				"    (:`1`\n"
				"      (`KismetSystemLibrary.PrintString` \"b\"))\n"
				"    (:`2`\n"
				"      (`KismetSystemLibrary.PrintString` \"j2\" :!label _label)))\n"
				"  (`KismetSystemLibrary.PrintString` \"j1\")\n"
				"  (goto _label))\n"), true, {}, {}, EntryScope(TEXT("DslStaggered")) },

			// The body claims the shared chain; the completed flow re-enters it through a goto.
			{ TEXT("a loop body escaping into the completed chain"), TEXT(
				"(event `DslEscape`\n"
				"  (for _ (range 5)\n"
				"    (`KismetSystemLibrary.PrintString` \"a\")\n"
				"    (`KismetSystemLibrary.PrintString` \"b\" :!label _label))\n"
				"  (goto _label))\n"), true, {}, {}, EntryScope(TEXT("DslEscape")) },

			/** Both arms of the outer if reach "u" and "d" equally soon, and the join is whichever the
			 *  inner Branch's first wire names. A flipped if writes back with the same wires, so each
			 *  write reads the same join. */
			{ TEXT("a flipped if keeping the join it was read with"), TEXT(
				"(event `DslFlipJoin`\n"
				"  (if (`KismetMathLibrary.RandomBool`)\n"
				"    (if (not (`KismetMathLibrary.RandomBool`))\n"
				"      (`KismetSystemLibrary.PrintString` \"d\" :!label _label))\n"
				"    (else\n"
				"      (`KismetSystemLibrary.PrintString` \"e\")\n"
				"      (if (not (`KismetMathLibrary.RandomBool`))\n"
				"        (goto _label))))\n"
				"  (`KismetSystemLibrary.PrintString` \"u\"))\n"), true, {}, {}, EntryScope(TEXT("DslFlipJoin")) },

			/** Labels number in first-goto order and stay distinct within one entry. Two goto leaves
			 *  print as the if's two arms. */
			{ TEXT("two labels in one entry"), TEXT(
				"(event `DslLabels`\n"
				"  (`KismetSystemLibrary.PrintString` \"a\" :!label _label)\n"
				"  (`KismetSystemLibrary.PrintString` \"b\" :!label _label_2)\n"
				"  (if (`KismetMathLibrary.RandomBool`)\n"
				"    (goto _label))\n"
				"  (goto _label_2))\n"), true, {}, {}, EntryScope(TEXT("DslLabels")), TEXT(
				"(event `DslLabels`\n"
				"  (`KismetSystemLibrary.PrintString` \"a\" :!label _label)\n"
				"  (`KismetSystemLibrary.PrintString` \"b\" :!label _label_2)\n"
				"  (if (`KismetMathLibrary.RandomBool`)\n"
				"    (goto _label)\n"
				"    (else\n"
				"      (goto _label_2))))\n") },

			/** A node has one statement. A second entry reaching it enters through a goto, and the
			 *  label is unique within the graph. */
			{ TEXT("a node shared by two entries"), TEXT(
				"(event `DslShared`\n"
				"  (`KismetSystemLibrary.PrintString` \"x\" :!label _label))\n"
				"\n"
				"(event `DslSharedTwo`\n"
				"  (goto _label))\n"), true, WholeGraph,
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestEqual(TEXT("one print node serves both entries"), CountCallsTo(*Result.Asset, TEXT("PrintString")), 1);
				},
				GraphScope() },

			/** The second entry reaches the shared branch from an else. Two wires enter it, so the
			 *  else does not fold it into an elif; it spells as a goto like any claimed statement,
			 *  and the live arm continues after the if. */
			{ TEXT("a branch shared by two entries, reached from an else"), TEXT(
				"(event `DslShared`\n"
				"  (if true\n"
				"    (if true :!label _label\n"
				"      (`KismetSystemLibrary.PrintString` \"x\"))))\n"
				"\n"
				"(event `DslSharedTwo`\n"
				"  (if (not true)\n"
				"    (goto _label))\n"
				"  (`KismetSystemLibrary.PrintString` \"y\"))\n"), true, WholeGraph, {}, GraphScope() },

			/** Gate prints its true Start Closed default and continues through Exit. One branch reaches
			 *  Open and the other Enter; the pinned goto prevents Open from being rewired to Enter. */
			{ TEXT("a non-default arrival at a join as a pinned goto"), TEXT(
				"(event `DslGateOpen`\n"
				"  (if true\n"
				"    (goto _label :!via `Open`))\n"
				"  (`/Engine/EditorBlueprintResources/StandardMacros.Gate` true :!label _label))\n"), true, {}, {}, EntryScope(TEXT("DslGateOpen")) },

			// Nothing enters the default input, so the arrival that does owns the statement.
			{ TEXT("a statement entered only through a non-default input"), TEXT(
				"(event `DslGateOnlyOpen`\n"
				"  (if true\n"
				"    _)\n"
				"  (`/Engine/EditorBlueprintResources/StandardMacros.Gate` true :!via `Open`))\n"), true, {}, {}, EntryScope(TEXT("DslGateOnlyOpen")) },

			{ TEXT("a goto re-entering a non-default input"), TEXT(
				"(event `DslGateReenter`\n"
				"  (`/Engine/EditorBlueprintResources/StandardMacros.Gate` true :!label _label\n"
				"    (:`Exit`\n"
				"      (if true\n"
				"        (goto _label :!via `Open`)))))\n"), true, {}, {}, EntryScope(TEXT("DslGateReenter")) },

			// Both arms enter the claimed node's Open input: they meet there, so one goto follows the if.
			{ TEXT("two arms entering one non-default input canonicalized to a single goto"), TEXT(
				"(event `DslGateBoth`\n"
				"  (`/Engine/EditorBlueprintResources/StandardMacros.Gate` true :!label _label\n"
				"    (:`Exit`\n"
				"      (if true\n"
				"        (goto _label :!via `Open`)\n"
				"        (else\n"
				"          (goto _label :!via `Open`))))))\n"), true, {}, {}, EntryScope(TEXT("DslGateBoth")), TEXT(
				"(event `DslGateBoth`\n"
				"  (`/Engine/EditorBlueprintResources/StandardMacros.Gate` true :!label _label\n"
				"    (:`Exit`\n"
				"      (if true\n"
				"        _)\n"
				"      (goto _label :!via `Open`))))\n") },

			/** An expand-enum call entered only through Stop: the entering input owns the statement
			 *  and is written on it. A call led by an explicit target lists every argument. */
			{ TEXT("a call entered through a non-default exec input"), TEXT(
				"(event `DslStopOnly`\n"
				"  (`PlayerController.PlayDynamicForceFeedback` (`GameplayStatics.GetPlayerController` 0) 1.0 0.5 true true true true :!via `Stop`))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					for (UEdGraphNode* Node : PageNodes(*Result.Asset))
					{
						const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
						if (Call && Call->GetTargetFunction() && Call->GetTargetFunction()->GetFName() == FName(TEXT("PlayDynamicForceFeedback")))
						{
							const UEdGraphPin* Start = Call->FindPin(FName(TEXT("Start")), EGPD_Input);
							const UEdGraphPin* Stop = Call->FindPin(FName(TEXT("Stop")), EGPD_Input);
							Test.TestTrue(TEXT("Start stays unwired"), Start && Start->LinkedTo.IsEmpty());
							Test.TestTrue(TEXT("Stop carries the flow"), Stop && Stop->LinkedTo.Num() == 1);
						}
					}
				},
				EntryScope(TEXT("DslStopOnly")) },

			/** A flow from outside a loop's body into its Break input is a goto naming that input;
			 *  the loop takes its break-capable node even though its own body never breaks. */
			{ TEXT("a loop's Break input entered from another entry"), TEXT(
				"(event `DslScan`\n"
				"  (for _ (range 3) :!label _label\n"
				"    (`KismetSystemLibrary.PrintString` \"step\")))\n"
				"\n"
				"(event `DslAbort`\n"
				"  (goto _label :!via `Break`))\n"), true, WholeGraph,
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					const UK2Node_MacroInstance* Loop = SoleNode<UK2Node_MacroInstance>(Test, *Result.Asset);
					const UEdGraphPin* Break = Loop ? Loop->FindPin(FName(TEXT("Break")), EGPD_Input) : nullptr;
					Test.TestTrue(TEXT("the loop has a wired Break input"), Break && Break->LinkedTo.Num() == 1);
				},
				GraphScope() },

			// Timelines: one statement per timeline node, entered through the named input.
			{ TEXT("a timeline driven from two entries"), TEXT(
				"(event `DslFade`\n"
				"  (`Timeline|TL` :!label _label :!via `PlayFromStart`\n"
				"    (:`Update`\n"
				"      (`KismetSystemLibrary.PrintString` \"tick\"))))\n"
				"\n"
				"(event `DslFadeStop`\n"
				"  (goto _label :!via `Stop`))\n"), true, WithTimeline,
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					const UK2Node_Timeline* Timeline = SoleNode<UK2Node_Timeline>(Test, *Result.Asset);
					const UEdGraphPin* Play = Timeline ? Timeline->FindPin(FName(TEXT("Play")), EGPD_Input) : nullptr;
					const UEdGraphPin* Stop = Timeline ? Timeline->FindPin(FName(TEXT("Stop")), EGPD_Input) : nullptr;
					Test.TestTrue(TEXT("Play stays unwired"), Play && Play->LinkedTo.IsEmpty());
					Test.TestTrue(TEXT("Stop is entered from the second entry"), Stop && Stop->LinkedTo.Num() == 1);
				},
				GraphScope() },

			{ TEXT("a timeline with a keyword argument and both continuations"), TEXT(
				"(event `DslFadeFull`\n"
				"  (`Timeline|TL` :`NewTime` 2.0 :!via `PlayFromStart`\n"
				"    (:`Update`\n"
				"      (`KismetSystemLibrary.PrintString` \"tick\"))\n"
				"    (:`Finished`\n"
				"      (`KismetSystemLibrary.PrintString` \"done\"))))\n"), true, WithTimeline, {}, GraphScope() },

			// The goto arm is a leaf, so the statement's arm is the join and prints after the if.
			{ TEXT("branch arms toggling two timeline inputs"), TEXT(
				"(event `DslToggle`\n"
				"  (if (not true)\n"
				"    (goto _label :!via `ReverseFromEnd`))\n"
				"  (`Timeline|TL` :!label _label :!via `PlayFromStart`))\n"), true, WithTimeline, {}, GraphScope() },

			{ TEXT("two arms re-entering one timeline input canonicalized to a join"), TEXT(
				"(event `DslRearrive`\n"
				"  (if true\n"
				"    (`Timeline|TL` :!label _label)\n"
				"    (else\n"
				"      (goto _label))))\n"), true, WithTimeline, {}, GraphScope(), TEXT(
				"(event `DslRearrive`\n"
				"  (if true\n"
				"    _)\n"
				"  (`Timeline|TL`))\n") },

			{ TEXT("a branch arm rejoining a timeline's continuation target"), TEXT(
				"(event `DslTimelineJoin`\n"
				"  (if true\n"
				"    (`Timeline|TL`\n"
				"      (:`Update`\n"
				"        _)))\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), true, WithTimeline, {}, GraphScope() },

			{ TEXT("a timeline continuation rejoining the sibling arm's target"), TEXT(
				"(event `DslTimelineJoinFlipped`\n"
				"  (if (not true)\n"
				"    (`Timeline|TL`\n"
				"      (:`Update`\n"
				"        _)))\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), true, WithTimeline, {}, GraphScope() },
		};

		RoundTrip.RefusedCases = {
			// Gotos and labels.
			{ TEXT("a goto to an unknown label"), TEXT(
				"(event `DslBad`\n"
				"  (`KismetSystemLibrary.PrintString` \"x\")\n"
				"  (goto _nope))\n"), BlueprintDsl::ErrorCodes::GotoUnknownLabel, TEXT("_nope"), {}, EntryScope(TEXT("DslBad")) },

			{ TEXT("a label used twice across entries"), TEXT(
				"(event `DslBad`\n"
				"  (`KismetSystemLibrary.PrintString` \"a\" :!label _label))\n"
				"\n"
				"(event `DslBadTwo`\n"
				"  (`KismetSystemLibrary.PrintString` \"b\" :!label _label)\n"
				"  (goto _label))\n"), BlueprintDsl::ErrorCodes::DuplicateLabel, TEXT("_label"), WholeGraph, FString() },

			{ TEXT("a goto naming an exec input the node lacks"), TEXT(
				"(event `DslBad`\n"
				"  (`KismetSystemLibrary.PrintString` \"a\" :!label _label)\n"
				"  (goto _label :!via `Nope`))\n"), BlueprintDsl::ErrorCodes::GotoNoExecInput, TEXT("\"Nope\""), {}, EntryScope(TEXT("DslBad")) },

			{ TEXT("a goto with a bare pin instead of :!via"), TEXT(
				"(event `DslBad`\n"
				"  (`KismetSystemLibrary.PrintString` \"a\" :!label _label)\n"
				"  (goto _label `Open`))\n"), BlueprintDsl::ErrorCodes::MalformedGoto, TEXT(":!via"), {}, EntryScope(TEXT("DslBad")) },

			{ TEXT("a goto without a label"), TEXT(
				"(event `DslBad`\n"
				"  (`KismetSystemLibrary.PrintString` \"a\" :!label _label)\n"
				"  (goto))\n"), BlueprintDsl::ErrorCodes::MalformedGoto, FString(), {}, EntryScope(TEXT("DslBad")) },

			{ TEXT("a statement after a goto"), TEXT(
				"(event `DslBad`\n"
				"  (`KismetSystemLibrary.PrintString` \"a\" :!label _label)\n"
				"  (goto _label)\n"
				"  (`KismetSystemLibrary.PrintString` \"b\"))\n"), BlueprintDsl::ErrorCodes::UnreachableCode, FString(), {}, EntryScope(TEXT("DslBad")) },

			{ TEXT("a literal label"), TEXT(
				"(event `DslBad`\n"
				"  (`KismetSystemLibrary.PrintString` \"a\" :!label 5))\n"), BlueprintDsl::ErrorCodes::MalformedMeta, TEXT(":!label"), {}, EntryScope(TEXT("DslBad")) },

			// Call-form :!label pairs collapse in the meta map; only a control form can carry two.
			{ TEXT("two labels on one control form"), TEXT(
				"(event `DslBad`\n"
				"  (if true :!label _x :!label _y\n"
				"    (`KismetSystemLibrary.PrintString` \"a\")))\n"), BlueprintDsl::ErrorCodes::MalformedMeta, TEXT("more than one ':!label'"), {}, EntryScope(TEXT("DslBad")) },

			// Timelines.
			{ TEXT("a timeline the Blueprint lacks"), TEXT(
				"(event `DslBad`\n"
				"  (`Timeline|Nope`))\n"), BlueprintDsl::ErrorCodes::UnknownNodeType, TEXT("Timeline|Nope"), WithTimeline, FString() },

			{ TEXT("a timeline entered through an input it lacks"), TEXT(
				"(event `DslBad`\n"
				"  (`Timeline|TL` :!via `Sideways`))\n"), BlueprintDsl::ErrorCodes::UnknownArrivalPin, TEXT("\"Sideways\""), WithTimeline, FString() },

			{ TEXT("a second statement for one timeline"), TEXT(
				"(event `DslBad`\n"
				"  (`Timeline|TL`))\n"
				"\n"
				"(event `DslBadTwo`\n"
				"  (`Timeline|TL` :!via `Stop`))\n"), BlueprintDsl::ErrorCodes::AnchorRestated, TEXT(":!via"), WithTimeline, FString() },

			{ TEXT("a statement after a timeline"), TEXT(
				"(event `DslBad`\n"
				"  (`Timeline|TL`)\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), BlueprintDsl::ErrorCodes::UnreachableCode, FString(), WithTimeline, FString() },

			// Control-form shapes.
			{ TEXT("a for without an iterable"), TEXT(
				"(event `DslBad`\n"
				"  (for x))\n"), BlueprintDsl::ErrorCodes::MalformedFor, TEXT("variable and an iterable"), {}, EntryScope(TEXT("DslBad")) },

			{ TEXT("an element and index pair over a range"), TEXT(
				"(event `DslBad`\n"
				"  (for (e i) (range 3)\n"
				"    (`KismetSystemLibrary.PrintString` \"x\")))\n"), BlueprintDsl::ErrorCodes::MalformedFor, TEXT("(range ...)"), {}, EntryScope(TEXT("DslBad")) },

			{ TEXT("a range with three arguments"), TEXT(
				"(event `DslBad`\n"
				"  (for _ (range 0 5 2)\n"
				"    (`KismetSystemLibrary.PrintString` \"x\")))\n"), BlueprintDsl::ErrorCodes::MalformedRange, FString(), {}, EntryScope(TEXT("DslBad")) },

			{ TEXT("a switch without a selection"), TEXT(
				"(event `DslBad`\n"
				"  (switch `int`))\n"), BlueprintDsl::ErrorCodes::MalformedSwitch, FString(), {}, EntryScope(TEXT("DslBad")) },

			{ TEXT("duplicate switch case names"), TEXT(
				"(event `DslBad`\n"
				"  (switch `string` \"a\"\n"
				"    (:`Red`\n"
				"      (`KismetSystemLibrary.PrintString` \"x\"))\n"
				"    (:`red`\n"
				"      (`KismetSystemLibrary.PrintString` \"y\"))))\n"), BlueprintDsl::ErrorCodes::MalformedCase, TEXT("\"red\""), {}, EntryScope(TEXT("DslBad")) },

			{ TEXT("a break outside any loop"), TEXT(
				"(event `DslBad`\n"
				"  (break))\n"), BlueprintDsl::ErrorCodes::BreakOutsideLoop, FString(), {}, EntryScope(TEXT("DslBad")) },

			{ TEXT("a break inside a while"), TEXT(
				"(event `DslBad`\n"
				"  (while (`self.DslFlag`)\n"
				"    (break)))\n"), BlueprintDsl::ErrorCodes::BreakInWhile, TEXT("flag"), WithFlag, EntryScope(TEXT("DslBad")) },

			{ TEXT("a break inside a while nested in a for"), TEXT(
				"(event `DslBad`\n"
				"  (for _ (range 3)\n"
				"    (while (`self.DslFlag`)\n"
				"      (break))))\n"), BlueprintDsl::ErrorCodes::BreakInWhile, FString(), WithFlag, EntryScope(TEXT("DslBad")) },

			// The for's own break gives it a Break input the while body could otherwise reach.
			{ TEXT("a break inside a while nested in a breaking for"), TEXT(
				"(event `DslBad`\n"
				"  (for _ (range 3)\n"
				"    (while (`self.DslFlag`)\n"
				"      (break))\n"
				"    (break)))\n"), BlueprintDsl::ErrorCodes::BreakInWhile, FString(), WithFlag, EntryScope(TEXT("DslBad")) },

			{ TEXT("an exec-only macro used as a value"), FString::Printf(TEXT(
				"(event `DslBad`\n"
				"  (if (not (`%s` self))\n"
				"    (`KismetSystemLibrary.PrintString` \"x\")))\n"), *IsValidMacro),
				BlueprintDsl::ErrorCodes::ExecNodeAsValue, TEXT("no value"), {}, EntryScope(TEXT("DslBad")) },

			{ TEXT("an else that is not the last arm"), TEXT(
				"(event `DslBad`\n"
				"  (`KismetSystemLibrary.PrintString` \"x\")\n"
				"  (else (`KismetSystemLibrary.PrintString` \"y\")))\n"), BlueprintDsl::ErrorCodes::ElseNotLast, FString(), {}, EntryScope(TEXT("DslBad")) },

			{ TEXT("a positional argument after a continuation"), TEXT(
				"(event `DslBad`\n"
				"  (cast `Pawn` (:`then`\n"
				"      (`KismetSystemLibrary.PrintString` \"w\")) self))\n"), BlueprintDsl::ErrorCodes::PositionalAfterKeyword, FString(), {}, EntryScope(TEXT("DslBad")) },

			{ TEXT("a pure cast with a failure branch"), TEXT(
				"(event `DslBad`\n"
				"  (cast `Pawn` (`self.DslTarget`) :!pure true\n"
				"    (:`CastFailed`\n"
				"      (`KismetSystemLibrary.PrintString` \"x\"))))\n"), BlueprintDsl::ErrorCodes::CastPurityMismatch, TEXT("no exec pins"), WithTarget, EntryScope(TEXT("DslBad")) },

			{ TEXT("a return with values in a function that has no outputs"), TEXT(
				"(fn `DslNoOut`\n"
				"  (return 1))\n"), BlueprintDsl::ErrorCodes::ReturnCountMismatch, TEXT("has no return values"), WithNoOutputFunction, TEXT("DslNoOut") },

			{ TEXT("a return with values in an event graph"), TEXT(
				"(event `DslBad`\n"
				"  (return 1))\n"), BlueprintDsl::ErrorCodes::ReturnCountMismatch, TEXT("an event graph cannot return values"), {}, EntryScope(TEXT("DslBad")) },

			{ TEXT("a return with more values than the function has"), TEXT(
				"(fn `DslPick`\n"
				"  (return 1 2))\n"), BlueprintDsl::ErrorCodes::ReturnCountMismatch, FString(), WithIntFunction, TEXT("DslPick") },
		};

		RoundTrip.Register(*this);
	});
}
} // namespace BlueprintDslRoundTripControlFlowTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
