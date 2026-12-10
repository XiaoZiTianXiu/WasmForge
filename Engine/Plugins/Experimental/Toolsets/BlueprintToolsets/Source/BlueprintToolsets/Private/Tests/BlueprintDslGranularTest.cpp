// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslTestFixture.h"
#include "BlueprintDslToolset.h"

#include "BlueprintEditorLibrary/BlueprintReferences.h"
#include "BlueprintFunctionNodeSpawner.h"
#include "BlueprintNodeBinder.h"
#include "BlueprintReferences/BlueprintReferenceGrammar.h"
#include "EdGraphNode_Comment.h"
#include "GameFramework/Actor.h"
#include "GraphDsl/DslCommentHeader.h"
#include "K2Node_Composite.h"
#include "K2Node_CreateDelegate.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_Knot.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_MakeArray.h"
#include "K2Node_SwitchInteger.h"
#include "K2Node_Tunnel.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetStringLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet/KismetTextLibrary.h"
#include "Misc/App.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslGranularTestScope
{

using namespace BlueprintDslTest;

namespace
{
	// What a write must leave alone on a node it keeps: the object, its identity and its place.
	struct FNodeIdentity
	{
		FGuid Guid;
		FIntPoint Position;
	};

	TMap<UEdGraphNode*, FNodeIdentity> IdentitiesOf(const UEdGraph& Graph)
	{
		TMap<UEdGraphNode*, FNodeIdentity> Out;
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			if (Node)
			{
				Out.Add(Node, { Node->NodeGuid, FIntPoint(Node->NodePosX, Node->NodePosY) });
			}
		}
		return Out;
	}

	FString PinKey(const UEdGraphPin& Pin)
	{
		return FString::Printf(TEXT("%s.%s"), *Pin.GetOwningNode()->NodeGuid.ToString(), *Pin.PinName.ToString());
	}

	// Every link once, from its output side, by node GUID and pin name.
	TSet<FString> LinksOf(const UEdGraph& Graph)
	{
		TSet<FString> Out;
		for (const UEdGraphNode* Node : Graph.Nodes)
		{
			for (const UEdGraphPin* Pin : Node ? Node->Pins : TArray<UEdGraphPin*>())
			{
				if (Pin && Pin->Direction == EGPD_Output)
				{
					for (const UEdGraphPin* Linked : Pin->LinkedTo)
					{
						Out.Add(FString::Printf(TEXT("%s -> %s"), *PinKey(*Pin), *PinKey(*Linked)));
					}
				}
			}
		}
		return Out;
	}

	// Every input pin's default, by node GUID and pin name.
	TMap<FString, FString> DefaultsOf(const UEdGraph& Graph)
	{
		TMap<FString, FString> Out;
		for (const UEdGraphNode* Node : Graph.Nodes)
		{
			for (const UEdGraphPin* Pin : Node ? Node->Pins : TArray<UEdGraphPin*>())
			{
				if (Pin && Pin->Direction == EGPD_Input)
				{
					Out.Add(PinKey(*Pin), FString::Printf(TEXT("%s|%s|%s"),
						*Pin->DefaultValue, *Pin->DefaultTextValue.ToString(), *GetPathNameSafe(Pin->DefaultObject)));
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

	UEdGraphNode* NextOnExec(const UEdGraphNode* Node)
	{
		const UEdGraphPin* Then = Node ? Node->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output) : nullptr;
		return Then && !Then->LinkedTo.IsEmpty() ? Then->LinkedTo[0]->GetOwningNode() : nullptr;
	}

	// The custom event named Name in Graph.
	UK2Node_CustomEvent* EventNamed(const UEdGraph& Graph, const TCHAR* Name)
	{
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			UK2Node_CustomEvent* Event = Cast<UK2Node_CustomEvent>(Node);
			if (Event && Event->CustomFunctionName == FName(Name))
			{
				return Event;
			}
		}
		return nullptr;
	}

	// The nodes execution passes from Start's then pin, knots skipped, in order.
	TArray<UEdGraphNode*> ExecChain(const UEdGraphNode* Start)
	{
		TArray<UEdGraphNode*> Chain;
		const UEdGraphNode* Node = Start;
		while (Node && Chain.Num() < 64)
		{
			const UEdGraphPin* Out = Cast<UK2Node_Knot>(Node)
				? CastChecked<UK2Node_Knot>(Node)->GetOutputPin()
				: Node->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output);
			UEdGraphNode* Next = Out && !Out->LinkedTo.IsEmpty() ? Out->LinkedTo[0]->GetOwningNode() : nullptr;
			if (Next && !Cast<UK2Node_Knot>(Next))
			{
				Chain.Add(Next);
			}
			Node = Next;
		}
		return Chain;
	}

	const UEdGraphPin* InputNamed(const UEdGraphNode* Node, const TCHAR* Name)
	{
		return Node ? Node->FindPin(FName(Name), EGPD_Input) : nullptr;
	}

	// The PrintString call whose InString default is Text.
	UEdGraphNode* PrintOf(const UEdGraph& Graph, const TCHAR* Text)
	{
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
			const UEdGraphPin* In = InputNamed(Call, TEXT("InString"));
			if (Call && Call->GetTargetFunction() && Call->GetTargetFunction()->GetFName() == TEXT("PrintString")
				&& In && In->DefaultValue.Equals(Text, ESearchCase::CaseSensitive))
			{
				return Node;
			}
		}
		return nullptr;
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

	FString PrintsDoc(const TCHAR* Entry, const TArray<FString>& Texts)
	{
		FString Doc = FString::Printf(TEXT("(event `%s`"), Entry);
		for (const FString& Text : Texts)
		{
			Doc += FString::Printf(TEXT("\n  (`KismetSystemLibrary.PrintString` \"%s\")"), *Text);
		}
		return Doc + TEXT(")\n");
	}

	// Builds what no document writes: knots, collapsed graphs, comment boxes and hand-placed calls.
	struct FBuilder
	{
		UEdGraph& Graph;
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();

		template <typename TNode>
		TNode* Spawn(UEdGraph* InGraph = nullptr)
		{
			UEdGraph* Target = InGraph ? InGraph : &Graph;
			TNode* Node = NewObject<TNode>(Target);
			Target->AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			Node->CreateNewGuid();
			Node->PostPlacedNewNode();
			Node->AllocateDefaultPins();
			return Node;
		}

		UK2Node_CustomEvent* Event(const TCHAR* Name, FIntPoint Pos)
		{
			UK2Node_CustomEvent* Node = Spawn<UK2Node_CustomEvent>();
			Node->CustomFunctionName = FName(Name);
			Node->NodePosX = Pos.X;
			Node->NodePosY = Pos.Y;
			Node->ReconstructNode();
			return Node;
		}

		UK2Node_CallFunction* Call(UClass* Owner, FName Function, FIntPoint Pos, UEdGraph* InGraph = nullptr)
		{
			UEdGraph* Target = InGraph ? InGraph : &Graph;
			UK2Node_CallFunction* Node = NewObject<UK2Node_CallFunction>(Target);
			Node->FunctionReference.SetExternalMember(Function, Owner);
			Target->AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			Node->CreateNewGuid();
			Node->PostPlacedNewNode();
			Node->AllocateDefaultPins();
			Node->NodePosX = Pos.X;
			Node->NodePosY = Pos.Y;
			return Node;
		}

		UK2Node_CallFunction* Print(const TCHAR* Text, FIntPoint Pos, UEdGraph* InGraph = nullptr)
		{
			UK2Node_CallFunction* Node = Call(UKismetSystemLibrary::StaticClass(), TEXT("PrintString"), Pos, InGraph);
			Set(Node, TEXT("InString"), Text);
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
	};
}

BEGIN_DEFINE_SPEC(FBlueprintDslGranularSpec, "GraphDsl.Blueprint.Granular", BlueprintDslTest::SpecFlags)
	FTempBlueprints Temp;
	TUniquePtr<UE::ToolsetRegistry::FToolCallExceptionHandler> Errors;

	UBlueprint* Make(const TCHAR* Name) { return Temp.Make(TEXT("GraphDslGranular"), Name); }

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

	// The read's line holding Marker, failing the case when there is not exactly one.
	FString ReadLine(UBlueprint& Blueprint, const FString& Marker, const FString& Scope = FString())
	{
		const FString Dsl = Read(Blueprint, Scope).Dsl;
		const FString Line = LineWith(Dsl, Marker);
		TestFalse(FString::Printf(TEXT("one line holds %s in:\n%s"), *Marker, *Dsl), Line.IsEmpty());
		return Line;
	}

	// Fails for each node of Before that the write replaced, renamed or moved.
	void ExpectKept(const TMap<UEdGraphNode*, FNodeIdentity>& Before, const UEdGraph& Graph, const TSet<UEdGraphNode*>& Except = {})
	{
		for (const TPair<UEdGraphNode*, FNodeIdentity>& Pair : Before)
		{
			if (Except.Contains(Pair.Key))
			{
				continue;
			}
			const FString Name = Pair.Key->GetName();
			if (!TestTrue(FString::Printf(TEXT("%s is still in the graph"), *Name), Graph.Nodes.Contains(Pair.Key)))
			{
				continue;
			}
			TestEqualSensitive(FString::Printf(TEXT("%s keeps its GUID"), *Name), Pair.Key->NodeGuid.ToString(), Pair.Value.Guid.ToString());
			TestEqualSensitive(FString::Printf(TEXT("%s keeps its position"), *Name),
				FIntPoint(Pair.Key->NodePosX, Pair.Key->NodePosY).ToString(), Pair.Value.Position.ToString());
		}
	}

	void ExpectGranular(const FGraphDslWriteResult& Result)
	{
		TestEqual(TEXT("no entry fell back to a rebuild"), Result.EntryFallbacks, 0);
		for (const FString& Warning : Result.Warnings)
		{
			TestFalse(FString::Printf(TEXT("no rebuild warning (got: %s)"), *Warning), Warning.Contains(TEXT("full-rebuild")));
		}
	}

	// Writes five prints into DslGran and returns their nodes in order.
	TArray<UEdGraphNode*> WriteFive(UBlueprint& Blueprint)
	{
		Write(Blueprint, PrintsDoc(TEXT("DslGran"), { TEXT("s1"), TEXT("s2"), TEXT("s3"), TEXT("s4"), TEXT("s5") }));
		TArray<UEdGraphNode*> Prints;
		for (const TCHAR* Text : { TEXT("s1"), TEXT("s2"), TEXT("s3"), TEXT("s4"), TEXT("s5") })
		{
			Prints.Add(PrintOf(EventGraphOf(Blueprint), Text));
		}
		TestFalse(TEXT("the five prints were written"), Prints.Contains(nullptr));
		return Prints;
	}

	// The one node of type TNode in Graph, failing the case when there is not exactly one.
	template <typename TNode>
	TNode* SoleNodeOf(const UEdGraph& Graph, const TCHAR* What)
	{
		TNode* Found = nullptr;
		int32 Count = 0;
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			if (TNode* Candidate = Cast<TNode>(Node))
			{
				Found = Candidate;
				++Count;
			}
		}
		TestEqual(FString::Printf(TEXT("one %s"), What), Count, 1);
		return Count == 1 ? Found : nullptr;
	}

	// Replaces the read's first entry with Entry through Edit, so its matched statements keep their nodes.
	FGraphDslWriteResult EditFirstEntry(UBlueprint& Blueprint, const FString& Entry)
	{
		const FString Dsl = Read(Blueprint).Dsl;
		int32 EntryEnd = Dsl.Find(TEXT("\n\n"), ESearchCase::CaseSensitive);
		if (EntryEnd == INDEX_NONE)
		{
			EntryEnd = Dsl.Len();
		}
		return Edit(Blueprint, Dsl.Left(EntryEnd).TrimEnd(), Entry.TrimEnd());
	}
END_DEFINE_SPEC(FBlueprintDslGranularSpec)

void FBlueprintDslGranularSpec::Define()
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

	It(TEXT("InsertMiddleKeepsIdentity"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("InsertMiddle"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		const TArray<UEdGraphNode*> Prints = WriteFive(Blueprint);
		const FString Line = ReadLine(Blueprint, TEXT("\"s2\""));
		if (Prints.Contains(nullptr) || Line.IsEmpty())
		{
			return;
		}
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Graph);
		const TSet<FString> LinksBefore = LinksOf(Graph);

		const FGraphDslWriteResult Result = Edit(Blueprint, Line, Line + TEXT("\n") + Line.Replace(TEXT("\"s2\""), TEXT("\"inserted\"")));
		ExpectGranular(Result);
		TestEqual(TEXT("exactly one node is new"), Graph.Nodes.Num(), Before.Num() + 1);
		ExpectKept(Before, Graph);
		UEdGraphNode* Inserted = PrintOf(Graph, TEXT("inserted"));
		if (!TestNotNull(TEXT("the inserted print"), Inserted))
		{
			return;
		}
		check(Inserted);
		const TSet<FString> LinksAfter = LinksOf(Graph);
		const TSet<FString> Expected = {
			FString::Printf(TEXT("%s.then -> %s.execute"), *Prints[1]->NodeGuid.ToString(), *Inserted->NodeGuid.ToString()),
			FString::Printf(TEXT("%s.then -> %s.execute"), *Inserted->NodeGuid.ToString(), *Prints[2]->NodeGuid.ToString()),
		};
		TestEqual(FString::Printf(TEXT("only the neighbours' links are new:\n%s"), *LinkList(LinksAfter.Difference(LinksBefore))),
			LinksAfter.Difference(LinksBefore).Num() == Expected.Num() && LinksAfter.Difference(LinksBefore).Includes(Expected), true);
		const TSet<FString> Dropped = LinksBefore.Difference(LinksAfter);
		TestEqualSensitive(TEXT("only the link between the neighbours is gone"), LinkList(Dropped),
			FString::Printf(TEXT("%s.then -> %s.execute"), *Prints[1]->NodeGuid.ToString(), *Prints[2]->NodeGuid.ToString()));
		// Placed beside its predecessor, on a spot no other node holds (G-11).
		TestTrue(TEXT("the new node sits right of its predecessor"), Inserted->NodePosX > Prints[1]->NodePosX);
		for (const UEdGraphNode* Other : Graph.Nodes)
		{
			TestFalse(FString::Printf(TEXT("the new node does not share %s's spot"), *Other->GetName()),
				Other != Inserted && Other->NodePosX == Inserted->NodePosX && Other->NodePosY == Inserted->NodePosY);
		}
	});

	It(TEXT("ChangedPinValueKeepsNode"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("ChangedValue"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		const TArray<UEdGraphNode*> Prints = WriteFive(Blueprint);
		const FString Line = ReadLine(Blueprint, TEXT("\"s3\""));
		if (Prints.Contains(nullptr) || Line.IsEmpty())
		{
			return;
		}
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Graph);
		const TSet<FString> LinksBefore = LinksOf(Graph);
		ExpectGranular(Edit(Blueprint, Line, Line.Replace(TEXT("\"s3\""), TEXT("\"changed\""))));
		TestEqual(TEXT("no node added or removed"), Graph.Nodes.Num(), Before.Num());
		ExpectKept(Before, Graph);
		const UEdGraphPin* In = InputNamed(Prints[2], TEXT("InString"));
		TestEqualSensitive(TEXT("the same node holds the new default"), In ? In->DefaultValue : FString(), FString(TEXT("changed")));
		TestEqualSensitive(TEXT("no link changed"), LinkList(LinksOf(Graph)), LinkList(LinksBefore));
	});

	It(TEXT("DeleteStatementRemovesOnlyIts"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("DeleteOne"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		Write(Blueprint, TEXT(
			"(event `DslGran`\n"
			"  (`KismetSystemLibrary.PrintString` \"a\")\n"
			"  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Concat_StrStr` \"x\" \"y\"))\n"
			"  (`KismetSystemLibrary.PrintString` \"c\"))\n"));
		UEdGraphNode* First = PrintOf(Graph, TEXT("a"));
		UEdGraphNode* Last = PrintOf(Graph, TEXT("c"));
		UEdGraphNode* Middle = NextOnExec(First);
		const FString Line = ReadLine(Blueprint, TEXT("Concat_StrStr"));
		if (!TestNotNull(TEXT("first print"), First) || !TestNotNull(TEXT("middle print"), Middle) || Line.IsEmpty())
		{
			return;
		}
		const UEdGraphPin* MiddleIn = InputNamed(Middle, TEXT("InString"));
		UEdGraphNode* Concat = MiddleIn && !MiddleIn->LinkedTo.IsEmpty() ? MiddleIn->LinkedTo[0]->GetOwningNode() : nullptr;
		if (!TestNotNull(TEXT("the concat feeding the middle print"), Concat))
		{
			return;
		}
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Graph);
		ExpectGranular(Edit(Blueprint, TEXT("\n") + Line, FString()));
		TestEqual(TEXT("two nodes are gone"), Graph.Nodes.Num(), Before.Num() - 2);
		TestFalse(TEXT("the deleted print is gone"), Graph.Nodes.Contains(Middle));
		TestFalse(TEXT("its feeder is gone"), Graph.Nodes.Contains(Concat));
		ExpectKept(Before, Graph, { Middle, Concat });
		TestTrue(TEXT("its neighbours are linked"), NextOnExec(First) == Last);
	});

	It(TEXT("AddEntryKeepsCollapsedElsewhere"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("AddEntry"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		UK2Node_CustomEvent* Event = G.Event(TEXT("DslKeep"), FIntPoint(0, 0));
		UK2Node_Composite* Composite = G.Spawn<UK2Node_Composite>();
		FBlueprintEditorUtils::RenameGraph(Composite->BoundGraph, TEXT("Do Stuff"));
		UK2Node_Tunnel* Entry = Composite->GetEntryNode();
		UK2Node_Tunnel* Exit = Composite->GetExitNode();
		Entry->CreateUserDefinedPin(TEXT("execute"), PinType(UEdGraphSchema_K2::PC_Exec), EGPD_Output);
		Exit->CreateUserDefinedPin(TEXT("then"), PinType(UEdGraphSchema_K2::PC_Exec), EGPD_Input);
		Composite->ReconstructNode();
		UK2Node_CallFunction* Inner = G.Print(TEXT("inner"), FIntPoint(300, 0), Composite->BoundGraph);
		TestTrue(TEXT("event into the composite"), G.Exec(Event, Composite));
		TestTrue(TEXT("tunnel into the inner print"), G.Wire(Entry, TEXT("execute"), Inner, TEXT("execute")));
		TestTrue(TEXT("inner print out of the tunnel"), G.Wire(Inner, TEXT("then"), Exit, TEXT("then")));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);

		// An entry added by an edit rebuilds only itself.
		ExpectGranular(Edit(Blueprint, TEXT("(event `DslKeep`"),
			TEXT("(event `DslAdded`\n  (`KismetSystemLibrary.PrintString` \"added\"))\n\n(event `DslKeep`")));
		TestTrue(TEXT("the edit wrote the new entry"), EventNamed(Graph, TEXT("DslAdded")) != nullptr);
		TestTrue(TEXT("the collapsed graph survives the edit"), Graph.Nodes.Contains(Composite));
		TestTrue(TEXT("and keeps its inner node"), Composite->BoundGraph && Composite->BoundGraph->Nodes.Contains(Inner));

		// A whole-document read, then a write of the event graph alone, its entries in read order (G-4).
		const FString Whole = Read(Blueprint).Dsl;
		auto EntryText = [&Whole](const TCHAR* Name, int32& OutAt)
		{
			OutAt = Whole.Find(FString::Printf(TEXT("(event `%s`"), Name), ESearchCase::CaseSensitive);
			const int32 End = OutAt == INDEX_NONE ? INDEX_NONE : Whole.Find(TEXT("\n\n"), ESearchCase::CaseSensitive, ESearchDir::FromStart, OutAt);
			return OutAt == INDEX_NONE ? FString() : (End == INDEX_NONE ? Whole.Mid(OutAt) : Whole.Mid(OutAt, End - OutAt + 1));
		};
		int32 KeepAt = INDEX_NONE;
		int32 AddedAt = INDEX_NONE;
		const FString KeepText = EntryText(TEXT("DslKeep"), KeepAt);
		const FString AddedText = EntryText(TEXT("DslAdded"), AddedAt);
		if (!TestTrue(FString::Printf(TEXT("the read holds both entries:\n%s"), *Whole), KeepAt != INDEX_NONE && AddedAt != INDEX_NONE))
		{
			return;
		}
		const FString Scoped = (KeepAt < AddedAt ? KeepText + TEXT("\n") + AddedText : AddedText + TEXT("\n") + KeepText)
			+ TEXT("\n(event `DslSecond`\n  (`KismetSystemLibrary.PrintString` \"second\"))\n");
		ExpectGranular(Write(Blueprint, Scoped, GraphScope()));
		TestTrue(TEXT("the write wrote the second entry"), EventNamed(Graph, TEXT("DslSecond")) != nullptr);
		TestTrue(TEXT("the collapsed graph survives the scoped write"), Graph.Nodes.Contains(Composite));
		TestTrue(TEXT("and keeps its inner node after the write"), Composite->BoundGraph && Composite->BoundGraph->Nodes.Contains(Inner));
	});

	It(TEXT("EmptyBodyClearsChain"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("EmptyBody"));
		AddOwnFunction(Blueprint, TEXT("DslEmptyFn"), TEXT("Test"));
		UEdGraph* Function = FindFunctionGraph(Blueprint, TEXT("DslEmptyFn"));
		if (!TestNotNull(TEXT("function graph"), Function))
		{
			return;
		}
		check(Function);
		auto ExpectEmptied = [this](const UEdGraph& InGraph, const UEdGraphNode* EntryNode, const TCHAR* What, const FString& Error)
		{
			// Refusing is acceptable; reporting success with the chain still wired is not.
			if (!Error.IsEmpty())
			{
				AddInfo(FString::Printf(TEXT("%s was refused: %s"), What, *Error));
				return;
			}
			const UEdGraphPin* Then = EntryNode ? EntryNode->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output) : nullptr;
			TestTrue(FString::Printf(TEXT("%s: the entry runs nothing"), What), Then && Then->LinkedTo.IsEmpty());
			int32 Calls = 0;
			for (const UEdGraphNode* Node : InGraph.Nodes)
			{
				Calls += Cast<UK2Node_CallFunction>(Node) != nullptr;
			}
			TestEqual(FString::Printf(TEXT("%s: the old calls are gone"), What), Calls, 0);
		};

		// An edit that empties a function.
		Write(Blueprint, TEXT("(fn `DslEmptyFn`\n  (`KismetSystemLibrary.PrintString` \"a\")\n  (`KismetSystemLibrary.PrintString` \"b\"))\n"));
		const FString FnText = Read(Blueprint).Dsl;
		const int32 FnAt = FnText.Find(TEXT("(fn `DslEmptyFn`"), ESearchCase::CaseSensitive);
		const int32 FnEnd = FnAt == INDEX_NONE ? INDEX_NONE : FnText.Find(TEXT("\"b\"))"), ESearchCase::CaseSensitive, ESearchDir::FromStart, FnAt);
		if (!TestTrue(FString::Printf(TEXT("the read holds the function body:\n%s"), *FnText), FnAt != INDEX_NONE && FnEnd != INDEX_NONE))
		{
			return;
		}
		Edit(Blueprint, FnText.Mid(FnAt, FnEnd + 5 - FnAt), TEXT("(fn `DslEmptyFn`)"));
		UEdGraphNode* FnEntry = nullptr;
		for (UEdGraphNode* Node : Function->Nodes)
		{
			FnEntry = Cast<UK2Node_FunctionEntry>(Node) ? Node : FnEntry;
		}
		ExpectEmptied(*Function, FnEntry, TEXT("the function edit"), TakeError());

		// A write that empties an event.
		UEdGraph& Graph = EventGraphOf(Blueprint);
		Write(Blueprint, PrintsDoc(TEXT("DslGran"), { TEXT("a"), TEXT("b") }));
		Write(Blueprint, TEXT("(event `DslGran`)\n"));
		ExpectEmptied(Graph, EventNamed(Graph, TEXT("DslGran")), TEXT("the event write"), TakeError());
	});

	It(TEXT("DuplicateStatementsKeepOrder"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("Duplicates"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		Write(Blueprint, PrintsDoc(TEXT("DslGran"), { TEXT("a"), TEXT("a"), TEXT("b"), TEXT("a") }));
		const UK2Node_CustomEvent* Event = EventNamed(Graph, TEXT("DslGran"));
		const TArray<UEdGraphNode*> Chain = ExecChain(Event);
		const FString Line = ReadLine(Blueprint, TEXT("\"b\""));
		if (!TestEqual(TEXT("four statements"), Chain.Num(), 4) || Line.IsEmpty())
		{
			return;
		}
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Graph);
		// A copy of a duplicated statement, inserted between the duplicates and the rest.
		const FString Dup = Line.Replace(TEXT("\"b\""), TEXT("\"a\""));
		ExpectGranular(Edit(Blueprint, Line, Dup + TEXT("\n") + Line));
		ExpectKept(Before, Graph);
		const TArray<UEdGraphNode*> After = ExecChain(Event);
		if (!TestEqual(TEXT("five statements"), After.Num(), 5))
		{
			return;
		}
		// Whichever copy is new, the kept nodes run in their old order.
		TArray<UEdGraphNode*> Kept = After.FilterByPredicate([&Before](UEdGraphNode* Node) { return Before.Contains(Node); });
		TestTrue(TEXT("the kept nodes keep their order"), Kept == Chain);
		TestEqual(TEXT("one node is new"), After.Num() - Kept.Num(), 1);
		const UEdGraphPin* Third = InputNamed(After[3], TEXT("InString"));
		TestEqualSensitive(TEXT("b runs fourth"), Third ? Third->DefaultValue : FString(), FString(TEXT("b")));
	});

	It(TEXT("UndoRestoresWrite"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("Undo"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		const TArray<UEdGraphNode*> Prints = WriteFive(Blueprint);
		const FString First = ReadLine(Blueprint, TEXT("\"s1\""));
		const FString Line = ReadLine(Blueprint, TEXT("\"s4\""));
		if (Prints.Contains(nullptr) || First.IsEmpty() || Line.IsEmpty() || !TestNotNull(TEXT("an editor"), GEditor))
		{
			return;
		}
		const int32 CountBefore = Graph.Nodes.Num();
		const TSet<FString> LinksBefore = LinksOf(Graph);
		const TMap<FString, FString> DefaultsBefore = DefaultsOf(Graph);
		// One edit that changes a value and inserts a statement.
		ExpectGranular(Edit(Blueprint, {
			{ First, First + TEXT("\n") + First.Replace(TEXT("\"s1\""), TEXT("\"extra\"")) },
			{ Line, Line.Replace(TEXT("\"s4\""), TEXT("\"four\"")) } }));
		TestEqual(TEXT("the edit added a node"), Graph.Nodes.Num(), CountBefore + 1);
		GEditor->UndoTransaction();
		TestEqual(TEXT("undo restores the node count"), Graph.Nodes.Num(), CountBefore);
		TestEqualSensitive(TEXT("undo restores the links"), LinkList(LinksOf(Graph)), LinkList(LinksBefore));
		const TMap<FString, FString> DefaultsAfter = DefaultsOf(Graph);
		TestEqual(TEXT("undo restores every pin default"), DefaultsAfter.OrderIndependentCompareEqual(DefaultsBefore), true);
		const UEdGraphPin* In = InputNamed(Prints[3], TEXT("InString"));
		TestEqualSensitive(TEXT("the changed value is back"), In ? In->DefaultValue : FString(), FString(TEXT("s4")));
	});

	It(TEXT("OpenEditorKeepsIdentity"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("OpenEditor"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		const TArray<UEdGraphNode*> Prints = WriteFive(Blueprint);
		const FString Line = ReadLine(Blueprint, TEXT("\"s2\""));
		if (Prints.Contains(nullptr) || Line.IsEmpty())
		{
			return;
		}
		UAssetEditorSubsystem* Editors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		const bool bCanOpen = Editors && FApp::CanEverRender();
		if (bCanOpen)
		{
			TestTrue(TEXT("the Blueprint editor opens"), Editors->OpenEditorForAsset(&Blueprint));
		}
		else
		{
			AddInfo(TEXT("This process cannot render; the edit runs without an open Blueprint editor."));
		}
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Graph);
		ExpectGranular(Edit(Blueprint, Line, Line + TEXT("\n") + Line.Replace(TEXT("\"s2\""), TEXT("\"open\""))));
		if (bCanOpen)
		{
			Editors->CloseAllEditorsForAsset(&Blueprint);
		}
		TestEqual(TEXT("exactly one node is new"), Graph.Nodes.Num(), Before.Num() + 1);
		ExpectKept(Before, Graph);
	});

	It(TEXT("ExecKnotSurvivesNeighbourEdit"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("ExecKnot"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		UK2Node_CustomEvent* Event = G.Event(TEXT("DslGran"), FIntPoint(0, 0));
		TArray<UK2Node_CallFunction*> Prints;
		for (int32 Index = 0; Index < 5; ++Index)
		{
			Prints.Add(G.Print(*FString::Printf(TEXT("s%d"), Index + 1), FIntPoint(300 * (Index + 1), 0)));
		}
		UK2Node_Knot* Knot = G.Spawn<UK2Node_Knot>();
		Knot->NodePosX = 750;
		Knot->NodePosY = 100;
		G.Exec(Event, Prints[0]);
		G.Exec(Prints[0], Prints[1]);
		TestTrue(TEXT("statement 2 into the knot"), G.Wire(Prints[1], TEXT("then"), Knot, TEXT("InputPin")));
		TestTrue(TEXT("the knot into statement 3"), G.Wire(Knot, TEXT("OutputPin"), Prints[2], TEXT("execute")));
		G.Exec(Prints[2], Prints[3]);
		G.Exec(Prints[3], Prints[4]);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Line = ReadLine(Blueprint, TEXT("\"s4\""));
		if (Line.IsEmpty())
		{
			return;
		}
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Graph);
		ExpectGranular(Edit(Blueprint, Line, Line.Replace(TEXT("\"s4\""), TEXT("\"four\""))));
		ExpectKept(Before, Graph);
		if (!TestTrue(TEXT("the knot survives"), Graph.Nodes.Contains(Knot)))
		{
			return;
		}
		TestTrue(TEXT("statement 2 still runs into the knot"), Knot->GetInputPin()->LinkedTo.Contains(Prints[1]->GetThenPin()));
		TestTrue(TEXT("the knot still runs statement 3"), Knot->GetOutputPin()->LinkedTo.Contains(Prints[2]->GetExecPin()));
	});

	// Restoring the knot breaks the macro instance's direct link, which reconstructs the instance and replaces its pins.
	It(TEXT("DataKnotIntoMacroSurvivesNeighbourEdit"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("MacroKnot"));
		AddObjectVariable(Blueprint, TEXT("DslOwner"), AActor::StaticClass(), false);
		UEdGraph& Graph = EventGraphOf(Blueprint);
		Write(Blueprint,
			TEXT("(event `DslMacroKnot`\n")
			TEXT("  (`KismetSystemLibrary.PrintString` \"s1\")\n")
			TEXT("  (`/Engine/EditorBlueprintResources/StandardMacros.IsValid` (`self.DslOwner`)\n")
			TEXT("    (:`Is Valid`\n")
			TEXT("      (`KismetSystemLibrary.PrintString` \"valid\"))))\n"));
		TestEqualSensitive(TEXT("the seed applies"), TakeError(), FString());
		UK2Node_MacroInstance* Macro = SoleNodeOf<UK2Node_MacroInstance>(Graph, TEXT("macro instance"));
		UEdGraphPin* MacroInput = Macro ? Macro->FindPin(TEXT("InputObject"), EGPD_Input) : nullptr;
		if (!TestNotNull(TEXT("the macro's object input"), MacroInput) || !MacroInput || !TestEqual(TEXT("the object input is linked"), MacroInput->LinkedTo.Num(), 1))
		{
			return;
		}
		UEdGraphNode* SourceNode = MacroInput->LinkedTo[0]->GetOwningNode();
		const FString SourcePinName = MacroInput->LinkedTo[0]->PinName.ToString();
		FBuilder G{ Graph };
		UK2Node_Knot* Knot = G.Spawn<UK2Node_Knot>();
		Knot->NodePosX = 200;
		Knot->NodePosY = 200;
		G.Schema->BreakSinglePinLink(MacroInput->LinkedTo[0], MacroInput);
		TestTrue(TEXT("the getter into the knot"), G.Wire(SourceNode, *SourcePinName, Knot, TEXT("InputPin")));
		TestTrue(TEXT("the knot into the macro"), G.Wire(Knot, TEXT("OutputPin"), Macro, TEXT("InputObject")));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Line = ReadLine(Blueprint, TEXT("\"s1\""));
		if (Line.IsEmpty())
		{
			return;
		}
		ExpectGranular(Edit(Blueprint, Line, Line.Replace(TEXT("\"s1\""), TEXT("\"one\""))));
		TestEqualSensitive(TEXT("the edit applies"), TakeError(), FString());
		if (!TestTrue(TEXT("the knot survives"), Graph.Nodes.Contains(Knot)))
		{
			return;
		}
		const UK2Node_MacroInstance* NewMacro = SoleNodeOf<UK2Node_MacroInstance>(Graph, TEXT("macro instance after the edit"));
		const UEdGraphPin* NewInput = NewMacro ? NewMacro->FindPin(TEXT("InputObject"), EGPD_Input) : nullptr;
		if (!TestNotNull(TEXT("the macro's object input after the edit"), NewInput))
		{
			return;
		}
		check(NewInput);
		TestTrue(TEXT("the knot runs into the macro's current object input"), Knot->GetOutputPin()->LinkedTo.Contains(NewInput));
		TestEqual(TEXT("the macro's object input has only the knot"), NewInput->LinkedTo.Num(), 1);
		TestEqual(TEXT("the knot feeds only the macro"), Knot->GetOutputPin()->LinkedTo.Num(), 1);
		TestEqual(TEXT("the knot is fed once"), Knot->GetInputPin()->LinkedTo.Num(), 1);
	});

	It(TEXT("TakeOverRefusedPlacementKeepsNode"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("Refused"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		Write(Blueprint, TEXT(
			"(event `DslGran`\n"
			"  (`KismetSystemLibrary.PrintString` \"first\")\n"
			"  (`KismetSystemLibrary.PrintString` \"second\"))\n"));
		UEdGraphNode* First = PrintOf(Graph, TEXT("first"));
		if (!TestNotNull(TEXT("first print"), First))
		{
			return;
		}
		// An internal function: the editor's own nodes call it, and its palette leaves it out.
		FBuilder G{ Graph };
		UFunction* EaseFunction = UKismetMathLibrary::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, Ease));
		UK2Node_CallFunction* Ease = EaseFunction ? Cast<UK2Node_CallFunction>(UBlueprintFunctionNodeSpawner::Create(EaseFunction)->Invoke(
			&Graph, IBlueprintNodeBinder::FBindingSet(), FVector2D(100.0, 300.0))) : nullptr;
		if (!TestNotNull(TEXT("the ease call placed"), Ease))
		{
			return;
		}
		check(Ease);
		UK2Node_CallFunction* ToString = G.Call(UKismetStringLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetStringLibrary, Conv_DoubleToString), FIntPoint(200, 300));
		TestTrue(TEXT("ease into the conversion"), G.Wire(Ease, TEXT("ReturnValue"), ToString, TEXT("InDouble")));
		TestTrue(TEXT("conversion into the first print"), G.Wire(ToString, TEXT("ReturnValue"), First, TEXT("InString")));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		FString Refusal;
		TestNull(TEXT("the editor would not place the call fresh"),
			UE::BlueprintReferences::CreateNodeFromReference(Graph, UE::BlueprintReferences::GetNodeReference(*Ease), FVector2D::ZeroVector, Refusal));
		const FString Line = ReadLine(Blueprint, TEXT("\"second\""));
		if (Line.IsEmpty())
		{
			return;
		}
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Graph);
		ExpectGranular(Edit(Blueprint, Line, Line.Replace(TEXT("\"second\""), TEXT("\"changed\""))));
		ExpectKept(Before, Graph);
		TestTrue(TEXT("the refused call still feeds the first print"), ToString->FindPin(TEXT("InDouble"), EGPD_Input)->LinkedTo.ContainsByPredicate(
			[Ease](const UEdGraphPin* Linked) { return Linked && Linked->GetOwningNode() == Ease; }));
	});

	It(TEXT("SharedCommentBoxEntryWrite"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("SharedBox"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		UK2Node_CustomEvent* EventA = G.Event(TEXT("DslA"), FIntPoint(0, 0));
		UK2Node_CallFunction* PrintA = G.Print(TEXT("a"), FIntPoint(300, 0));
		UK2Node_CustomEvent* EventB = G.Event(TEXT("DslB"), FIntPoint(0, 200));
		UK2Node_CallFunction* PrintB = G.Print(TEXT("b"), FIntPoint(300, 200));
		G.Exec(EventA, PrintA);
		G.Exec(EventB, PrintB);
		UEdGraphNode_Comment* Box = NewObject<UEdGraphNode_Comment>(&Graph);
		Graph.AddNode(Box, /*bFromUI*/ false, /*bSelectNewNode*/ false);
		Box->CreateNewGuid();
		Box->NodeComment = TEXT("Shared");
		Box->NodePosX = -100;
		Box->NodePosY = -100;
		Box->NodeWidth = 900;
		Box->NodeHeight = 500;
		for (UEdGraphNode* Member : TArray<UEdGraphNode*>{ EventA, PrintA, EventB, PrintB })
		{
			Box->AddNodeUnderComment(Member);
		}
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Line = ReadLine(Blueprint, TEXT("\"a\""), EntryScope(TEXT("DslA")));
		if (Line.IsEmpty())
		{
			return;
		}
		const FGraphDslWriteResult Result = Edit(Blueprint, Line, Line.Replace(TEXT("\"a\""), TEXT("\"changed\"")), EntryScope(TEXT("DslA")));
		const FString Error = TakeError();
		if (!Error.IsEmpty())
		{
			AddInfo(FString::Printf(TEXT("the entry write was refused: %s"), *Error));
			TestFalse(TEXT("a refusal leaves the old value"), PrintOf(Graph, TEXT("a")) == nullptr);
			return;
		}
		TestNotNull(TEXT("a reported success changed the value"), PrintOf(Graph, TEXT("changed")));
		TestNull(TEXT("and the old value is gone"), PrintOf(Graph, TEXT("a")));
		TestNotNull(TEXT("the other entry is untouched"), PrintOf(Graph, TEXT("b")));
	});

	It(TEXT("CreateEventBindingSurvivesOtherEntryWrite"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("CreateEvent"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		Write(Blueprint, TEXT(
			"(event `DslHandler` :!signature `self.OnDestroyed`\n"
			"  (params (DestroyedActor :type \"Actor Object Reference\")))\n"
			"\n"
			"(event `DslBinder`\n"
			"  (add `self.OnDestroyed` (`|CreateDelegate` :!event `DslHandler`)))\n"
			"\n"
			"(event `DslOther`\n"
			"  (`KismetSystemLibrary.PrintString` \"other\"))\n"));
		UK2Node_CreateDelegate* CreateEvent = nullptr;
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			CreateEvent = Cast<UK2Node_CreateDelegate>(Node) ? Cast<UK2Node_CreateDelegate>(Node) : CreateEvent;
		}
		if (!TestNotNull(TEXT("the Create Event node"), CreateEvent))
		{
			return;
		}
		check(CreateEvent);
		const FName Bound = CreateEvent->GetFunctionName();
		TestFalse(TEXT("it is bound"), Bound.IsNone());
		const FString Line = ReadLine(Blueprint, TEXT("\"other\""));
		if (Line.IsEmpty())
		{
			return;
		}
		Edit(Blueprint, Line, Line.Replace(TEXT("\"other\""), TEXT("\"changed\"")));
		TestNotNull(TEXT("the edit applied"), PrintOf(Graph, TEXT("changed")));
		TestTrue(TEXT("the Create Event node survives"), Graph.Nodes.Contains(CreateEvent));
		TestEqual(TEXT("and keeps its bound function"), CreateEvent->GetFunctionName().ToString(), Bound.ToString());
		Write(Blueprint, PrintsDoc(TEXT("DslOther"), { TEXT("rewritten") }), EntryScope(TEXT("DslOther")));
		TestEqual(TEXT("a scoped write elsewhere keeps the bound function"), CreateEvent->GetFunctionName().ToString(), Bound.ToString());
	});

	It(TEXT("StringCompareNodeKeepsType"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("StringCompare"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		UK2Node_CustomEvent* Event = G.Event(TEXT("DslGran"), FIntPoint(0, 0));
		UK2Node_CallFunction* StriStri = G.Call(UKismetStringLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetStringLibrary, EqualEqual_StriStri), FIntPoint(100, 300));
		G.Set(StriStri, TEXT("A"), TEXT("x"));
		G.Set(StriStri, TEXT("B"), TEXT("X"));
		UK2Node_CallFunction* TextCompare = G.Call(UKismetTextLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetTextLibrary, EqualEqual_IgnoreCase_TextText), FIntPoint(400, 300));
		UK2Node_CallFunction* PrintBool = G.Call(UKismetSystemLibrary::StaticClass(), TEXT("PrintString"), FIntPoint(300, 0));
		UK2Node_CallFunction* ToString = G.Call(UKismetStringLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetStringLibrary, Conv_BoolToString), FIntPoint(200, 300));
		UK2Node_CallFunction* PrintText = G.Call(UKismetSystemLibrary::StaticClass(), TEXT("PrintString"), FIntPoint(600, 0));
		UK2Node_CallFunction* TextToString = G.Call(UKismetStringLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetStringLibrary, Conv_BoolToString), FIntPoint(500, 300));
		UK2Node_CallFunction* Last = G.Print(TEXT("last"), FIntPoint(900, 0));
		TestTrue(TEXT("compare into conversion"), G.Wire(StriStri, TEXT("ReturnValue"), ToString, TEXT("InBool")));
		TestTrue(TEXT("conversion into print"), G.Wire(ToString, TEXT("ReturnValue"), PrintBool, TEXT("InString")));
		TestTrue(TEXT("text compare into conversion"), G.Wire(TextCompare, TEXT("ReturnValue"), TextToString, TEXT("InBool")));
		// The text comparison takes its operands by reference, so each is wired from a conversion.
		for (const TCHAR* Operand : { TEXT("A"), TEXT("B") })
		{
			UK2Node_CallFunction* ToText = G.Call(UKismetTextLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetTextLibrary, Conv_StringToText), FIntPoint(300, 400));
			G.Set(ToText, TEXT("InString"), Operand);
			TestTrue(FString::Printf(TEXT("text operand %s wired"), Operand), G.Wire(ToText, TEXT("ReturnValue"), TextCompare, Operand));
		}
		TestTrue(TEXT("text conversion into print"), G.Wire(TextToString, TEXT("ReturnValue"), PrintText, TEXT("InString")));
		G.Exec(Event, PrintBool);
		G.Exec(PrintBool, PrintText);
		G.Exec(PrintText, Last);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Line = ReadLine(Blueprint, TEXT("\"last\""));
		if (Line.IsEmpty())
		{
			return;
		}
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Graph);
		ExpectGranular(Edit(Blueprint, Line, Line.Replace(TEXT("\"last\""), TEXT("\"changed\""))));
		ExpectKept(Before, Graph);
		for (const UK2Node_CallFunction* Compare : { StriStri, TextCompare })
		{
			const FName Expected = Compare == StriStri
				? GET_FUNCTION_NAME_CHECKED(UKismetStringLibrary, EqualEqual_StriStri)
				: GET_FUNCTION_NAME_CHECKED(UKismetTextLibrary, EqualEqual_IgnoreCase_TextText);
			TestTrue(FString::Printf(TEXT("%s keeps its exact function"), *Expected.ToString()),
				Graph.Nodes.Contains(Compare) && Compare->GetTargetFunction() && Compare->GetTargetFunction()->GetFName() == Expected);
		}
	});

	It(TEXT("EditReportsEntryFallbacks"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("Fallbacks"));
		Write(Blueprint, PrintsDoc(TEXT("DslGran"), { TEXT("a"), TEXT("b") }));
		const FString First = ReadLine(Blueprint, TEXT("\"a\""));
		const FString Second = ReadLine(Blueprint, TEXT("\"b\""));
		if (First.IsEmpty() || Second.IsEmpty())
		{
			return;
		}
		// One statement in place of two equally close ones: the alignment cannot decide.
		// The second statement closes the entry, so the replacement keeps the closing parenthesis.
		const FGraphDslWriteResult Result = Edit(Blueprint, First + TEXT("\n") + Second, First.Replace(TEXT("\"a\""), TEXT("\"c\"")) + TEXT(")"));
		TestEqual(TEXT("the write result counts the entry rebuilt whole"), Result.EntryFallbacks, 1);
		TestNotNull(TEXT("the edit applied"), PrintOf(EventGraphOf(Blueprint), TEXT("c")));
	});

	// G-8: a body may call a function whose signature a later form of the same document declares.
	It(TEXT("CrossGraphEntriesBeforeBodies"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("CrossGraph"));
		AddOwnFunction(Blueprint, TEXT("DslCallee"), TEXT("Dsl"));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		Write(Blueprint,
			TEXT("(event `DslCaller`\n")
			TEXT("  (`self.DslCallee` 5))\n")
			TEXT("\n")
			TEXT("(fn `DslCallee`\n")
			TEXT("  (params (`Count` :type \"Integer\"))\n")
			TEXT("  (`KismetSystemLibrary.PrintString` \"callee\"))\n"));
		const UK2Node_CallFunction* Call = nullptr;
		for (UEdGraphNode* Node : EventGraphOf(Blueprint).Nodes)
		{
			const UK2Node_CallFunction* Candidate = Cast<UK2Node_CallFunction>(Node);
			if (Candidate && Candidate->FunctionReference.GetMemberName() == TEXT("DslCallee"))
			{
				Call = Candidate;
			}
		}
		const UEdGraphPin* Count = InputNamed(Call, TEXT("Count"));
		TestTrue(TEXT("the call takes the parameter the document declares"), Count != nullptr);
		TestEqualSensitive(TEXT("and the argument lands on it"), Count ? Count->DefaultValue : FString(), FString(TEXT("5")));
	});

	// G-8: a call into another asset that does not have the callee yet names both.
	It(TEXT("CrossAssetCalleeMissingNamesAsset"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("CrossAssetCaller"));
		UBlueprint& Other = *Make(TEXT("CrossAssetOther"));
		FKismetEditorUtilities::CompileBlueprint(&Other);
		const FString Owner = UE::BlueprintReferences::GetTypeReference(*Other.GeneratedClass.Get());
		Write(Blueprint, FString::Printf(TEXT("(event `DslCaller`\n  (`%s.DslNotYetWritten`))\n"), *Owner));
		const FString Error = TakeError();
		TestTrue(FString::Printf(TEXT("the error names the callee (got: %s)"), *Error), Error.Contains(TEXT("DslNotYetWritten")));
		TestTrue(FString::Printf(TEXT("and the asset that lacks it (got: %s)"), *Error), Error.Contains(Other.GetPathName()));
	});

	// G-9: the positional form of a set on another object reads target, then value.
	It(TEXT("PositionalSetTargetThenValue"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("SetTarget"));
		Write(Blueprint,
			TEXT("(event `DslSetOwner`\n")
			TEXT("  (set `Actor.CustomTimeDilation` (`self.GetOwner`) 2.5))\n"));
		const UK2Node_VariableSet* Setter = nullptr;
		for (UEdGraphNode* Node : EventGraphOf(Blueprint).Nodes)
		{
			Setter = Setter ? Setter : Cast<UK2Node_VariableSet>(Node);
		}
		const UEdGraphPin* Target = InputNamed(Setter, TEXT("self"));
		const UEdGraphPin* Value = InputNamed(Setter, TEXT("CustomTimeDilation"));
		TestTrue(TEXT("the target is wired"), Target && Target->LinkedTo.Num() == 1);
		TestTrue(TEXT("the value is not"), Value && Value->LinkedTo.IsEmpty());
		TestEqualSensitive(TEXT("the value holds the second argument"), Value ? Value->DefaultValue : FString(), FString(TEXT("2.5")));
		const FString Line = ReadLine(Blueprint, TEXT("(set `"));
		const int32 TargetAt = Line.Find(TEXT("GetOwner"), ESearchCase::CaseSensitive);
		const int32 ValueAt = Line.Find(TEXT("2.5"), ESearchCase::CaseSensitive);
		TestTrue(FString::Printf(TEXT("the read spells target, then value: %s"), *Line), TargetAt != INDEX_NONE && ValueAt > TargetAt);
	});

	// G-10: metadata follows the positional arguments, and the refusal says so.
	It(TEXT("MetadataBeforeArgsHint"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("MetaFirst"));
		Write(Blueprint,
			TEXT("(event `DslMetaFirst`\n")
			TEXT("  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_IntToString` (`KismetArrayLibrary.Array_Length` (`|MakeArray` :!type \"Integer\" 1 2)))))\n"));
		const FString Error = TakeError();
		TestTrue(FString::Printf(TEXT("the refusal says where metadata goes (got: %s)"), *Error),
			Error.Contains(TEXT("metadata keywords come after the arguments")));
	});

	// G-13: two exec paths that join at one statement read and write back to the same graph.
	It(TEXT("MergingExecPathsRoundTrip"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("Merging"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		UK2Node_CustomEvent* Event = G.Event(TEXT("DslMerge"), FIntPoint(0, 0));
		UK2Node_IfThenElse* Branch = G.Spawn<UK2Node_IfThenElse>();
		UK2Node_CallFunction* Left = G.Print(TEXT("left"), FIntPoint(600, -200));
		UK2Node_CallFunction* Right = G.Print(TEXT("right"), FIntPoint(600, 200));
		UK2Node_CallFunction* Join = G.Print(TEXT("join"), FIntPoint(1000, 0));
		TestTrue(TEXT("event into the branch"), G.Exec(Event, Branch));
		TestTrue(TEXT("true arm"), G.Wire(Branch, TEXT("then"), Left, TEXT("execute")));
		TestTrue(TEXT("false arm"), G.Wire(Branch, TEXT("else"), Right, TEXT("execute")));
		TestTrue(TEXT("true arm joins"), G.Exec(Left, Join));
		TestTrue(TEXT("false arm joins"), G.Exec(Right, Join));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);

		const FString First = Read(Blueprint).Dsl;
		Write(Blueprint, First);
		const FString Second = Read(Blueprint).Dsl;
		TestEqualSensitive(TEXT("the text reads back unchanged"), Second, First);
		UEdGraphNode* NewLeft = PrintOf(Graph, TEXT("left"));
		UEdGraphNode* NewRight = PrintOf(Graph, TEXT("right"));
		UEdGraphNode* NewJoin = PrintOf(Graph, TEXT("join"));
		TestTrue(TEXT("one join statement"), NewJoin != nullptr);
		TestTrue(TEXT("both arms still run the one join"), NewJoin && NextOnExec(NewLeft) == NewJoin && NextOnExec(NewRight) == NewJoin);
	});

	// G-5: an undo after a write changes the asset, so an edit anchored to the earlier read is stale.
	It(TEXT("UndoStalesSession"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("UndoStale"));
		Write(Blueprint, PrintsDoc(TEXT("DslUndo"), { TEXT("a") }));
		Write(Blueprint, PrintsDoc(TEXT("DslUndo"), { TEXT("b") }));
		const FGraphDslReadResult Before = Read(Blueprint);
		if (!TestNotNull(TEXT("an editor"), GEditor) || !TestTrue(TEXT("the read holds the second write"), Before.Dsl.Contains(TEXT("\"b\""))))
		{
			return;
		}
		GEditor->UndoTransaction();
		if (!TestNotNull(TEXT("the undo restored the first write"), PrintOf(EventGraphOf(Blueprint), TEXT("a"))))
		{
			return;
		}
		TArray<FGraphDslTextReplacement> Replacements;
		Replacements.AddDefaulted_GetRef().OldString = TEXT("\"b\"");
		Replacements.Last().NewString = TEXT("\"c\"");
		Errors->CaptureErrorsIn([&Blueprint, &Replacements, &Before]()
		{
			UBlueprintDslToolset::Edit(Blueprint.GetPathName(), Replacements, Before.Revision, FString());
		});
		const FString Error = TakeError();
		TestTrue(FString::Printf(TEXT("the edit is refused as stale (got: %s)"), *Error), Error.Contains(TEXT("changed since you last read it")));
		TestNull(TEXT("and changes nothing"), PrintOf(EventGraphOf(Blueprint), TEXT("c")));
	});

	// G-16: a failed write repeated on a Blueprint recreated under the same name rolls back cleanly each time.
	It(TEXT("RepeatFailedWriteNoAssert"), [this]()
	{
		const FString Failing =
			TEXT("(event `DslRetry`\n")
			TEXT("  (`KismetSystemLibrary.PrintString` \"a\")\n")
			TEXT("  (`KismetSystemLibrary.DslNoSuchFunction`))\n");
		UBlueprint* First = Make(TEXT("Retry"));
		UPackage* Package = First->GetOutermost();
		const FString Name = First->GetName();
		Write(*First, Failing);
		TestFalse(TEXT("the first write fails"), TakeError().IsEmpty());
		// As a delete does, the old asset leaves the palette and its package, and a new one takes its name.
		FBlueprintActionDatabase::Get().ClearAssetActions(First);
		const FName Away = MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("DslRetryDeleted"));
		First->Rename(*Away.ToString(), GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
		UBlueprint* Second = FKismetEditorUtilities::CreateBlueprint(
			AActor::StaticClass(), Package, FName(*Name), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
		Temp.Fixtures.Fixtures.Add(Second);
		if (!TestEqualSensitive(TEXT("the new Blueprint takes the old name"), Second->GetName(), Name))
		{
			return;
		}
		ClearEventGraphs(*Second);
		for (int32 Attempt = 0; Attempt < 2; ++Attempt)
		{
			Write(*Second, Failing);
			TestFalse(FString::Printf(TEXT("write %d on the new Blueprint fails"), Attempt + 1), TakeError().IsEmpty());
			TestNull(FString::Printf(TEXT("and write %d leaves nothing behind"), Attempt + 1), PrintOf(EventGraphOf(*Second), TEXT("a")));
		}
	});

	// Per-entry planning and statement-aligned rewrites never do what the whole-document lower would refuse or do differently.

	// An entry-scoped write that holds another entry is refused, even when a whole-document read derives the scope's baseline.
	It(TEXT("EntryScopedWriteRefusesSiblingEntry"), [this]()
	{
		const FString Seed = PrintsDoc(TEXT("DslA"), { TEXT("a") }) + TEXT("\n") + PrintsDoc(TEXT("DslB"), { TEXT("b") });
		const FString Scoped = PrintsDoc(TEXT("DslA"), { TEXT("a") }) + TEXT("\n") + PrintsDoc(TEXT("DslB"), { TEXT("b2") });

		// The full lower's refusal: the scope has no current baseline.
		UBlueprint& Reference = *Make(TEXT("ScopeSiblingRef"));
		Write(Reference, Seed);
		FKismetEditorUtilities::CompileBlueprint(&Reference);
		Write(Reference, Scoped, EntryScope(TEXT("DslA")));
		const FString Expected = TakeError().Replace(*Reference.GetName(), TEXT("<bp>"));
		TestFalse(TEXT("the full lower refuses the scoped document"), Expected.IsEmpty());

		UBlueprint& Blueprint = *Make(TEXT("ScopeSibling"));
		Write(Blueprint, Seed);
		Read(Blueprint);
		Write(Blueprint, Scoped, EntryScope(TEXT("DslA")));
		const FString Error = TakeError().Replace(*Blueprint.GetName(), TEXT("<bp>"));
		TestEqualSensitive(TEXT("the derived session gives the same refusal"), Error, Expected);
		TestNotNull(TEXT("the sibling entry keeps its statement"), PrintOf(EventGraphOf(Blueprint), TEXT("b")));
		TestNull(TEXT("and the edit did not reach it"), PrintOf(EventGraphOf(Blueprint), TEXT("b2")));
	});

	// Entry names fold case, so an added entry that differs only in case from a kept one is a duplicate.
	It(TEXT("CaseOnlyDuplicateEntryIsRefused"), [this]()
	{
		const FString Seed = PrintsDoc(TEXT("DslFoo"), { TEXT("f") });
		const FString Doc = Seed + TEXT("\n") + PrintsDoc(TEXT("dslFoo"), { TEXT("other") }) + TEXT("\n(event `DslGone` :!delete)\n");

		UBlueprint& Reference = *Make(TEXT("CaseDupRef"));
		Write(Reference, Seed);
		FKismetEditorUtilities::CompileBlueprint(&Reference);
		Write(Reference, Doc);
		const FString Expected = TakeError().Replace(*Reference.GetName(), TEXT("<bp>"));
		TestFalse(TEXT("a whole-document write refuses the duplicate"), Expected.IsEmpty());

		UBlueprint& Blueprint = *Make(TEXT("CaseDup"));
		Write(Blueprint, Seed);
		Read(Blueprint);
		Write(Blueprint, Doc);
		const FString Error = TakeError().Replace(*Blueprint.GetName(), TEXT("<bp>"));
		TestEqualSensitive(TEXT("the planned write gives the same refusal"), Error, Expected);
		TestNotNull(TEXT("the kept entry keeps its statement"), PrintOf(EventGraphOf(Blueprint), TEXT("f")));
		TestNull(TEXT("the duplicate's body was not written"), PrintOf(EventGraphOf(Blueprint), TEXT("other")));
	});

	// The same case-only duplicate through a text edit, and through a write without a tombstone.
	It(TEXT("CaseOnlyDuplicateEntryIsRefusedOnEditAndWrite"), [this]()
	{
		const FString Seed = PrintsDoc(TEXT("DslFoo"), { TEXT("f") });
		const FString Duplicate = PrintsDoc(TEXT("dslFoo"), { TEXT("other") });

		UBlueprint& Edited = *Make(TEXT("CaseDupEdit"));
		Write(Edited, Seed);
		const FString Text = Read(Edited).Dsl;
		Edit(Edited, Text, Text + TEXT("\n") + Duplicate + TEXT("\n(event `DslGone` :!delete)\n"));
		const FString EditError = TakeError();
		TestTrue(FString::Printf(TEXT("the edit is refused as a duplicate (got: %s)"), *EditError), EditError.Contains(TEXT("duplicate")));
		TestNull(TEXT("the edit did not write the duplicate's body"), PrintOf(EventGraphOf(Edited), TEXT("other")));

		UBlueprint& Written = *Make(TEXT("CaseDupWrite"));
		Write(Written, Seed);
		Read(Written);
		Write(Written, Seed + TEXT("\n") + Duplicate);
		const FString WriteError = TakeError();
		TestTrue(FString::Printf(TEXT("the write is refused as a duplicate (got: %s)"), *WriteError), WriteError.Contains(TEXT("duplicate")));
		TestNull(TEXT("the write did not write the duplicate's body"), PrintOf(EventGraphOf(Written), TEXT("other")));
	});

	// An added caller and its callee's new parameter land in one edit, as a whole-document write lands them.
	It(TEXT("AddedCallerOfChangedSignature"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("AddedCaller"));
		AddOwnFunction(Blueprint, TEXT("DslCallee"), TEXT("Dsl"));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		Write(Blueprint,
			TEXT("(event `DslHost`\n")
			TEXT("  (`KismetSystemLibrary.PrintString` \"host\"))\n")
			TEXT("\n")
			TEXT("(fn `DslCallee`\n")
			TEXT("  (`KismetSystemLibrary.PrintString` \"callee\"))\n"));
		const FString Text = Read(Blueprint).Dsl;
		const FString FnLine = LineWith(Text, TEXT("DslCallee"));
		if (!TestTrue(FString::Printf(TEXT("the read holds the function header:\n%s"), *Text), FnLine.StartsWith(TEXT("(fn"))))
		{
			return;
		}
		const FString NewText = TEXT("(event `DslCaller`\n  (`self.DslCallee` 5))\n\n")
			+ Text.Replace(*FnLine, *(FnLine + TEXT("\n  (params (`Count` :type \"Integer\"))")));
		Write(Blueprint, NewText);
		const FString Error = TakeError();
		TestEqualSensitive(TEXT("the edit applies"), Error, FString());
		const UK2Node_CallFunction* Call = nullptr;
		for (UEdGraphNode* Node : EventGraphOf(Blueprint).Nodes)
		{
			const UK2Node_CallFunction* Candidate = Cast<UK2Node_CallFunction>(Node);
			if (Candidate && Candidate->FunctionReference.GetMemberName() == TEXT("DslCallee"))
			{
				Call = Candidate;
			}
		}
		const UEdGraphPin* Count = InputNamed(Call, TEXT("Count"));
		TestTrue(TEXT("the call takes the new parameter"), Count != nullptr);
		TestEqualSensitive(TEXT("and the argument lands on it"), Count ? Count->DefaultValue : FString(), FString(TEXT("5")));
	});

	// Two added events where the first calls the second.
	It(TEXT("AddedEventsReferenceEachOther"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("AddedPair"));
		Write(Blueprint, PrintsDoc(TEXT("DslHost"), { TEXT("host") }));
		const FString Text = Read(Blueprint).Dsl;
		Write(Blueprint, Text + TEXT("\n(event `DslFirst`\n  (`self.DslSecond`))\n\n") + PrintsDoc(TEXT("DslSecond"), { TEXT("second") }));
		TestEqualSensitive(TEXT("the edit applies"), TakeError(), FString());
		TestNotNull(TEXT("the second event's body was written"), PrintOf(EventGraphOf(Blueprint), TEXT("second")));
		TestNotNull(TEXT("the first event exists"), EventNamed(EventGraphOf(Blueprint), TEXT("DslFirst")));
	});

	// A statement the matched rewrite adds keeps the position its text authors.
	It(TEXT("MatchedRewriteHonoursAuthoredPos"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("AuthoredPos"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		const TArray<UEdGraphNode*> Prints = WriteFive(Blueprint);
		const FString Line = ReadLine(Blueprint, TEXT("\"s2\""));
		if (Prints.Contains(nullptr) || Line.IsEmpty())
		{
			return;
		}
		const TMap<UEdGraphNode*, FNodeIdentity> Before = IdentitiesOf(Graph);
		const FString Placed = Line.Replace(TEXT("\"s2\""), TEXT("\"placed\" :!pos [4000 4000]"));
		ExpectGranular(Edit(Blueprint, Line, Line + TEXT("\n") + Placed));
		ExpectKept(Before, Graph);
		const UEdGraphNode* Inserted = PrintOf(Graph, TEXT("placed"));
		if (!TestNotNull(TEXT("the inserted print"), Inserted))
		{
			return;
		}
		TestEqualSensitive(TEXT("it sits where its text puts it"),
			FIntPoint(Inserted->NodePosX, Inserted->NodePosY).ToString(), FIntPoint(4000, 4000).ToString());
	});

	// A comment box the matched rewrite rebuilds still encloses its members once new nodes are placed.
	It(TEXT("MatchedRewriteBoxEnclosesMembers"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("BoxMembers"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		Write(Blueprint,
			TEXT("(event `DslBox`\n")
			TEXT("  (`KismetSystemLibrary.PrintString` \"s1\")\n")
			TEXT("  ; Boxed\n")
			TEXT("  (`KismetSystemLibrary.PrintString` \"b1\")\n")
			TEXT("  (`KismetSystemLibrary.PrintString` \"b2\"))\n"));
		const FString Line = ReadLine(Blueprint, TEXT("\"b1\""));
		const FString Last = ReadLine(Blueprint, TEXT("\"b2\""));
		if (Line.IsEmpty() || !TestTrue(FString::Printf(TEXT("the entry ends on b2: %s"), *Last), Last.EndsWith(TEXT("))"))))
		{
			return;
		}
		// One statement joins the existing box, and a new box opens around two new statements.
		const FString Closed = Last.LeftChop(1);
		Edit(Blueprint, { { Line, Line + TEXT("\n") + Line.Replace(TEXT("\"b1\""), TEXT("\"bnew\"")) },
			{ Last, Closed + TEXT("\n  ; Fresh\n") + Closed.Replace(TEXT("\"b2\""), TEXT("\"x1\"")) + TEXT("\n") + Closed.Replace(TEXT("\"b2\""), TEXT("\"x2\"")) + TEXT(")") } });
		TestEqualSensitive(TEXT("the edit applies"), TakeError(), FString());
		TArray<UEdGraphNode_Comment*> Boxes;
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			if (UEdGraphNode_Comment* Box = Cast<UEdGraphNode_Comment>(Node))
			{
				Boxes.Add(Box);
			}
		}
		if (!TestEqual(TEXT("two comment boxes"), Boxes.Num(), 2))
		{
			return;
		}
		for (const TPair<const TCHAR*, const TCHAR*>& Expected : { TPair<const TCHAR*, const TCHAR*>(TEXT("Boxed"), TEXT("bnew")), TPair<const TCHAR*, const TCHAR*>(TEXT("Fresh"), TEXT("x1")) })
		{
			const UEdGraphNode_Comment* const* Found = Boxes.FindByPredicate(
				[&Expected](const UEdGraphNode_Comment* Box) { return Box->NodeComment.Equals(Expected.Key, ESearchCase::CaseSensitive); });
			if (!TestNotNull(FString::Printf(TEXT("the %s box"), Expected.Key), Found))
			{
				continue;
			}
			const UEdGraphNode_Comment* Box = *Found;
			const UEdGraphNode* Added = PrintOf(Graph, Expected.Value);
			TestTrue(FString::Printf(TEXT("%s is a member of the %s box"), Expected.Value, Expected.Key),
				Added != nullptr && Box->GetNodesUnderComment().Contains(Added));
			for (const UObject* Member : Box->GetNodesUnderComment())
			{
				const UEdGraphNode* Node = Cast<UEdGraphNode>(Member);
				if (!Node)
				{
					continue;
				}
				TestTrue(FString::Printf(TEXT("%s at (%d, %d) lies inside the %s box at (%d, %d) size (%d, %d)"), *Node->GetName(),
					Node->NodePosX, Node->NodePosY, Expected.Key, Box->NodePosX, Box->NodePosY, Box->NodeWidth, Box->NodeHeight),
					Node->NodePosX >= Box->NodePosX && Node->NodePosY >= Box->NodePosY
					&& Node->NodePosX < Box->NodePosX + Box->NodeWidth && Node->NodePosY < Box->NodePosY + Box->NodeHeight);
			}
		}
	});

	// A large-title comment box the matched rewrite refits keeps its members below the title, as SetCommentFontSize places them.
	It(TEXT("MatchedRewriteBoxKeepsTitleClearance"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("BoxTitle"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		Write(Blueprint,
			TEXT("(event `DslBoxTitle`\n")
			TEXT("  (`KismetSystemLibrary.PrintString` \"s1\")\n")
			TEXT("  ; [1 1 1 1 48] Big\n")
			TEXT("  (`KismetSystemLibrary.PrintString` \"b1\")\n")
			TEXT("  (`KismetSystemLibrary.PrintString` \"b2\"))\n"));
		const FString Line = ReadLine(Blueprint, TEXT("\"b1\""));
		if (!TestFalse(TEXT("the b1 statement reads back"), Line.IsEmpty()))
		{
			return;
		}
		// A statement joins the box, so the post-placement pass refits it.
		ExpectGranular(Edit(Blueprint, Line, Line + TEXT("\n") + Line.Replace(TEXT("\"b1\""), TEXT("\"bnew\""))));
		const UEdGraphNode_Comment* Box = nullptr;
		for (const UEdGraphNode* Node : Graph.Nodes)
		{
			if (const UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(Node))
			{
				Box = Comment;
			}
		}
		const UEdGraphNode* Added = PrintOf(Graph, TEXT("bnew"));
		if (!TestNotNull(TEXT("the Big box"), Box) || !TestNotNull(TEXT("the inserted print"), Added))
		{
			return;
		}
		check(Box && Added);
		TestEqual(TEXT("the box keeps its 48pt title"), Box->GetFontSize(), 48);
		TestTrue(TEXT("bnew is a member of the box"), Box->GetNodesUnderComment().Contains(Added));
		// The 50px creation padding plus the 2px per point above the default size SetCommentFontSize adds.
		const int32 Clearance = 50 + 2 * (48 - UE::GraphDsl::DefaultCommentFontSize);
		int32 TopY = MAX_int32;
		for (const UObject* Member : Box->GetNodesUnderComment())
		{
			if (const UEdGraphNode* Node = Cast<UEdGraphNode>(Member))
			{
				TopY = FMath::Min(TopY, Node->NodePosY);
			}
		}
		TestTrue(FString::Printf(TEXT("the top member at y %d sits at least %d below the box top at y %d"), TopY, Clearance, Box->NodePosY),
			TopY != MAX_int32 && TopY - Box->NodePosY >= Clearance);
	});

	// A knot two exec paths run into survives a matched rewrite of its entry, with every link.
	It(TEXT("MultiSourceExecKnotSurvives"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("MultiKnot"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		FBuilder G{ Graph };
		UK2Node_CustomEvent* Event = G.Event(TEXT("DslKnot"), FIntPoint(0, 0));
		UK2Node_IfThenElse* Branch = G.Spawn<UK2Node_IfThenElse>();
		Branch->NodePosX = 300;
		UK2Node_CallFunction* Left = G.Print(TEXT("left"), FIntPoint(600, -200));
		UK2Node_CallFunction* Right = G.Print(TEXT("right"), FIntPoint(600, 200));
		UK2Node_CallFunction* Join = G.Print(TEXT("join"), FIntPoint(1100, 0));
		UK2Node_CallFunction* End = G.Print(TEXT("end"), FIntPoint(1400, 0));
		UK2Node_Knot* Knot = G.Spawn<UK2Node_Knot>();
		Knot->NodePosX = 950;
		TestTrue(TEXT("event into the branch"), G.Exec(Event, Branch));
		TestTrue(TEXT("true arm"), G.Wire(Branch, TEXT("then"), Left, TEXT("execute")));
		TestTrue(TEXT("false arm"), G.Wire(Branch, TEXT("else"), Right, TEXT("execute")));
		TestTrue(TEXT("true arm into the knot"), G.Wire(Left, TEXT("then"), Knot, TEXT("InputPin")));
		TestTrue(TEXT("false arm into the knot"), G.Wire(Right, TEXT("then"), Knot, TEXT("InputPin")));
		TestTrue(TEXT("the knot into the join"), G.Wire(Knot, TEXT("OutputPin"), Join, TEXT("execute")));
		TestTrue(TEXT("join into end"), G.Exec(Join, End));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Line = ReadLine(Blueprint, TEXT("\"end\""));
		if (Line.IsEmpty())
		{
			return;
		}
		Edit(Blueprint, Line, Line.Replace(TEXT("\"end\""), TEXT("\"fin\"")));
		TestEqualSensitive(TEXT("the edit applies"), TakeError(), FString());
		TestNotNull(TEXT("the edit landed"), PrintOf(Graph, TEXT("fin")));
		if (!TestTrue(TEXT("the knot survives"), Graph.Nodes.Contains(Knot)))
		{
			return;
		}
		const UEdGraphNode* NewLeft = PrintOf(Graph, TEXT("left"));
		const UEdGraphNode* NewRight = PrintOf(Graph, TEXT("right"));
		const UEdGraphNode* NewJoin = PrintOf(Graph, TEXT("join"));
		const UEdGraphPin* LeftThen = NewLeft ? NewLeft->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output) : nullptr;
		const UEdGraphPin* RightThen = NewRight ? NewRight->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output) : nullptr;
		const UEdGraphPin* JoinExec = NewJoin ? NewJoin->FindPin(UEdGraphSchema_K2::PN_Execute, EGPD_Input) : nullptr;
		TestTrue(TEXT("the true arm still runs into the knot"), LeftThen && Knot->GetInputPin()->LinkedTo.Contains(LeftThen));
		TestTrue(TEXT("the false arm still runs into the knot"), RightThen && Knot->GetInputPin()->LinkedTo.Contains(RightThen));
		TestTrue(TEXT("the knot still runs the join"), JoinExec && Knot->GetOutputPin()->LinkedTo.Contains(JoinExec));
	});

	// A matched Make Array rewritten with another element type takes the new type.
	It(TEXT("MatchedMakeArrayRetypes"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("ArrayRetype"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		Write(Blueprint,
			TEXT("(event `DslArr`\n")
			TEXT("  (`KismetSystemLibrary.PrintString` \"before\")\n")
			TEXT("  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_IntToString` (`KismetArrayLibrary.Array_Length` (`|MakeArray` \"k\" :!type \"String\")))))\n"));
		TestEqualSensitive(TEXT("the seed applies"), TakeError(), FString());
		// The read leaves out the element type its string operand implies.
		const FString Line = ReadLine(Blueprint, TEXT("|MakeArray"));
		const FString StringArray = TEXT("(`|MakeArray` \"k\")");
		if (!TestTrue(FString::Printf(TEXT("the read holds the string array: %s"), *Line), Line.Contains(StringArray)))
		{
			return;
		}
		Edit(Blueprint, Line, Line.Replace(*StringArray, TEXT("(`|MakeArray` 1 2 :!type \"Integer\")")));
		TestEqualSensitive(TEXT("the edit applies"), TakeError(), FString());
		const UK2Node_MakeArray* MakeArray = nullptr;
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			if (const UK2Node_MakeArray* Candidate = Cast<UK2Node_MakeArray>(Node))
			{
				TestNull(TEXT("one Make Array"), MakeArray);
				MakeArray = Candidate;
			}
		}
		if (!TestNotNull(TEXT("the Make Array"), MakeArray))
		{
			return;
		}
		check(MakeArray);
		TestEqualSensitive(TEXT("it makes an integer array"), MakeArray->GetOutputPin()->PinType.PinCategory.ToString(),
			UEdGraphSchema_K2::PC_Int.ToString());
		TestTrue(TEXT("the read shows the integers"), ReadLine(Blueprint, TEXT("|MakeArray")).Contains(TEXT("1 2")));
	});

	It(TEXT("MatchedMakeArrayDropsElement"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("ArrayShrink"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		Write(Blueprint,
			TEXT("(event `DslArr`\n")
			TEXT("  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_IntToString` (`KismetArrayLibrary.Array_Length` (`|MakeArray` 1 2 3)))))\n"));
		TestEqualSensitive(TEXT("the seed applies"), TakeError(), FString());
		const UK2Node_MakeArray* Before = SoleNodeOf<UK2Node_MakeArray>(Graph, TEXT("Make Array"));
		const FString Line = ReadLine(Blueprint, TEXT("|MakeArray"));
		const FString ThreeElements = TEXT("(`|MakeArray` 1 2 3)");
		if (!Before || !TestTrue(FString::Printf(TEXT("the read holds the three elements: %s"), *Line), Line.Contains(ThreeElements)))
		{
			return;
		}
		ExpectGranular(Edit(Blueprint, Line, Line.Replace(*ThreeElements, TEXT("(`|MakeArray` 1 2)"))));
		TestEqualSensitive(TEXT("the edit applies"), TakeError(), FString());
		const UK2Node_MakeArray* After = SoleNodeOf<UK2Node_MakeArray>(Graph, TEXT("Make Array after the edit"));
		if (!After)
		{
			return;
		}
		TestTrue(TEXT("the Make Array node is kept"), After == Before);
		int32 ElementPins = 0;
		for (const UEdGraphPin* Pin : After->Pins)
		{
			ElementPins += Pin && Pin->Direction == EGPD_Input && !Pin->ParentPin ? 1 : 0;
		}
		TestEqual(TEXT("two element pins"), ElementPins, 2);
		const FString NewLine = ReadLine(Blueprint, TEXT("|MakeArray"));
		TestTrue(FString::Printf(TEXT("the read shows the two elements (got: %s)"), *NewLine), NewLine.Contains(TEXT("(`|MakeArray` 1 2)")));
	});

	It(TEXT("MatchedIntSwitchReplacesCases"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("IntSwitchShrink"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		const FString Head =
			TEXT("(event `DslSwitch`\n")
			TEXT("  (switch `int` 1\n")
			TEXT("    (:`0`\n")
			TEXT("      (`KismetSystemLibrary.PrintString` \"zero\"))\n")
			TEXT("    (:`1`\n")
			TEXT("      (`KismetSystemLibrary.PrintString` \"one\"))");
		Write(Blueprint, Head
			+ TEXT("\n    (:`2`\n")
			TEXT("      (`KismetSystemLibrary.PrintString` \"two\"))))\n"));
		TestEqualSensitive(TEXT("the seed applies"), TakeError(), FString());
		const UK2Node_SwitchInteger* Before = SoleNodeOf<UK2Node_SwitchInteger>(Graph, TEXT("integer switch"));
		if (!Before)
		{
			return;
		}
		ExpectGranular(EditFirstEntry(Blueprint, Head + TEXT("))\n")));
		TestEqualSensitive(TEXT("the edit applies"), TakeError(), FString());
		const UK2Node_SwitchInteger* After = SoleNodeOf<UK2Node_SwitchInteger>(Graph, TEXT("integer switch after the edit"));
		if (!After)
		{
			return;
		}
		TestTrue(TEXT("the switch node is kept"), After == Before);
		TArray<FString> CasePins;
		for (const UEdGraphPin* Pin : After->Pins)
		{
			if (Pin && Pin != After->GetDefaultPin() && Pin->Direction == EGPD_Output && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec)
			{
				CasePins.Add(Pin->PinName.ToString());
			}
		}
		TestEqual(FString::Printf(TEXT("cases 0 and 1 only (got: %s)"), *FString::Join(CasePins, TEXT(", "))), CasePins, TArray<FString>{ TEXT("0"), TEXT("1") });
	});

	It(TEXT("MatchedValidatedGetBecomesPure"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("ValidatedGetPure"));
		AddObjectVariable(Blueprint, TEXT("DslOwner"), AActor::StaticClass(), false);
		UEdGraph& Graph = EventGraphOf(Blueprint);
		Write(Blueprint,
			TEXT("(event `DslValidatedGet`\n")
			TEXT("  (bind _dslowner (`self.DslOwner`)\n")
			TEXT("    (:`then`\n")
			TEXT("      (`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetDisplayName` _dslowner)))\n")
			TEXT("    (:`else`)))\n"));
		TestEqualSensitive(TEXT("the seed applies"), TakeError(), FString());
		const UK2Node_VariableGet* Before = SoleNodeOf<UK2Node_VariableGet>(Graph, TEXT("getter"));
		if (!Before || !TestFalse(TEXT("the seeded getter is validated"), Before->IsNodePure()))
		{
			return;
		}
		ExpectGranular(EditFirstEntry(Blueprint,
			TEXT("(event `DslValidatedGet`\n")
			TEXT("  (bind _dslowner (`self.DslOwner`))\n")
			TEXT("  (`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetDisplayName` _dslowner)))\n")));
		TestEqualSensitive(TEXT("the edit applies"), TakeError(), FString());
		const UK2Node_VariableGet* After = SoleNodeOf<UK2Node_VariableGet>(Graph, TEXT("getter after the edit"));
		if (!After)
		{
			return;
		}
		TestTrue(TEXT("the getter node is kept"), After == Before);
		const bool bHasExecPin = After->Pins.ContainsByPredicate([](const UEdGraphPin* Pin)
		{
			return Pin && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec;
		});
		TestFalse(TEXT("the plain getter has no exec pins"), bHasExecPin);
	});
}

} // namespace BlueprintDslGranularTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
