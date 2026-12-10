// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslTestFixture.h"
#include "BlueprintDslToolset.h"

#include "EdGraphNode_Comment.h"
#include "GraphDsl/GraphDslService.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CallParentFunction.h"
#include "K2Node_Composite.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_Knot.h"
#include "K2Node_Self.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetStringLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "LayeredGraphLayout.h"
#include "Misc/ScopeExit.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslPreserveTestScope
{

using namespace BlueprintDslTest;

namespace
{
	// What a write must leave alone on a node it does not show: the object, its identity and its place.
	struct FNodeIdentity
	{
		FGuid Guid;
		FIntPoint Position;
		FIntPoint Size;
	};

	TMap<UEdGraphNode*, FNodeIdentity> IdentitiesOf(const TArray<UEdGraphNode*>& Nodes)
	{
		TMap<UEdGraphNode*, FNodeIdentity> Out;
		for (UEdGraphNode* Node : Nodes)
		{
			if (Node)
			{
				Out.Add(Node, { Node->NodeGuid, FIntPoint(Node->NodePosX, Node->NodePosY), FIntPoint(Node->NodeWidth, Node->NodeHeight) });
			}
		}
		return Out;
	}

	TMap<UEdGraphNode*, FNodeIdentity> IdentitiesOf(const UEdGraph& Graph)
	{
		return IdentitiesOf(ObjectPtrDecay(Graph.Nodes));
	}

	FString PinKey(const UEdGraphPin& Pin)
	{
		return FString::Printf(TEXT("%s.%s"), *Pin.GetOwningNode()->NodeGuid.ToString(), *Pin.PinName.ToString());
	}

	// Every link of Nodes once, from its output side, by node GUID and pin name.
	TSet<FString> LinksOf(const TArray<UEdGraphNode*>& Nodes)
	{
		TSet<FString> Out;
		for (const UEdGraphNode* Node : Nodes)
		{
			if (!Node)
			{
				continue;
			}
			for (const UEdGraphPin* Pin : Node->Pins)
			{
				if (!Pin)
				{
					continue;
				}
				for (const UEdGraphPin* Linked : Pin->LinkedTo)
				{
					const bool bOut = Pin->Direction == EGPD_Output;
					Out.Add(FString::Printf(TEXT("%s -> %s"), *PinKey(bOut ? *Pin : *Linked), *PinKey(bOut ? *Linked : *Pin)));
				}
			}
		}
		return Out;
	}

	FString LinkList(const TSet<FString>& Links)
	{
		TArray<FString> Sorted = Links.Array();
		Sorted.Sort();
		return FString::Join(Sorted, TEXT("\n"));
	}

	// The one line of Dsl that contains Marker; empty when none or several do.
	FString LineWith(const FString& Dsl, const FString& Marker)
	{
		TArray<FString> Lines;
		Dsl.ParseIntoArrayLines(Lines, /*bCullEmpty*/ false);
		FString Found;
		for (const FString& Line : Lines)
		{
			if (Line.Contains(Marker, ESearchCase::CaseSensitive))
			{
				if (!Found.IsEmpty())
				{
					return FString();
				}
				Found = Line;
			}
		}
		return Found;
	}

	bool IsLinked(const UEdGraphPin* From, const UEdGraphPin* To)
	{
		return From && To && From->LinkedTo.Contains(To);
	}

	// Builds what no document writes: islands, knots, free comment boxes, notes and states set by hand.
	struct FBuilder
	{
		UEdGraph& Graph;
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();

		template <typename TNode>
		TNode* Spawn(FIntPoint Pos)
		{
			TNode* Node = NewObject<TNode>(&Graph);
			Graph.AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			Node->CreateNewGuid();
			Node->PostPlacedNewNode();
			Node->AllocateDefaultPins();
			Node->NodePosX = Pos.X;
			Node->NodePosY = Pos.Y;
			return Node;
		}

		UK2Node_CustomEvent* Event(const TCHAR* Name, FIntPoint Pos, const TCHAR* StringParam = nullptr)
		{
			UK2Node_CustomEvent* Node = Spawn<UK2Node_CustomEvent>(Pos);
			Node->CustomFunctionName = FName(Name);
			if (StringParam)
			{
				Node->CreateUserDefinedPin(FName(StringParam), StringType(), EGPD_Output);
			}
			Node->ReconstructNode();
			return Node;
		}

		UK2Node_CallFunction* Call(UClass* Owner, FName Function, FIntPoint Pos)
		{
			UK2Node_CallFunction* Node = NewObject<UK2Node_CallFunction>(&Graph);
			Node->FunctionReference.SetExternalMember(Function, Owner);
			Graph.AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			Node->CreateNewGuid();
			Node->PostPlacedNewNode();
			Node->AllocateDefaultPins();
			Node->NodePosX = Pos.X;
			Node->NodePosY = Pos.Y;
			return Node;
		}

		UK2Node_CallFunction* Print(const TCHAR* Text, FIntPoint Pos)
		{
			UK2Node_CallFunction* Node = Call(UKismetSystemLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, PrintString), Pos);
			Set(Node, TEXT("InString"), Text);
			return Node;
		}

		UK2Node_Knot* Knot(FIntPoint Pos)
		{
			return Spawn<UK2Node_Knot>(Pos);
		}

		UEdGraphNode_Comment* Box(const TCHAR* Text, FIntPoint Pos, FIntPoint Size, const TArray<UEdGraphNode*>& Members = {})
		{
			UEdGraphNode_Comment* Node = NewObject<UEdGraphNode_Comment>(&Graph);
			Graph.AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			Node->CreateNewGuid();
			Node->PostPlacedNewNode();
			Node->NodeComment = Text;
			Node->NodePosX = Pos.X;
			Node->NodePosY = Pos.Y;
			Node->NodeWidth = Size.X;
			Node->NodeHeight = Size.Y;
			for (UEdGraphNode* Member : Members)
			{
				Node->AddNodeUnderComment(Member);
			}
			return Node;
		}

		UEdGraphPin* Pin(UEdGraphNode* Node, const TCHAR* Name, EEdGraphPinDirection Direction)
		{
			if (UK2Node_Knot* AsKnot = Cast<UK2Node_Knot>(Node))
			{
				return Direction == EGPD_Input ? AsKnot->GetInputPin() : AsKnot->GetOutputPin();
			}
			return Node ? Node->FindPin(FName(Name), Direction) : nullptr;
		}

		bool Wire(UEdGraphNode* From, const TCHAR* Out, UEdGraphNode* To, const TCHAR* In)
		{
			UEdGraphPin* A = Pin(From, Out, EGPD_Output);
			UEdGraphPin* B = Pin(To, In, EGPD_Input);
			if (A && B && !Schema->TryCreateConnection(A, B))
			{
				A->MakeLinkTo(B);
			}
			return A && B && A->LinkedTo.Contains(B);
		}

		bool Exec(UEdGraphNode* From, UEdGraphNode* To)
		{
			return Wire(From, TEXT("then"), To, TEXT("execute"));
		}

		void Set(UEdGraphNode* Node, const TCHAR* Name, const TCHAR* Value)
		{
			if (UEdGraphPin* P = Pin(Node, Name, EGPD_Input))
			{
				Schema->TrySetDefaultValue(*P, Value);
			}
		}

		// Event (then) Prints[0] (then) Prints[1] ..., laid out left to right from Pos.
		TArray<UEdGraphNode*> Chain(const TCHAR* EventName, FIntPoint Pos, const TArray<const TCHAR*>& Texts)
		{
			TArray<UEdGraphNode*> Out = { Event(EventName, Pos) };
			for (const TCHAR* Text : Texts)
			{
				UEdGraphNode* Print = this->Print(Text, Pos + FIntPoint(300 * Out.Num(), 0));
				Exec(Out.Last(), Print);
				Out.Add(Print);
			}
			return Out;
		}
	};
}

BEGIN_DEFINE_SPEC(FBlueprintDslPreserveSpec, "GraphDsl.Blueprint.Preserve", BlueprintDslTest::SpecFlags)
	FTempBlueprints Temp;
	TUniquePtr<UE::ToolsetRegistry::FToolCallExceptionHandler> Errors;

	UBlueprint* Make(const TCHAR* Name) { return Temp.Make(TEXT("GraphDslPreserve"), Name); }

	static UEdGraph& EventGraphOf(UBlueprint& Blueprint)
	{
		return *FBlueprintEditorUtils::FindEventGraph(&Blueprint);
	}

	// Takes a tool error out of the handler, so a case can expect one.
	FString TakeError()
	{
		const FString Message = Errors->GetException();
		Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
		return Message;
	}

	FGraphDslReadResult Read(UBlueprint& Blueprint, const FString& Scope = FString())
	{
		FGraphDslReadResult Result;
		Errors->CaptureErrorsIn([&Result, &Blueprint, &Scope]()
		{
			Result = UBlueprintDslToolset::Read(Blueprint.GetPathName(), Scope);
		});
		return Result;
	}

	FGraphDslWriteResult Write(UBlueprint& Blueprint, const FString& Dsl, const FString& Scope = FString())
	{
		FGraphDslWriteResult Result;
		Errors->CaptureErrorsIn([&Result, &Blueprint, &Dsl, &Scope]()
		{
			Result = UBlueprintDslToolset::Write(Blueprint.GetPathName(), Dsl, Scope);
		});
		return Result;
	}

	// Reads Scope, then applies each (old, new) replacement to that text.
	FGraphDslWriteResult Edit(UBlueprint& Blueprint, const TArray<TPair<FString, FString>>& Changes, const FString& Scope = FString())
	{
		const FGraphDslReadResult Before = Read(Blueprint, Scope);
		TArray<FGraphDslTextReplacement> Replacements;
		for (const TPair<FString, FString>& Change : Changes)
		{
			FGraphDslTextReplacement& Replacement = Replacements.AddDefaulted_GetRef();
			Replacement.OldString = Change.Key;
			Replacement.NewString = Change.Value;
		}
		FGraphDslWriteResult Result;
		Errors->CaptureErrorsIn([&Result, &Blueprint, &Replacements, &Before, &Scope]()
		{
			Result = UBlueprintDslToolset::Edit(Blueprint.GetPathName(), Replacements, Before.Revision, Scope);
		});
		return Result;
	}

	FGraphDslWriteResult Edit(UBlueprint& Blueprint, const FString& Old, const FString& New, const FString& Scope = FString())
	{
		return Edit(Blueprint, { { Old, New } }, Scope);
	}

	/** Writes the whole text the agent last read with no read session to diff against, so every entry is rebuilt:
	 *  the path an edit takes when it escalates to a full rebuild. */
	FGraphDslWriteResult RebuildAll(UBlueprint& Blueprint, const FString& Dsl)
	{
		UE::GraphDsl::FGraphDslService::Get().GetSessionManager().InvalidateAsset(Blueprint.GetPathName());
		return Write(Blueprint, Dsl);
	}

	// The read's line holding Marker, failing the case when there is not exactly one.
	FString ReadLine(UBlueprint& Blueprint, const FString& Marker, const FString& Scope = FString())
	{
		const FString Dsl = Read(Blueprint, Scope).Dsl;
		const FString Line = LineWith(Dsl, Marker);
		TestFalse(FString::Printf(TEXT("one line holds %s in:\n%s"), *Marker, *Dsl), Line.IsEmpty());
		return Line;
	}

	// Fails for each node of Before that the write removed, replaced, moved or resized.
	void ExpectKept(const TCHAR* When, const TMap<UEdGraphNode*, FNodeIdentity>& Before, const UEdGraph& Graph, const TSet<UEdGraphNode*>& Except = {})
	{
		for (const TPair<UEdGraphNode*, FNodeIdentity>& Pair : Before)
		{
			if (Except.Contains(Pair.Key))
			{
				continue;
			}
			const FString Name = FString::Printf(TEXT("%s: %s"), When, *Pair.Key->GetName());
			if (!TestTrue(FString::Printf(TEXT("%s is still in the graph"), *Name), Graph.Nodes.Contains(Pair.Key)))
			{
				continue;
			}
			TestEqualSensitive(FString::Printf(TEXT("%s keeps its GUID"), *Name), Pair.Key->NodeGuid.ToString(), Pair.Value.Guid.ToString());
			TestEqualSensitive(FString::Printf(TEXT("%s keeps its position"), *Name),
				FIntPoint(Pair.Key->NodePosX, Pair.Key->NodePosY).ToString(), Pair.Value.Position.ToString());
			TestEqualSensitive(FString::Printf(TEXT("%s keeps its size"), *Name),
				FIntPoint(Pair.Key->NodeWidth, Pair.Key->NodeHeight).ToString(), Pair.Value.Size.ToString());
		}
	}

	void ExpectGranular(const TCHAR* When, const FGraphDslWriteResult& Result)
	{
		TestEqual(FString::Printf(TEXT("%s: no entry fell back to a rebuild"), When), Result.EntryFallbacks, 0);
		for (const FString& Warning : Result.Warnings)
		{
			TestFalse(FString::Printf(TEXT("%s: no rebuild warning (got: %s)"), When, *Warning), Warning.Contains(TEXT("full-rebuild")));
		}
	}

	void ExpectNoError(const TCHAR* When)
	{
		const FString Error = TakeError();
		TestTrue(FString::Printf(TEXT("%s succeeds (got: %s)"), When, *Error), Error.IsEmpty());
	}

	/** Runs an unrelated edit, the per-entry fallback and a whole rebuild over a graph whose Hidden nodes the text does not
	 *  show, failing for each Hidden node any of them removes, moves, or rewires. Entry DslEdit runs prints "e1" and "e2". */
	void ExpectHiddenSurviveEveryWritePath(UBlueprint& Blueprint, const TArray<UEdGraphNode*>& Hidden)
	{
		UEdGraph& Graph = EventGraphOf(Blueprint);
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Hidden);
		const FString LinksBefore = LinkList(LinksOf(Hidden));
		const FString Dsl = Read(Blueprint).Dsl;
		for (const UEdGraphNode* Node : Hidden)
		{
			const UEdGraphNode_Comment* AsBox = Cast<UEdGraphNode_Comment>(Node);
			const UEdGraphPin* Text = Node->FindPin(TEXT("InString"), EGPD_Input);
			const FString Marker = AsBox ? AsBox->NodeComment
				: Text ? FString::Printf(TEXT("\"%s\""), *Text->DefaultValue)
				: Node->GetNodeTitle(ENodeTitleType::ListView).ToString();
			AddInfo(FString::Printf(TEXT("the read %s %s (%s)"), Dsl.Contains(Marker) ? TEXT("shows") : TEXT("does not show"), *Node->GetName(), *Marker));
		}

		// An edit to an unrelated statement keeps every held node.
		const FString Line = ReadLine(Blueprint, TEXT("\"e2\""));
		if (Line.IsEmpty())
		{
			return;
		}
		ExpectGranular(TEXT("the unrelated edit"), Edit(Blueprint, Line, Line.Replace(TEXT("\"e2\""), TEXT("\"edited\""))));
		ExpectNoError(TEXT("the unrelated edit"));
		ExpectKept(TEXT("after the unrelated edit"), Before, Graph);
		TestEqualSensitive(TEXT("the unrelated edit keeps the hidden links"), LinkList(LinksOf(Hidden)), LinksBefore);

		// One statement in place of two equally close ones: the alignment cannot decide, so the entry is rebuilt whole.
		const FString First = ReadLine(Blueprint, TEXT("\"e1\""));
		const FString Second = ReadLine(Blueprint, TEXT("\"edited\""));
		if (First.IsEmpty() || Second.IsEmpty())
		{
			return;
		}
		const FGraphDslWriteResult Fallback = Edit(Blueprint, First + TEXT("\n") + Second, First.Replace(TEXT("\"e1\""), TEXT("\"e3\"")) + TEXT(")"));
		ExpectNoError(TEXT("the per-entry fallback"));
		TestEqual(TEXT("the edit fell back to rebuilding its entry"), Fallback.EntryFallbacks, 1);
		ExpectKept(TEXT("after the per-entry fallback"), Before, Graph);
		TestEqualSensitive(TEXT("the per-entry fallback keeps the hidden links"), LinkList(LinksOf(Hidden)), LinksBefore);

		// Every entry rebuilt from the text, as an edit that escalates to a full rebuild does.
		RebuildAll(Blueprint, Read(Blueprint).Dsl);
		ExpectNoError(TEXT("the whole rebuild"));
		ExpectKept(TEXT("after the whole rebuild"), Before, Graph);
		TestEqualSensitive(TEXT("the whole rebuild keeps the hidden links"), LinkList(LinksOf(Hidden)), LinksBefore);
	}
END_DEFINE_SPEC(FBlueprintDslPreserveSpec)

void FBlueprintDslPreserveSpec::Define()
{
	BeforeEach([this]()
	{
		Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
	});

	AfterEach([this]()
	{
		TestEqualSensitive(TEXT("no unexpected tool error"), Errors->GetException(), FString());
		Errors.Reset();
		Temp.Release();
	});

	// D-5: nodes no entry reaches, as a user leaves them to switch code off.
	It(TEXT("DisconnectedIslandSurvivesEdit"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("Island"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		G.Chain(TEXT("DslOther"), FIntPoint(0, 0), { TEXT("o1") });
		G.Chain(TEXT("DslEdit"), FIntPoint(0, 300), { TEXT("e1"), TEXT("e2") });
		// An exec chain cut from its event, and a pure value feeding it.
		UK2Node_CallFunction* IslandA = G.Print(TEXT("island a"), FIntPoint(300, 900));
		UK2Node_CallFunction* IslandB = G.Print(TEXT("island b"), FIntPoint(600, 900));
		UK2Node_CallFunction* Feeder = G.Call(UKismetStringLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetStringLibrary, Conv_IntToString), FIntPoint(300, 1100));
		TestTrue(TEXT("the island runs on"), G.Exec(IslandA, IslandB));
		TestTrue(TEXT("the island has a feeder"), G.Wire(Feeder, TEXT("ReturnValue"), IslandB, TEXT("InString")));
		// A pure node on its own.
		UK2Node_CallFunction* Lone = G.Call(UKismetMathLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, RandomBool), FIntPoint(900, 1300));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		ExpectHiddenSurviveEveryWritePath(Blueprint, { IslandA, IslandB, Feeder, Lone });
	});

	// D-4: an empty comment box standing on its own, and one around an island.
	It(TEXT("FreeCommentBoxSurvivesEdit"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("FreeBox"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		G.Chain(TEXT("DslEdit"), FIntPoint(0, 0), { TEXT("e1"), TEXT("e2") });
		// Where a switch case would go: beside the entry, holding no node.
		UEdGraphNode_Comment* Free = G.Box(TEXT("DslFreeStanding"), FIntPoint(1200, 0), FIntPoint(400, 200));
		UK2Node_CallFunction* Island = G.Print(TEXT("island"), FIntPoint(300, 900));
		UEdGraphNode_Comment* IslandBox = G.Box(TEXT("DslIslandBox"), FIntPoint(250, 850), FIntPoint(400, 250), { Island });
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Comment = Free->NodeComment;
		ExpectHiddenSurviveEveryWritePath(Blueprint, { Free, IslandBox, Island });
		TestEqualSensitive(TEXT("the free box keeps its text"), Free->NodeComment, Comment);
		int32 FreeBoxes = 0;
		for (const UEdGraphNode_Comment* Box : Boxes(Blueprint))
		{
			FreeBoxes += Box->NodeComment == Comment ? 1 : 0;
		}
		TestEqual(TEXT("no write duplicated the free box"), FreeBoxes, 1);
	});

	// D-6 (G3/G4): writing back exactly what was read changes nothing.
	It(TEXT("NoOpWriteCreatesNothing"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("NoOp"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		const FString Scope = EntryScope(TEXT("DslNoOp"));
		Write(Blueprint, TEXT(
			"(event `DslNoOp`\n"
			"  (`Actor.SetActorHiddenInGame` self true)\n"
			"  (if (`KismetMathLibrary.RandomBool`)\n"
			"    (`KismetSystemLibrary.PrintString` \"yes\")))\n"));
		if (!TestTrue(TEXT("the setup write succeeds"), TakeError().IsEmpty()))
		{
			return;
		}
		UK2Node_IfThenElse* Branch = nullptr;
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			Branch = Branch ? Branch : Cast<UK2Node_IfThenElse>(Node);
		}
		if (!TestNotNull(TEXT("the branch"), Branch))
		{
			return;
		}
		check(Branch);
		// A note set by hand in the editor.
		Branch->NodeComment = TEXT("DslHandNote");
		Branch->bCommentBubbleVisible = true;
		Branch->bCommentBubblePinned = true;
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		auto CountSelf = [&Graph]()
		{
			int32 Count = 0;
			for (const UEdGraphNode* Node : Graph.Nodes)
			{
				Count += Cast<UK2Node_Self>(Node) ? 1 : 0;
			}
			return Count;
		};
		auto ExpectUnchanged = [this, &Graph, Branch, &CountSelf](const TCHAR* When, const TMap<UEdGraphNode*, FNodeIdentity>& Before, int32 SelfBefore)
		{
			ExpectNoError(When);
			TestEqual(FString::Printf(TEXT("%s creates no self node"), When), CountSelf(), SelfBefore);
			TestEqual(FString::Printf(TEXT("%s creates no node"), When), Graph.Nodes.Num(), Before.Num());
			ExpectKept(When, Before, Graph);
			TestEqualSensitive(FString::Printf(TEXT("%s keeps the hand-set note"), When), Branch->NodeComment, FString(TEXT("DslHandNote")));
			TestTrue(FString::Printf(TEXT("%s keeps the note shown and pinned"), When), Branch->bCommentBubbleVisible && Branch->bCommentBubblePinned);
		};

		const int32 SelfBefore = CountSelf();
		TestEqual(TEXT("one self node"), SelfBefore, 1);
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Graph);
		Write(Blueprint, Read(Blueprint).Dsl);
		ExpectUnchanged(TEXT("writing the whole read back"), Before, SelfBefore);
		const FString EntryText = Read(Blueprint, Scope).Dsl;
		Write(Blueprint, EntryText, Scope);
		ExpectUnchanged(TEXT("writing the entry's read back"), Before, SelfBefore);
		// With only the whole document read, the entry's write diffs against what reading the entry would return.
		UE::GraphDsl::FGraphDslService::Get().GetSessionManager().InvalidateAsset(Blueprint.GetPathName());
		Read(Blueprint);
		Write(Blueprint, EntryText, Scope);
		ExpectUnchanged(TEXT("writing the entry back after reading the whole document"), Before, SelfBefore);
	});

	// Spec section 6, knots: a wire the agent did not touch keeps its knot.
	It(TEXT("UntouchedWireKeepsKnot"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("KnotKept"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		UK2Node_CustomEvent* Event = G.Event(TEXT("DslKnot"), FIntPoint(0, 0), TEXT("Msg"));
		UK2Node_CallFunction* Shown = G.Print(TEXT(""), FIntPoint(300, 0));
		UK2Node_CallFunction* Other = G.Print(TEXT("other"), FIntPoint(600, 0));
		UK2Node_Knot* Knot = G.Knot(FIntPoint(200, 200));
		G.Exec(Event, Shown);
		G.Exec(Shown, Other);
		TestTrue(TEXT("the parameter into the knot"), G.Wire(Event, TEXT("Msg"), Knot, TEXT("InputPin")));
		TestTrue(TEXT("the knot into the print"), G.Wire(Knot, TEXT("OutputPin"), Shown, TEXT("InString")));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Line = ReadLine(Blueprint, TEXT("\"other\""));
		if (Line.IsEmpty())
		{
			return;
		}
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Graph);
		ExpectGranular(TEXT("the edit"), Edit(Blueprint, Line, Line.Replace(TEXT("\"other\""), TEXT("\"changed\""))));
		ExpectNoError(TEXT("the edit"));
		ExpectKept(TEXT("after the edit"), Before, Graph);
		TestTrue(TEXT("the parameter still runs into the knot"), IsLinked(Event->FindPin(TEXT("Msg"), EGPD_Output), Knot->GetInputPin()));
		TestTrue(TEXT("the knot still feeds the print"), IsLinked(Knot->GetOutputPin(), Shown->FindPin(TEXT("InString"), EGPD_Input)));
		AddInfo(TEXT("Knot cases: untouched wire kept its knot 1."));
	});

	// Spec section 6, knots: a wire the agent changed is drawn directly, without the knot, which feeds nothing and goes.
	It(TEXT("ChangedWireDropsKnot"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("KnotChanged"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		UK2Node_CustomEvent* Event = G.Event(TEXT("DslKnot"), FIntPoint(0, 0));
		UK2Node_CallFunction* First = G.Print(TEXT("first"), FIntPoint(300, 0));
		UK2Node_CallFunction* Last = G.Print(TEXT("last"), FIntPoint(900, 0));
		UK2Node_Knot* Knot = G.Knot(FIntPoint(600, 200));
		G.Exec(Event, First);
		TestTrue(TEXT("the first print into the knot"), G.Wire(First, TEXT("then"), Knot, TEXT("InputPin")));
		TestTrue(TEXT("the knot into the last print"), G.Wire(Knot, TEXT("OutputPin"), Last, TEXT("execute")));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Line = ReadLine(Blueprint, TEXT("\"first\""));
		if (Line.IsEmpty())
		{
			return;
		}
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Graph);
		ExpectGranular(TEXT("the edit"), Edit(Blueprint, Line, Line + TEXT("\n") + Line.Replace(TEXT("\"first\""), TEXT("\"inserted\""))));
		ExpectNoError(TEXT("the edit"));
		ExpectKept(TEXT("after the edit"), Before, Graph, { Knot });
		UEdGraphNode* Inserted = PrintOf(Blueprint, TEXT("inserted"));
		if (!TestNotNull(TEXT("the inserted print"), Inserted))
		{
			return;
		}
		check(Inserted);
		TestTrue(TEXT("the first print runs the inserted one directly"), IsLinked(First->GetThenPin(), Inserted->FindPin(UEdGraphSchema_K2::PN_Execute, EGPD_Input)));
		TestTrue(TEXT("which runs the last one directly"), IsLinked(Inserted->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output), Last->GetExecPin()));
		TestFalse(TEXT("the knot left feeding nothing is gone"), Graph.Nodes.Contains(Knot));
		AddInfo(TEXT("Knot cases: changed wire drawn directly 1, orphaned knot deleted 1."));
	});

	// Spec section 6, knots: a knot that still feeds other wires stays.
	It(TEXT("FanOutKnotStays"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("KnotFanOut"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		UK2Node_CustomEvent* Event = G.Event(TEXT("DslKnot"), FIntPoint(0, 0), TEXT("Msg"));
		UK2Node_CallFunction* Kept = G.Print(TEXT(""), FIntPoint(300, 0));
		UK2Node_CallFunction* Changed = G.Print(TEXT(""), FIntPoint(600, 0));
		UK2Node_CallFunction* Last = G.Print(TEXT("last"), FIntPoint(900, 0));
		UK2Node_Knot* Knot = G.Knot(FIntPoint(200, 200));
		G.Exec(Event, Kept);
		G.Exec(Kept, Changed);
		G.Exec(Changed, Last);
		TestTrue(TEXT("the parameter into the knot"), G.Wire(Event, TEXT("Msg"), Knot, TEXT("InputPin")));
		TestTrue(TEXT("the knot into the kept print"), G.Wire(Knot, TEXT("OutputPin"), Kept, TEXT("InString")));
		TestTrue(TEXT("the knot into the changed print"), G.Wire(Knot, TEXT("OutputPin"), Changed, TEXT("InString")));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Dsl = Read(Blueprint).Dsl;
		// The second print of the parameter, the one before the last print, is the one the edit changes.
		TArray<FString> Lines;
		Dsl.ParseIntoArrayLines(Lines, /*bCullEmpty*/ false);
		const int32 LastAt = Lines.IndexOfByPredicate([](const FString& Each) { return Each.Contains(TEXT("\"last\"")); });
		if (!TestTrue(FString::Printf(TEXT("the read prints the parameter just before the last print:\n%s"), *Dsl),
			LastAt > 0 && Lines[LastAt - 1].Contains(TEXT("PrintString` Msg)"))))
		{
			return;
		}
		const FString Line = Lines[LastAt];
		const FString Old = Lines[LastAt - 1];
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Graph);
		ExpectGranular(TEXT("the edit"), Edit(Blueprint, Old + TEXT("\n") + Line, Old.Replace(TEXT("Msg)"), TEXT("\"literal\")")) + TEXT("\n") + Line));
		ExpectNoError(TEXT("the edit"));
		ExpectKept(TEXT("after the edit"), Before, Graph);
		TestTrue(TEXT("the knot still feeds the kept print"), IsLinked(Knot->GetOutputPin(), Kept->FindPin(TEXT("InString"), EGPD_Input)));
		TestTrue(TEXT("the parameter still runs into the knot"), IsLinked(Event->FindPin(TEXT("Msg"), EGPD_Output), Knot->GetInputPin()));
		const UEdGraphPin* ChangedIn = Changed->FindPin(TEXT("InString"), EGPD_Input);
		TestTrue(TEXT("the changed print takes the literal"), ChangedIn && ChangedIn->LinkedTo.IsEmpty() && ChangedIn->DefaultValue == TEXT("literal"));
		AddInfo(TEXT("Knot cases: fan-out knot kept 1."));
	});

	// Spec section 6, knots: a knot left feeding nothing is deleted.
	It(TEXT("OrphanKnotDeleted"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("KnotOrphan"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		UK2Node_CustomEvent* Event = G.Event(TEXT("DslKnot"), FIntPoint(0, 0), TEXT("Msg"));
		UK2Node_CallFunction* First = G.Print(TEXT("first"), FIntPoint(300, 0));
		UK2Node_CallFunction* Fed = G.Print(TEXT(""), FIntPoint(600, 0));
		UK2Node_CallFunction* Last = G.Print(TEXT("last"), FIntPoint(900, 0));
		UK2Node_Knot* Knot = G.Knot(FIntPoint(400, 200));
		G.Exec(Event, First);
		G.Exec(First, Fed);
		G.Exec(Fed, Last);
		TestTrue(TEXT("the parameter into the knot"), G.Wire(Event, TEXT("Msg"), Knot, TEXT("InputPin")));
		TestTrue(TEXT("the knot into the print"), G.Wire(Knot, TEXT("OutputPin"), Fed, TEXT("InString")));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Line = ReadLine(Blueprint, TEXT("PrintString` Msg)"));
		if (Line.IsEmpty())
		{
			return;
		}
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Graph);
		ExpectGranular(TEXT("the edit"), Edit(Blueprint, TEXT("\n") + Line, FString()));
		ExpectNoError(TEXT("the edit"));
		ExpectKept(TEXT("after the edit"), Before, Graph, { Knot, Fed });
		TestFalse(TEXT("the deleted statement is gone"), Graph.Nodes.Contains(Fed));
		TestFalse(TEXT("the knot left feeding nothing is gone"), Graph.Nodes.Contains(Knot));
		TestTrue(TEXT("the neighbours are linked"), IsLinked(First->GetThenPin(), Last->GetExecPin()));
		AddInfo(TEXT("Knot cases: orphaned knot deleted 1."));
	});

	// P-5 G5: a statement rebuilt behind an exec knot is run directly by its predecessor, and the knot left feeding nothing goes.
	It(TEXT("RebuiltStatementBehindExecKnot"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("KnotExecRebuilt"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		UK2Node_CustomEvent* Event = G.Event(TEXT("DslKnot"), FIntPoint(0, 0));
		UK2Node_CallFunction* First = G.Print(TEXT("first"), FIntPoint(300, 0));
		UK2Node_CallFunction* Second = G.Print(TEXT("second"), FIntPoint(900, 0));
		UK2Node_CallFunction* Last = G.Print(TEXT("last"), FIntPoint(1200, 0));
		UK2Node_Knot* Knot = G.Knot(FIntPoint(600, 200));
		G.Exec(Event, First);
		TestTrue(TEXT("the first print into the knot"), G.Wire(First, TEXT("then"), Knot, TEXT("InputPin")));
		TestTrue(TEXT("the knot into the second print"), G.Wire(Knot, TEXT("OutputPin"), Second, TEXT("execute")));
		G.Exec(Second, Last);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Line = ReadLine(Blueprint, TEXT("\"second\""));
		if (Line.IsEmpty())
		{
			return;
		}
		const FString Indent = Line.Left(Line.Find(TEXT("(")));
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Graph);
		ExpectGranular(TEXT("the edit"), Edit(Blueprint, Line, Indent + TEXT("(`self.ForceNetUpdate`)")));
		ExpectNoError(TEXT("the edit"));
		ExpectKept(TEXT("after the edit"), Before, Graph, { Knot, Second });
		TestFalse(TEXT("the replaced print is gone"), Graph.Nodes.Contains(Second));
		UK2Node_CallFunction* Rebuilt = nullptr;
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
			Rebuilt = Call && Call->GetFunctionName() == GET_FUNCTION_NAME_CHECKED(AActor, ForceNetUpdate) ? Call : Rebuilt;
		}
		if (!TestNotNull(TEXT("the rebuilt statement"), Rebuilt))
		{
			return;
		}
		check(Rebuilt);
		TestTrue(TEXT("the first print runs the rebuilt statement directly"), IsLinked(First->GetThenPin(), Rebuilt->GetExecPin()));
		TestTrue(TEXT("which runs the last print"), IsLinked(Rebuilt->GetThenPin(), Last->GetExecPin()));
		TestFalse(TEXT("the knot left feeding nothing is gone"), Graph.Nodes.Contains(Knot));
		AddInfo(TEXT("Knot cases: rebuilt statement behind an exec knot drawn directly 1, orphaned knot deleted 1."));
	});

	// P-5 G5: emptying a branch arm whose wire runs through a knot deletes the knot with it.
	It(TEXT("EmptiedArmDropsExecKnot"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("KnotArm"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		const FString Scope = EntryScope(TEXT("DslArm"));
		Write(Blueprint, TEXT(
			"(event `DslArm`\n"
			"  (if (`KismetMathLibrary.RandomBool`)\n"
			"    (`KismetSystemLibrary.PrintString` \"t\")\n"
			"    (else\n"
			"      (`KismetSystemLibrary.PrintString` \"e\"))))\n"), Scope);
		if (!TestTrue(TEXT("the setup write succeeds"), TakeError().IsEmpty()))
		{
			return;
		}
		UK2Node_IfThenElse* Branch = nullptr;
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			Branch = Branch ? Branch : Cast<UK2Node_IfThenElse>(Node);
		}
		UEdGraphNode* OnTrue = PrintOf(Blueprint, TEXT("t"));
		UEdGraphNode* OnFalse = PrintOf(Blueprint, TEXT("e"));
		if (!TestNotNull(TEXT("the branch"), Branch) || !TestNotNull(TEXT("the true print"), OnTrue) || !TestNotNull(TEXT("the false print"), OnFalse))
		{
			return;
		}
		check(Branch && OnTrue && OnFalse);
		// The else wire rerouted through a knot by hand.
		FBuilder G{ Graph };
		UK2Node_Knot* Knot = G.Knot(FIntPoint(Branch->NodePosX + 150, Branch->NodePosY + 200));
		Branch->GetElsePin()->BreakAllPinLinks();
		TestTrue(TEXT("the else pin into the knot"), G.Wire(Branch, TEXT("else"), Knot, TEXT("InputPin")));
		TestTrue(TEXT("the knot into the false print"), G.Wire(Knot, TEXT("OutputPin"), OnFalse, TEXT("execute")));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Dsl = Read(Blueprint, Scope).Dsl;
		TestTrue(FString::Printf(TEXT("the read shows the else arm:\n%s"), *Dsl), Dsl.Contains(TEXT("\"e\"")));
		Write(Blueprint, TEXT(
			"(event `DslArm`\n"
			"  (if (`KismetMathLibrary.RandomBool`)\n"
			"    (`KismetSystemLibrary.PrintString` \"t\")))\n"), Scope);
		ExpectNoError(TEXT("the write"));
		TestTrue(TEXT("the branch is kept"), Graph.Nodes.Contains(Branch));
		TestTrue(TEXT("the true print is kept"), Graph.Nodes.Contains(OnTrue));
		TestFalse(TEXT("the false print is gone"), Graph.Nodes.Contains(OnFalse));
		TestFalse(TEXT("the knot stub is gone"), Graph.Nodes.Contains(Knot));
		TestTrue(TEXT("the else pin is unconnected"), Branch->GetElsePin()->LinkedTo.IsEmpty());
		TestTrue(TEXT("the then pin still runs the true print"), IsLinked(Branch->GetThenPin(), OnTrue->FindPin(UEdGraphSchema_K2::PN_Execute, EGPD_Input)));
		AddInfo(TEXT("Knot cases: emptied arm dropped its knot 1."));
	});

	// Spec section 6: a new node goes beside the nodes it connects to and moves nothing else.
	It(TEXT("NewNodePlacedNearNeighboursMovesNothing"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("Placement"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		G.Chain(TEXT("DslOther"), FIntPoint(0, 0), { TEXT("o1"), TEXT("o2") });
		const TArray<UEdGraphNode*> Chain = G.Chain(TEXT("DslEdit"), FIntPoint(0, 400), { TEXT("e1"), TEXT("e2"), TEXT("e3") });
		UK2Node_CallFunction* Island = G.Print(TEXT("island"), FIntPoint(450, 700));
		UEdGraphNode_Comment* Free = G.Box(TEXT("DslFree"), FIntPoint(1500, 400), FIntPoint(300, 200));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Middle = ReadLine(Blueprint, TEXT("\"e2\""));
		const FString End = ReadLine(Blueprint, TEXT("\"e3\""));
		if (Middle.IsEmpty() || End.IsEmpty())
		{
			return;
		}
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Graph);
		// A statement in the middle, one with a value of its own, and a branch after the end.
		const FString Branch = TEXT("\n  (if (`KismetMathLibrary.RandomBool`)\n    (`KismetSystemLibrary.PrintString` \"in branch\"))");
		ExpectGranular(TEXT("the edit"), Edit(Blueprint, {
			{ Middle, Middle + TEXT("\n") + Middle.Replace(TEXT("\"e2\""), TEXT("(`KismetStringLibrary.Conv_IntToString` 7)")) },
			{ End, End.LeftChop(1) + Branch + TEXT(")") } }));
		ExpectNoError(TEXT("the edit"));
		ExpectKept(TEXT("after the edit"), Before, Graph);
		TestEqual(TEXT("five nodes are new"), Graph.Nodes.Num(), Before.Num() + 5);
		for (const UEdGraphNode* Node : Graph.Nodes)
		{
			if (Before.Contains(const_cast<UEdGraphNode*>(Node)))
			{
				continue;
			}
			// Beside a node it connects to: within two columns and three rows of one, rather than in a band of its own.
			const FIntPoint Pos(Node->NodePosX, Node->NodePosY);
			bool bNear = false;
			FString Neighbours;
			for (const UEdGraphPin* Pin : Node->Pins)
			{
				for (const UEdGraphPin* Linked : Pin->LinkedTo)
				{
					const UEdGraphNode* Other = Linked->GetOwningNode();
					Neighbours += FString::Printf(TEXT(" %s at %d,%d;"), *Other->GetName(), Other->NodePosX, Other->NodePosY);
					bNear |= FMath::Abs(Other->NodePosX - Pos.X) <= 700 && FMath::Abs(Other->NodePosY - Pos.Y) <= 750;
				}
			}
			TestTrue(FString::Printf(TEXT("%s at %s is placed near a node it connects to:%s"), *Node->GetName(), *Pos.ToString(), *Neighbours), bNear);
			TestTrue(FString::Printf(TEXT("%s at %s is right of the entry it joined"), *Node->GetName(), *Pos.ToString()), Pos.X > Chain[0]->NodePosX);
		}
		TestTrue(TEXT("the island is untouched"), Graph.Nodes.Contains(Island) && Island->NodePosX == 450 && Island->NodePosY == 700);
		TestTrue(TEXT("the free box is untouched"), Graph.Nodes.Contains(Free) && Free->NodePosX == 1500 && Free->NodePosY == 400);
	});

	// Audit G7: an inserted statement whose spot beside its predecessor is taken goes to the next free row, moving nothing.
	It(TEXT("InsertedStatementAvoidsOccupiedSpot"), [this]()
	{
		const TArray<const TCHAR*> Texts = { TEXT("e1"), TEXT("e2") };
		// Inserts a print after e1 and returns it, with the chain's event at Chain[0] and e1 at Chain[1].
		auto InsertAfterFirst = [this](UBlueprint& Blueprint) -> UEdGraphNode*
		{
			const FString First = ReadLine(Blueprint, TEXT("\"e1\""));
			if (First.IsEmpty())
			{
				return nullptr;
			}
			const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(EventGraphOf(Blueprint));
			ExpectGranular(TEXT("the insert"), Edit(Blueprint, First, First + TEXT("\n") + First.Replace(TEXT("\"e1\""), TEXT("\"inserted\""))));
			ExpectNoError(TEXT("the insert"));
			ExpectKept(TEXT("after the insert"), Before, EventGraphOf(Blueprint));
			return PrintOf(Blueprint, TEXT("inserted"));
		};
		// The same edit on a twin page with nothing in the way shows the spot the insert takes.
		UBlueprint& Clear = *Make(TEXT("InsertClear"));
		FBuilder{ EventGraphOf(Clear) }.Chain(TEXT("DslInsert"), FIntPoint(0, 0), Texts);
		FKismetEditorUtilities::CompileBlueprint(&Clear);
		const UEdGraphNode* Free = InsertAfterFirst(Clear);
		if (!TestNotNull(TEXT("the insert on the clear page"), Free))
		{
			return;
		}
		check(Free);
		const FIntPoint Spot = PosOf(Free);
		UBlueprint& Blocked = *Make(TEXT("InsertBlocked"));
		FBuilder G{ EventGraphOf(Blocked) };
		const TArray<UEdGraphNode*> Chain = G.Chain(TEXT("DslInsert"), FIntPoint(0, 0), Texts);
		UK2Node_CallFunction* Blocker = G.Print(TEXT("blocker"), Spot);
		FKismetEditorUtilities::CompileBlueprint(&Blocked);
		const UEdGraphNode* Placed = InsertAfterFirst(Blocked);
		if (!TestNotNull(TEXT("the insert on the blocked page"), Placed))
		{
			return;
		}
		check(Placed);
		const FIntPoint Pos = PosOf(Placed);
		TestTrue(TEXT("the node on the spot stays there"), PosOf(Blocker) == Spot);
		using namespace UE::EditorToolset::LayeredLayout;
		TestFalse(FString::Printf(TEXT("the insert at %s keeps clear of the node at %s"), *Pos.ToString(), *Spot.ToString()),
			FMath::Abs(Pos.X - Spot.X) < ColumnStride / 2 && FMath::Abs(Pos.Y - Spot.Y) < RowStride);
		TestEqual(TEXT("the insert stays in the column beside its predecessor"), Pos.X, Spot.X);
		TestTrue(FString::Printf(TEXT("the insert at %s stays within a few rows of its predecessor at %s"), *Pos.ToString(), *PosOf(Chain[1]).ToString()),
			FMath::Abs(Pos.Y - Chain[1]->NodePosY) <= 3 * RowStride);
		TestTrue(TEXT("the insert runs after its predecessor"), IsLinked(Chain[1]->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output),
			Placed->FindPin(UEdGraphSchema_K2::PN_Execute, EGPD_Input)));
	});

	/** D-24: a pure value several statements of one entry read is bound once, so an edit that takes those statements back
	 *  keeps one node. A value read by statements of two entries is not covered: an edit to either entry rebuilds the graph. */
	It(TEXT("SharedPureValueKeepsOneNode"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("SharedPure"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		const TArray<UEdGraphNode*> Chain = G.Chain(TEXT("DslShared"), FIntPoint(0, 0), { TEXT("p1"), TEXT("p2"), TEXT("e2") });
		UK2Node_CallFunction* Random = G.Call(UKismetMathLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, RandomBool), FIntPoint(0, 300));
		UK2Node_CallFunction* ToText = G.Call(UKismetStringLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetStringLibrary, Conv_BoolToString), FIntPoint(300, 300));
		TestTrue(TEXT("the value is wired"), G.Wire(Random, TEXT("ReturnValue"), ToText, TEXT("InBool")));
		TestTrue(TEXT("the first print reads it"), G.Wire(ToText, TEXT("ReturnValue"), Chain[1], TEXT("InString")));
		TestTrue(TEXT("the second print reads it"), G.Wire(ToText, TEXT("ReturnValue"), Chain[2], TEXT("InString")));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Bound = ReadLine(Blueprint, TEXT("(bind "));
		TestTrue(FString::Printf(TEXT("the read binds the shared value once (got: %s)"), *Bound), Bound.Contains(TEXT("Conv_BoolToString")));

		const FString Line = ReadLine(Blueprint, TEXT("\"e2\""));
		if (Line.IsEmpty())
		{
			return;
		}
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Graph);
		ExpectGranular(TEXT("the neighbour edit"), Edit(Blueprint, Line, Line.Replace(TEXT("\"e2\""), TEXT("\"edited\""))));
		ExpectNoError(TEXT("the neighbour edit"));
		ExpectKept(TEXT("after the neighbour edit"), Before, Graph);
		TestEqual(TEXT("no node is added or removed"), Graph.Nodes.Num(), Before.Num());
		const UEdGraphPin* Out = ToText->FindPin(TEXT("ReturnValue"), EGPD_Output);
		TestEqual(TEXT("the one conversion still feeds both prints"), Out ? Out->LinkedTo.Num() : 0, 2);
	});

	// D-1 residuals and D-24: the state the text does not spell stays on a node an edit keeps.
	It(TEXT("ReusedCallKeepsEnabledState"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("EnabledState"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		const TArray<UEdGraphNode*> Chain = G.Chain(TEXT("DslEnabled"), FIntPoint(0, 0), { TEXT("a"), TEXT("b"), TEXT("c") });
		UEdGraphNode* Overridden = Chain[1];
		UEdGraphNode* Disabled = Chain[3];
		if (!TestEqual(TEXT("a print is development-only by its function"), Overridden->GetDesiredEnabledState(), ENodeEnabledState::DevelopmentOnly))
		{
			return;
		}
		// What a user does in the editor: enable a development-only call everywhere, and switch one off.
		Overridden->SetEnabledState(ENodeEnabledState::Enabled, /*bUserAction*/ true);
		Disabled->SetEnabledState(ENodeEnabledState::Disabled, /*bUserAction*/ true);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);

		const FString Spelled = ReadLine(Blueprint, TEXT("\"a\""));
		TestTrue(FString::Printf(TEXT("the read spells the user's Enabled override (got: %s)"), *Spelled), Spelled.Contains(TEXT(":!enabledstate Enabled")));
		const FString Untouched = ReadLine(Blueprint, TEXT("\"c\""));
		TestTrue(FString::Printf(TEXT("the read spells the disabled call (got: %s)"), *Untouched), Untouched.Contains(TEXT(":!enabledstate Disabled")));

		auto ExpectStates = [this, Overridden, Disabled](const TCHAR* When)
		{
			TestEqual(FString::Printf(TEXT("%s: the override stays Enabled"), When), Overridden->GetDesiredEnabledState(), ENodeEnabledState::Enabled);
			TestTrue(FString::Printf(TEXT("%s: as the user's"), When), Overridden->HasUserSetTheEnabledState());
			TestEqual(FString::Printf(TEXT("%s: the disabled call stays Disabled"), When), Disabled->GetDesiredEnabledState(), ENodeEnabledState::Disabled);
		};

		// A neighbour's edit takes both calls back as they are.
		const FString Neighbour = ReadLine(Blueprint, TEXT("\"b\""));
		if (Neighbour.IsEmpty())
		{
			return;
		}
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Graph);
		ExpectGranular(TEXT("the neighbour edit"), Edit(Blueprint, Neighbour, Neighbour.Replace(TEXT("\"b\""), TEXT("\"b2\""))));
		ExpectNoError(TEXT("the neighbour edit"));
		ExpectKept(TEXT("after the neighbour edit"), Before, Graph);
		ExpectStates(TEXT("after the neighbour edit"));

		// A matched statement written without the keyword keeps its node's state.
		const FString Plain = Spelled.Replace(TEXT(" :!enabledstate Enabled"), TEXT("")).Replace(TEXT("\"a\""), TEXT("\"a2\""));
		const FString Bare = Untouched.Replace(TEXT(" :!enabledstate Disabled"), TEXT("")).Replace(TEXT("\"c\""), TEXT("\"c2\""));
		ExpectGranular(TEXT("the edit without the keyword"), Edit(Blueprint, { { Spelled, Plain }, { Untouched, Bare } }));
		ExpectNoError(TEXT("the edit without the keyword"));
		ExpectKept(TEXT("after the edit without the keyword"), Before, Graph);
		ExpectStates(TEXT("after the edit without the keyword"));
		TestNotNull(TEXT("the edit applied"), PrintOf(Blueprint, TEXT("a2")));

		// Spelled, the state still applies.
		const FString Enable = ReadLine(Blueprint, TEXT("\"c2\""));
		if (!Enable.IsEmpty())
		{
			Edit(Blueprint, Enable, Enable.Replace(TEXT(" :!enabledstate Disabled"), TEXT("")).Replace(TEXT("\"c2\")"), TEXT("\"c2\" :!enabledstate Enabled)")));
			ExpectNoError(TEXT("the edit that enables the call"));
			TestEqual(TEXT("the spelled state applies"), Disabled->GetDesiredEnabledState(), ENodeEnabledState::Enabled);
		}
	});

	// Review Focus 4: a Blueprint that already fails to compile takes an edit to one statement.
	It(TEXT("BrokenBlueprintEditTouchesOnlyEdit"), [this]()
	{
		// The checked messages are the compiler's English text.
		BlueprintDslTest::FScopedEnglishMessages English;
		UBlueprint& Blueprint = *Make(TEXT("Broken"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		const TArray<UEdGraphNode*> Edited = G.Chain(TEXT("DslEdit"), FIntPoint(0, 0), { TEXT("e1"), TEXT("e2") });
		UK2Node_CustomEvent* BrokenEvent = G.Event(TEXT("DslBroken"), FIntPoint(0, 400));
		// A by-reference input left unwired does not compile.
		UK2Node_CallFunction* Broken = G.Call(UKismetMathLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, Vector_UnwindEuler), FIntPoint(300, 400));
		G.Exec(BrokenEvent, Broken);
		// The compiler logs the error on every compile, before and after the edit.
		AddExpectedErrorPlain(TEXT("must have an input wired into it"), EAutomationExpectedErrorFlags::Contains, 0);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		if (!TestTrue(TEXT("the Blueprint fails to compile before the edit"), Blueprint.Status == BS_Error))
		{
			return;
		}
		const FString Line = ReadLine(Blueprint, TEXT("\"e2\""));
		if (Line.IsEmpty())
		{
			return;
		}
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Graph);
		const TSet<FString> LinksBefore = LinksOf(ObjectPtrDecay(Graph.Nodes));
		const FGraphDslWriteResult Result = Edit(Blueprint, Line, Line.Replace(TEXT("\"e2\""), TEXT("\"changed\"")));
		const FString Error = TakeError();
		TestTrue(FString::Printf(TEXT("the edit is not blamed for the existing errors (got: %s)"), *Error), Error.IsEmpty());
		for (const FString& Warning : Result.Warnings)
		{
			TestFalse(FString::Printf(TEXT("no warning blames the edit (got: %s)"), *Warning), Warning.Contains(TEXT("UnwindEuler")) || Warning.Contains(TEXT("compile")));
		}
		ExpectGranular(TEXT("the edit"), Result);
		ExpectKept(TEXT("after the edit"), Before, Graph);
		TestEqual(TEXT("no node is added or removed"), Graph.Nodes.Num(), Before.Num());
		TestEqualSensitive(TEXT("no link changes"), LinkList(LinksOf(ObjectPtrDecay(Graph.Nodes))), LinkList(LinksBefore));
		const UEdGraphPin* In = Edited[2]->FindPin(TEXT("InString"), EGPD_Input);
		TestEqualSensitive(TEXT("the edited statement holds the new value"), In ? In->DefaultValue : FString(), FString(TEXT("changed")));
		const UEdGraphPin* Untouched = Edited[1]->FindPin(TEXT("InString"), EGPD_Input);
		TestEqualSensitive(TEXT("its neighbour keeps its value"), Untouched ? Untouched->DefaultValue : FString(), FString(TEXT("e1")));
		TestTrue(TEXT("the Blueprint still fails to compile"), Blueprint.Status == BS_Error);
	});

	// D-3 (UE-406524): writes keep one box per comment, rather than adding a copy each time.
	It(TEXT("CommentsNotesRoundTrip"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("Comments"));
		Write(Blueprint, TEXT(
			"(event `DslBoxed`\n"
			"  ; Setup\n"
			"  (`KismetSystemLibrary.PrintString` \"a\")\n"
			"  (`KismetSystemLibrary.PrintString` \"b\" :!pinned true) ; check me\n"
			"  ;; inner\n"
			"  (`KismetSystemLibrary.PrintString` \"c\"))\n"));
		if (!TestTrue(TEXT("the setup write succeeds"), TakeError().IsEmpty()))
		{
			return;
		}
		auto Labels = [&Blueprint]()
		{
			TArray<FString> Out;
			for (const UEdGraphNode_Comment* Box : Boxes(Blueprint))
			{
				Out.Add(Box->NodeComment);
			}
			Out.Sort();
			return FString::Join(Out, TEXT(", "));
		};
		const FString Before = Labels();
		if (!TestEqual(TEXT("two boxes"), Before, FString(TEXT("inner, Setup"))))
		{
			return;
		}
		const FString Text = Read(Blueprint).Dsl;
		for (int32 Pass = 0; Pass < 3; ++Pass)
		{
			const FString Line = ReadLine(Blueprint, Pass == 0 ? TEXT("\"a\"") : *FString::Printf(TEXT("\"a%d\""), Pass));
			if (Line.IsEmpty())
			{
				return;
			}
			Edit(Blueprint, Line, Line.Replace(Pass == 0 ? TEXT("\"a\"") : *FString::Printf(TEXT("\"a%d\""), Pass), *FString::Printf(TEXT("\"a%d\""), Pass + 1)));
			ExpectNoError(TEXT("the edit"));
			TestEqual(FString::Printf(TEXT("edit %d keeps one box per comment"), Pass + 1), Labels(), Before);
		}
		RebuildAll(Blueprint, Read(Blueprint).Dsl);
		ExpectNoError(TEXT("the whole rebuild"));
		TestEqual(TEXT("the whole rebuild keeps one box per comment"), Labels(), Before);
		TestEqual(TEXT("one node keeps the note"), NotesReading(Blueprint, TEXT("check me")), 1);
		const FString After = Read(Blueprint).Dsl;
		TestEqualSensitive(TEXT("the text reads back as written, but for the edited value"), After, Text.Replace(TEXT("\"a\""), TEXT("\"a3\"")));
	});

	// A box whose only member the read shows without a statement of its own is not in the text, so a write keeps it.
	It(TEXT("BoxAroundInlinedValueSurvivesWrite"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("InlineBox"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		const TArray<UEdGraphNode*> Chain = G.Chain(TEXT("DslEdit"), FIntPoint(0, 0), { TEXT("e1") });
		UK2Node_CallFunction* Feeder = G.Call(UKismetStringLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetStringLibrary, Conv_IntToString), FIntPoint(300, 300));
		TestTrue(TEXT("the value feeds the print"), G.Wire(Feeder, TEXT("ReturnValue"), Chain[1], TEXT("InString")));
		UEdGraphNode_Comment* Box = G.Box(TEXT("DslValueBox"), FIntPoint(250, 250), FIntPoint(300, 200), { Feeder });
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Dsl = Read(Blueprint).Dsl;
		AddInfo(FString::Printf(TEXT("the read %s the box"), Dsl.Contains(TEXT("DslValueBox")) ? TEXT("shows") : TEXT("does not show")));
		RebuildAll(Blueprint, Dsl);
		ExpectNoError(TEXT("writing the read back"));
		int32 Kept = 0;
		for (const UEdGraphNode_Comment* Live : Boxes(Blueprint))
		{
			Kept += Live->NodeComment == TEXT("DslValueBox") ? 1 : 0;
		}
		AddInfo(FString::Printf(TEXT("the write %s the box object"), Graph.Nodes.Contains(Box) ? TEXT("kept") : TEXT("replaced or removed")));
		TestEqual(TEXT("the box around the value is kept"), Kept, 1);
		TestEqualSensitive(TEXT("and the read is unchanged"), Read(Blueprint).Dsl, Dsl);
	});

	// A value an unread node still uses stays when the entry that also reached it no longer does.
	It(TEXT("ValueSharedWithUnreadNodeSurvives"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("SharedValue"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		const TArray<UEdGraphNode*> Chain = G.Chain(TEXT("DslEdit"), FIntPoint(0, 0), { TEXT("e1") });
		UK2Node_CallFunction* Feeder = G.Call(UKismetStringLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetStringLibrary, Conv_IntToString), FIntPoint(300, 300));
		UK2Node_CallFunction* Island = G.Print(TEXT("island"), FIntPoint(600, 900));
		TestTrue(TEXT("the value feeds the entry's print"), G.Wire(Feeder, TEXT("ReturnValue"), Chain[1], TEXT("InString")));
		TestTrue(TEXT("and the unread print"), G.Wire(Feeder, TEXT("ReturnValue"), Island, TEXT("InString")));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		TestFalse(TEXT("the read does not show the unread print"), Read(Blueprint).Dsl.Contains(TEXT("\"island\"")));

		RebuildAll(Blueprint, TEXT("(event `DslEdit`\n  (`KismetSystemLibrary.PrintString` \"e2\"))\n"));
		ExpectNoError(TEXT("the write that drops the value from the entry"));
		TestTrue(TEXT("the unread print is kept"), Graph.Nodes.Contains(Island));
		TestTrue(TEXT("the value it uses is kept"), Graph.Nodes.Contains(Feeder));
		TestTrue(TEXT("and still feeds it"), IsLinked(Feeder->FindPin(TEXT("ReturnValue")), Island->FindPin(TEXT("InString"))));
	});

	// A collapsed-node statement an edit matches keeps the enabled state its text does not spell.
	It(TEXT("MatchedCollapsedKeepsEnabledState"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("CollapsedState"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		const TArray<UEdGraphNode*> Chain = G.Chain(TEXT("DslEnabled"), FIntPoint(0, 0), { TEXT("a") });
		UK2Node_Composite* Composite = G.Spawn<UK2Node_Composite>(FIntPoint(600, 0));
		FBlueprintEditorUtils::RenameGraph(Composite->BoundGraph, TEXT("DslBox"));
		Composite->GetEntryNode()->CreateUserDefinedPin(TEXT("execute"), PinType(UEdGraphSchema_K2::PC_Exec), EGPD_Output);
		Composite->GetExitNode()->CreateUserDefinedPin(TEXT("then"), PinType(UEdGraphSchema_K2::PC_Exec), EGPD_Input);
		Composite->ReconstructNode();
		G.Wire(Composite->GetEntryNode(), TEXT("execute"), Composite->GetExitNode(), TEXT("then"));
		TestTrue(TEXT("the print runs the collapsed node"), G.Exec(Chain[1], Composite));
		Composite->SetEnabledState(ENodeEnabledState::Disabled, /*bUserAction*/ true);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);

		const FString Spelled = ReadLine(Blueprint, TEXT("`Collapsed|DslBox`"));
		if (!TestTrue(FString::Printf(TEXT("the read spells the disabled collapsed node (got: %s)"), *Spelled), Spelled.Contains(TEXT(":!enabledstate Disabled"))))
		{
			return;
		}
		ExpectGranular(TEXT("the edit without the keyword"), Edit(Blueprint, Spelled, Spelled.Replace(TEXT(" :!enabledstate Disabled"), TEXT(""))));
		ExpectNoError(TEXT("the edit without the keyword"));
		TestTrue(TEXT("the collapsed node is kept"), Graph.Nodes.Contains(Composite));
		TestEqual(TEXT("it stays Disabled"), Composite->GetDesiredEnabledState(), ENodeEnabledState::Disabled);
	});

	// A parent call to a development-only function returns to a fresh parent call's state, which is Enabled.
	It(TEXT("ParentCallDefaultStateIsFreshNodes"), [this]()
	{
		UFunction* Function = AActor::StaticClass()->FindFunctionByName(TEXT("ReceiveBeginPlay"));
		if (!TestNotNull(TEXT("the BeginPlay event function"), Function))
		{
			return;
		}
		check(Function);
		const bool bHadMeta = Function->HasMetaData(FBlueprintMetadata::MD_DevelopmentOnly);
		Function->SetMetaData(FBlueprintMetadata::MD_DevelopmentOnly, TEXT("true"));
		ON_SCOPE_EXIT
		{
			if (!bHadMeta)
			{
				Function->RemoveMetaData(FBlueprintMetadata::MD_DevelopmentOnly);
			}
		};
		UBlueprint& Blueprint = *Make(TEXT("ParentState"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		UK2Node_CustomEvent* Event = G.Event(TEXT("DslParent"), FIntPoint(0, 0));
		UK2Node_CallParentFunction* Parent = NewObject<UK2Node_CallParentFunction>(&Graph);
		Parent->SetFromFunction(Function);
		Graph.AddNode(Parent, /*bFromUI*/ false, /*bSelectNewNode*/ false);
		Parent->CreateNewGuid();
		Parent->PostPlacedNewNode();
		Parent->AllocateDefaultPins();
		Parent->NodePosX = 300;
		if (!TestEqual(TEXT("a fresh parent call is Enabled"), Parent->GetDesiredEnabledState(), ENodeEnabledState::Enabled)
			|| !TestTrue(TEXT("the event runs the parent call"), G.Exec(Event, Parent)))
		{
			return;
		}
		Parent->SetEnabledState(ENodeEnabledState::Enabled, /*bUserAction*/ true);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Dsl = Read(Blueprint).Dsl;
		AddInfo(FString::Printf(TEXT("the read: %s"), *Dsl));
		TestFalse(FString::Printf(TEXT("a parent call at a fresh node's state spells none (got: %s)"), *Dsl), Dsl.Contains(TEXT(":!enabledstate")));
		RebuildAll(Blueprint, Dsl.Replace(TEXT(" :!enabledstate Enabled"), TEXT("")));
		ExpectNoError(TEXT("the write without the keyword"));
		UK2Node_CallParentFunction* After = nullptr;
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			After = After ? After : Cast<UK2Node_CallParentFunction>(Node);
		}
		TestTrue(TEXT("the parent call is Enabled after the write"), After && After->GetDesiredEnabledState() == ENodeEnabledState::Enabled);
	});
}

} // namespace BlueprintDslPreserveTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
