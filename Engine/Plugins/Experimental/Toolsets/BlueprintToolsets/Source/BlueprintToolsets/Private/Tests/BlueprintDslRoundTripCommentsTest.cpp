// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslTestFixture.h"
#include "BlueprintDslShared.h"

#include "EdGraphNode_Comment.h"

namespace BlueprintDslTest
{
	TArray<UEdGraphNode_Comment*> CommentBoxes(UBlueprint& Blueprint)
	{
		TArray<UEdGraphNode_Comment*> Boxes;
		for (UEdGraphNode* Node : PageNodes(Blueprint))
		{
			if (UEdGraphNode_Comment* Box = Cast<UEdGraphNode_Comment>(Node))
			{
				Boxes.Add(Box);
			}
		}
		return Boxes;
	}

	// The nodes a comment box registers as members, which the layout pass must preserve.
	TSet<UObject*> Members(const UEdGraphNode_Comment& Box)
	{
		TSet<UObject*> Result;
		for (UObject* Member : Box.GetNodesUnderComment())
		{
			Result.Add(Member);
		}
		return Result;
	}
}

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslRoundTripCommentsTestScope
{

using namespace BlueprintDslTest;
using namespace UE::GraphDsl;

// Round trips for comment boxes, node notes, positions, and advisory metadata.
BEGIN_DEFINE_SPEC(FBlueprintDslRoundTripCommentsSpec, "GraphDsl.Blueprint.RoundTrip.Comments", BlueprintDslTest::SpecFlags)
	FBlueprintFixtures Fixtures;
END_DEFINE_SPEC(FBlueprintDslRoundTripCommentsSpec)

void FBlueprintDslRoundTripCommentsSpec::Define()
{
	Describe(TEXT("Comments"), [this]()
	{
		AfterEach([this]() { Fixtures.Release(); });

		FRoundTrip RoundTrip = MakeRoundTrip(Fixtures);

		const auto NoWarnings = [](FAutomationTestBase& Test, const FCaseResult& Result)
		{
			Test.TestTrue(FString::Printf(TEXT("no warnings (got: %s)"), *FString::Join(Result.Warnings, TEXT(" | "))), Result.Warnings.IsEmpty());
		};

		RoundTrip.RoundTripCases = {
			// Boxes.
			{ TEXT("a colored comment box and a pinned node note"), TEXT(
				"(event `DslBoxed`\n"
				"  ;[0.2 0.5 1] Setup\n"
				"  (`KismetSystemLibrary.PrintString` \"a\")\n"
				"  (`KismetSystemLibrary.PrintString` \"b\" :!pinned true) ; check me\n"
				")\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					const TArray<UEdGraphNode_Comment*> Boxes = CommentBoxes(*Result.Asset);
					if (Test.TestEqual(TEXT("one comment box"), Boxes.Num(), 1))
					{
						Test.TestEqual(TEXT("the box carries the label"), Boxes[0]->NodeComment, FString(TEXT("Setup")));
						Test.TestEqual(TEXT("the box registers both statements"), Members(*Boxes[0]).Num(), 2);
					}
				},
				EntryScope(TEXT("DslBoxed")) },

			{ TEXT("a ';;' box nested inside its ';' parent"), TEXT(
				"(event `DslNested`\n"
				"  ; outer\n"
				"  (`KismetSystemLibrary.PrintString` \"a\")\n"
				"  ;; inner\n"
				"  (`KismetSystemLibrary.PrintString` \"b\"))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestEqual(TEXT("two comment boxes"), CommentBoxes(*Result.Asset).Num(), 2);
				},
				EntryScope(TEXT("DslNested")) },

			/** The layout pass rebuilds every box; sibling boxes must keep their own disjoint
			 *  registration through it. Every written node spawns at the origin, so creation rects
			 *  cannot tell siblings from nesting; registration is the only reliable signal. */
			{ TEXT("sibling comment boxes kept disjoint through layout"), TEXT(
				"(event `DslSiblings`\n"
				"  ; one\n"
				"  (`KismetSystemLibrary.PrintString` \"a1\")\n"
				"  (`KismetSystemLibrary.PrintString` \"a2\")\n"
				"  ; two\n"
				"  (`KismetSystemLibrary.PrintString` \"b1\")\n"
				"  (`KismetSystemLibrary.PrintString` \"b2\"))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					const TArray<UEdGraphNode_Comment*> Boxes = CommentBoxes(*Result.Asset);
					if (!Test.TestEqual(TEXT("two boxes survive the rebuild"), Boxes.Num(), 2))
					{
						return;
					}
					const TSet<UObject*> First = Members(*Boxes[0]);
					const TSet<UObject*> Second = Members(*Boxes[1]);
					Test.TestEqual(TEXT("the first box registers its own run"), First.Num(), 2);
					Test.TestEqual(TEXT("the second box registers its own run"), Second.Num(), 2);
					Test.TestEqual(TEXT("registrations stay disjoint"), First.Intersect(Second).Num(), 0);
				},
				EntryScope(TEXT("DslSiblings")) },

			// Boxes that hold only boxes lay out as one block around their children.
			{ TEXT("sibling boxes that hold only boxes kept apart"), TEXT(
				"(event `DslOuterSiblings`\n"
				"  ; one\n"
				"  ;; a\n"
				"  (`KismetSystemLibrary.PrintString` \"a\")\n"
				"  ;; b\n"
				"  (`KismetSystemLibrary.PrintString` \"b\")\n"
				"  ; two\n"
				"  ;; c\n"
				"  (`KismetSystemLibrary.PrintString` \"c\")\n"
				"  ;; d\n"
				"  (`KismetSystemLibrary.PrintString` \"d\"))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					TMap<FString, FIntRect> Rects;
					for (const UEdGraphNode_Comment* Box : CommentBoxes(*Result.Asset))
					{
						Rects.Add(Box->NodeComment, FIntRect(Box->NodePosX, Box->NodePosY,
							Box->NodePosX + Box->NodeWidth, Box->NodePosY + Box->NodeHeight));
					}
					if (!Test.TestEqual(TEXT("six boxes"), Rects.Num(), 6))
					{
						return;
					}
					const auto Inside = [&Rects](const TCHAR* Inner, const TCHAR* Outer)
					{
						return Rects[Outer].Min.ComponentMin(Rects[Inner].Min) == Rects[Outer].Min
							&& Rects[Outer].Max.ComponentMax(Rects[Inner].Max) == Rects[Outer].Max;
					};
					Test.TestFalse(TEXT("outer boxes do not overlap"), Rects[TEXT("one")].Intersect(Rects[TEXT("two")]));
					Test.TestTrue(TEXT("one contains a and b"), Inside(TEXT("a"), TEXT("one")) && Inside(TEXT("b"), TEXT("one")));
					Test.TestTrue(TEXT("two contains c and d"), Inside(TEXT("c"), TEXT("two")) && Inside(TEXT("d"), TEXT("two")));
				},
				EntryScope(TEXT("DslOuterSiblings")) },

			// A same-depth header inside a branch body ends the box on the branch.
			{ TEXT("a sibling box opened inside the body of a boxed branch"), TEXT(
				"(event `DslBodySibling`\n"
				"  ; outer\n"
				"  (if (`KismetMathLibrary.RandomBool`)\n"
				"    ; inner\n"
				"    (`KismetSystemLibrary.PrintString` \"b1\")\n"
				"    (`KismetSystemLibrary.PrintString` \"b2\")))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					const TArray<UEdGraphNode_Comment*> Boxes = CommentBoxes(*Result.Asset);
					if (!Test.TestEqual(TEXT("two boxes"), Boxes.Num(), 2))
					{
						return;
					}
					const int32 Inner = Boxes[0]->NodeComment == TEXT("inner") ? 0 : 1;
					const TSet<UObject*> InnerMembers = Members(*Boxes[Inner]);
					const TSet<UObject*> OuterMembers = Members(*Boxes[1 - Inner]);
					Test.TestEqual(TEXT("the inner box registers its two prints"), InnerMembers.Num(), 2);
					Test.TestEqual(TEXT("the outer box registers none of them"), OuterMembers.Intersect(InnerMembers).Num(), 0);
				},
				EntryScope(TEXT("DslBodySibling")) },

			{ TEXT("a signature-trailing comment opening the body's box"), TEXT(
				"(event `DslSigComment` ; setup\n"
				"  (`KismetSystemLibrary.PrintString` \"a\"))\n"), true, {}, {}, EntryScope(TEXT("DslSigComment")), TEXT(
				"(event `DslSigComment`\n"
				"  ; setup\n"
				"  (`KismetSystemLibrary.PrintString` \"a\"))\n") },

			// A box on the statement that reuses a timeline node still registers that node.
			{ TEXT("a comment box on a timeline statement"), TEXT(
				"(event `DslTimelineBox`\n"
				"  ; fade in\n"
				"  (`Timeline|TL` :!via `PlayFromStart`\n"
				"    (:`Update`\n"
				"      (`KismetSystemLibrary.PrintString` \"tick\"))))\n"), true,
				[](UBlueprint& Blueprint) { ClearEventGraphs(Blueprint); AddTimelineNode(Blueprint, TEXT("TL")); },
				{}, GraphScope() },

			// Notes.
			{ TEXT("a multi-line note through the \\n escape"), TEXT(
				"(event `DslMultiNote`\n"
				"  (`KismetSystemLibrary.PrintString` \"a\") ; line1\\nline2\n"
				")\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestEqual(TEXT("the note holds a real line break"), NoteOnCallTo(*Result.Asset, TEXT("PrintString")), FString(TEXT("line1\nline2")));
				},
				EntryScope(TEXT("DslMultiNote")) },

			{ TEXT("a note with quotes and backslashes escaped"), TEXT(
				"(event `DslEscapedNote`\n"
				"  (`KismetSystemLibrary.PrintString` \"x\" :!pinned true) ; watch \"this\"\\\\here\\nline2\n"
				")\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestEqual(TEXT("the note unescapes"), NoteOnCallTo(*Result.Asset, TEXT("PrintString")), FString(TEXT("watch \"this\"\\here\nline2")));
				},
				EntryScope(TEXT("DslEscapedNote")) },

			// Pure-node notes reach the graph but have no emitted DSL representation.
			{ TEXT("a trailing bind note attached to the call's live node"), TEXT(
				"(event `DslBindNote`\n"
				"  (bind _returnvalue (`KismetMathLibrary.MakeVector` 1.0 2.0 3.0)) ; the spot\n"
				"  (`self.K2_SetActorLocation` _returnvalue)\n"
				"  (`self.K2_SetActorLocation` _returnvalue))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestTrue(TEXT("no warnings"), Result.Warnings.IsEmpty());
					Test.TestEqual(TEXT("the note landed on the MakeVector node"), NoteOnCallTo(*Result.Asset, TEXT("MakeVector")), FString(TEXT("the spot")));
				},
				EntryScope(TEXT("DslBindNote")), TEXT(
				"(event `DslBindNote`\n"
				"  (bind _returnvalue (`KismetMathLibrary.MakeVector` 1.0 2.0 3.0))\n"
				"  (`self.K2_SetActorLocation` _returnvalue)\n"
				"  (`self.K2_SetActorLocation` _returnvalue))\n") },

			{ TEXT("a note on the call form's own trailing slot"), TEXT(
				"(event `DslCallSlotNote`\n"
				"  (bind _returnvalue (`KismetMathLibrary.MakeVector` 1.0 2.0 3.0) ; here\n"
				"  )\n"
				"  (`self.K2_SetActorLocation` _returnvalue)\n"
				"  (`self.K2_SetActorLocation` _returnvalue))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestTrue(TEXT("no warnings"), Result.Warnings.IsEmpty());
					Test.TestEqual(TEXT("the call-slot note applied"), NoteOnCallTo(*Result.Asset, TEXT("MakeVector")), FString(TEXT("here")));
				},
				EntryScope(TEXT("DslCallSlotNote")), TEXT(
				"(event `DslCallSlotNote`\n"
				"  (bind _returnvalue (`KismetMathLibrary.MakeVector` 1.0 2.0 3.0))\n"
				"  (`self.K2_SetActorLocation` _returnvalue)\n"
				"  (`self.K2_SetActorLocation` _returnvalue))\n") },

			{ TEXT("a note on a bind with exec continuations"), TEXT(
				"(event `DslContNote`\n"
				"  (bind _dslowner (`self.DslOwner`)\n"
				"    (:`then`\n"
				"      (`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetDisplayName` _dslowner)))\n"
				"    (:`else`)) ; watch\n"
				")\n"), true,
				[](UBlueprint& Blueprint) { AddObjectVariable(Blueprint, TEXT("DslOwner"), AActor::StaticClass(), false); },
				{}, EntryScope(TEXT("DslContNote")) },

			// Advisory metadata: the write warns and continues.
			{ TEXT("a malformed :!pos warned about and auto-placed"), TEXT(
				"(event `DslBadPos`\n"
				"  (`KismetSystemLibrary.PrintString` \"a\" :!pos (1 2)))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestEqual(TEXT("one warning"), Result.Warnings.Num(), 1);
					Test.TestTrue(TEXT("names :!pos"), Result.Warnings.Num() == 1 && Result.Warnings[0].Contains(TEXT(":!pos"), ESearchCase::CaseSensitive));
				},
				EntryScope(TEXT("DslBadPos")), TEXT(
				"(event `DslBadPos`\n"
				"  (`KismetSystemLibrary.PrintString` \"a\"))\n") },

			// Only comments attached to statement runs have a graph representation.
			{ TEXT("comments that label nothing warned about instead of dropped silently"), TEXT(
				"; player spawn handling\n"
				"(event `DslDropped`\n"
				"  (`KismetSystemLibrary.PrintString`\n"
				"    ; the message\n"
				"    \"hello\"))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestEqual(TEXT("two warnings"), Result.Warnings.Num(), 2);
					Test.TestTrue(TEXT("the entry comment is named"),
						Result.Warnings.Num() == 2 && Result.Warnings[0].Contains(TEXT("player spawn handling"), ESearchCase::CaseSensitive));
					Test.TestTrue(TEXT("the expression comment is named"),
						Result.Warnings.Num() == 2 && Result.Warnings[1].Contains(TEXT("the message"), ESearchCase::CaseSensitive));
				},
				EntryScope(TEXT("DslDropped")), TEXT(
				"(event `DslDropped`\n"
				"  (`KismetSystemLibrary.PrintString` \"hello\"))\n") },

			{ TEXT("a non-bool :!pinned warned about and unpinned"), TEXT(
				"(event `DslBadPinned`\n"
				"  (`KismetSystemLibrary.PrintString` \"x\" :!pinned ture) ; hi\n"
				")\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestEqual(TEXT("one warning"), Result.Warnings.Num(), 1);
					Test.TestTrue(TEXT("names :!pinned"), Result.Warnings.Num() == 1 && Result.Warnings[0].Contains(TEXT(":!pinned"), ESearchCase::CaseSensitive));
				},
				EntryScope(TEXT("DslBadPinned")), TEXT(
				"(event `DslBadPinned`\n"
				"  (`KismetSystemLibrary.PrintString` \"x\") ; hi\n"
				")\n") },

			{ TEXT("an unknown metadata keyword warned about"), TEXT(
				"(event `DslBogusMeta`\n"
				"  (`KismetSystemLibrary.PrintString` \"x\" :!bogus true))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestEqual(TEXT("one warning"), Result.Warnings.Num(), 1);
					Test.TestTrue(TEXT("names the keyword"),
						Result.Warnings.Num() == 1 && Result.Warnings[0].Contains(TEXT("unknown metadata keyword ':!bogus'"), ESearchCase::CaseSensitive));
				},
				EntryScope(TEXT("DslBogusMeta")), TEXT(
				"(event `DslBogusMeta`\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n") },

			{ TEXT("an authored :!note pair dropped with a warning, keeping the trailing note"), TEXT(
				"(event `DslRetiredNote`\n"
				"  (bind v (`KismetMathLibrary.MakeVector` 1.0 2.0 3.0 :!note \"a\")) ; b\n"
				"  (`self.K2_SetActorLocation` v)\n"
				"  (`self.K2_SetActorLocation` v))\n"), true, {},
				[](FAutomationTestBase& Test, const FCaseResult& Result)
				{
					Test.TestEqual(TEXT("one warning"), Result.Warnings.Num(), 1);
					Test.TestTrue(TEXT("names the retired keyword"),
						Result.Warnings.Num() == 1 && Result.Warnings[0].Contains(TEXT("unknown metadata keyword ':!note'"), ESearchCase::CaseSensitive));
					Test.TestEqual(TEXT("the trailing note applied"), NoteOnCallTo(*Result.Asset, TEXT("MakeVector")), FString(TEXT("b")));
				},
				EntryScope(TEXT("DslRetiredNote")), TEXT(
				"(event `DslRetiredNote`\n"
				"  (bind _returnvalue (`KismetMathLibrary.MakeVector` 1.0 2.0 3.0))\n"
				"  (`self.K2_SetActorLocation` _returnvalue)\n"
				"  (`self.K2_SetActorLocation` _returnvalue))\n") },

			// Positions on a bind ride on the node its call creates, selector or not.
			{ TEXT("a position applied through the output selector it wraps"), TEXT(
				"(event `DslSelectorPos`\n"
				"  (bind _remainder (`.Remainder` (`KismetMathLibrary.FMod` 5.0 2.0) :!pos [10 20]))\n"
				"  (`self.SetActorTickInterval` _remainder)\n"
				"  (`self.SetActorTickInterval` _remainder))\n"), true, {}, NoWarnings, EntryScope(TEXT("DslSelectorPos")), TEXT(
				"(event `DslSelectorPos`\n"
				"  (bind _remainder (`KismetMathLibrary.FMod` 5.0 2.0))\n"
				"  (`self.SetActorTickInterval` _remainder)\n"
				"  (`self.SetActorTickInterval` _remainder))\n") },
		};

		RoundTrip.RefusedCases = {
			{ TEXT("a trailing note on a bind whose value creates no node"), TEXT(
				"(event `DslBad`\n"
				"  (bind v (`KismetMathLibrary.MakeVector` 1.0 2.0 3.0))\n"
				"  (bind w v) ; note\n"
				"  (`self.K2_SetActorLocation` w))\n"), BlueprintDsl::ErrorCodes::TrailingNoteInvalid, FString(), {}, EntryScope(TEXT("DslBad")) },

			{ TEXT("a trailing note on a tuple bind"), TEXT(
				"(event `DslBad`\n"
				"  (bind v (1 2 3)) ; here\n"
				"  (`self.K2_SetActorLocation` v))\n"), BlueprintDsl::ErrorCodes::TrailingNoteInvalid, FString(), {}, EntryScope(TEXT("DslBad")) },
		};

		RoundTrip.Register(*this);

		// A cold box is one the asset loads with: no registered members, found again by the nodes inside its rectangle.
		It(TEXT("a scoped write rebuilds a cold box in place without duplicating it or touching the other entry's box"), [this]()
		{
			FTempBlueprints Temps;
			ON_SCOPE_EXIT { Temps.Release(); };
			UBlueprint* Blueprint = Temps.Make(TEXT("DslComments"), TEXT("ColdBoxScoped"));
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(*Blueprint, TEXT(
				"(event `DslBoxA`\n"
				"  (`KismetSystemLibrary.PrintString` \"a\"))\n"
				"\n"
				"(event `DslBoxB`\n"
				"  (`KismetSystemLibrary.PrintString` \"b\"))\n"), GraphScope());
			if (!TestFalse(TEXT("the setup write succeeds"), Written.HasError()))
			{
				return;
			}
			UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(Blueprint);
			TMap<FString, UEdGraphNode_Comment*> Cold;
			for (const TCHAR* Marker : { TEXT("a"), TEXT("b") })
			{
				UEdGraphNode* Print = PrintOf(*Blueprint, Marker);
				if (!TestNotNull(TEXT("the print"), Print))
				{
					return;
				}
				check(Print);
				UEdGraphNode_Comment* Box = NewObject<UEdGraphNode_Comment>(Graph);
				Graph->AddNode(Box, /*bFromUI*/ false, /*bSelectNewNode*/ false);
				Box->CreateNewGuid();
				Box->PostPlacedNewNode();
				Box->NodeComment = FString::Printf(TEXT("Box %s"), Marker);
				Box->NodePosX = Print->NodePosX - 50;
				Box->NodePosY = Print->NodePosY - 50;
				Box->NodeWidth = 500;
				Box->NodeHeight = 250;
				Cold.Add(Marker, Box);
			}
			const TValueOrError<FGraphDslResult, FGraphDslError> Read = FGraphDslService::Get().Read(
				BlueprintDsl::FBlueprintDslDomain::Get(), Blueprint->GetPathName(), EntryScope(TEXT("DslBoxA")), /*bIncludePositions*/ false);
			if (!TestFalse(TEXT("the read succeeds"), Read.HasError()))
			{
				return;
			}
			TestTrue(FString::Printf(TEXT("the read finds the box by position (got: %s)"), *Read.GetValue().Dsl), Read.GetValue().Dsl.Contains(TEXT("; Box a")));
			const FIntRect OtherBefore(Cold[TEXT("b")]->NodePosX, Cold[TEXT("b")]->NodePosY,
				Cold[TEXT("b")]->NodePosX + Cold[TEXT("b")]->NodeWidth, Cold[TEXT("b")]->NodePosY + Cold[TEXT("b")]->NodeHeight);
			const TValueOrError<FGraphDslResult, FGraphDslError> Rewritten = WriteDoc(*Blueprint, Read.GetValue().Dsl, EntryScope(TEXT("DslBoxA")));
			if (!TestFalse(FString::Printf(TEXT("the scoped write succeeds (%s)"), Rewritten.HasError() ? *Rewritten.GetError().FormatForModel() : TEXT("")), Rewritten.HasError()))
			{
				return;
			}
			TArray<FString> Labels;
			for (const UEdGraphNode_Comment* Box : CommentBoxes(*Blueprint))
			{
				Labels.Add(Box->NodeComment);
			}
			Labels.Sort();
			TestEqual(TEXT("one box per entry"), FString::Join(Labels, TEXT(", ")), TEXT("Box a, Box b"));
			TestTrue(TEXT("the other entry's box is the same node"), CommentBoxes(*Blueprint).Contains(Cold[TEXT("b")]));
			TestEqual(TEXT("and has not moved"), FIntRect(Cold[TEXT("b")]->NodePosX, Cold[TEXT("b")]->NodePosY,
				Cold[TEXT("b")]->NodePosX + Cold[TEXT("b")]->NodeWidth, Cold[TEXT("b")]->NodePosY + Cold[TEXT("b")]->NodeHeight), OtherBefore);
			const UEdGraphNode* Print = PrintOf(*Blueprint, TEXT("a"));
			const UEdGraphNode_Comment* Rebuilt = nullptr;
			for (const UEdGraphNode_Comment* Box : CommentBoxes(*Blueprint))
			{
				if (Box->NodeComment == TEXT("Box a"))
				{
					Rebuilt = Box;
				}
			}
			TestTrue(TEXT("the rebuilt box still wraps its statement"),
				Print && Rebuilt && Print->NodePosX >= Rebuilt->NodePosX && Print->NodePosY >= Rebuilt->NodePosY
				&& Print->NodePosX <= Rebuilt->NodePosX + Rebuilt->NodeWidth && Print->NodePosY <= Rebuilt->NodePosY + Rebuilt->NodeHeight);
		});
	});
}
} // namespace BlueprintDslRoundTripCommentsTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
