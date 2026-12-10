// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslTestFixture.h"
#include "BlueprintDslDocs.h"
#include "BlueprintDslGraphForms.h"
#include "BlueprintDslToolset.h"
#include "BlueprintToolset.h"

#include "Components/StaticMeshComponent.h"
#include "Curves/CurveFloat.h"
#include "EdGraphNode_Comment.h"
#include "Editor.h"
#include "Engine/TimelineTemplate.h"
#include "GraphDsl/DslNumberText.h"
#include "K2Node_AddComponent.h"
#include "K2Node_Composite.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_Timeline.h"
#include "K2Node_Tunnel.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetStringLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/ScopeExit.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"

namespace BlueprintDslTest
{
	// Defined in BlueprintDslRoundTripMembersTest.cpp: an Add Component node anchored by TemplateName.
	void AddComponentNode(UBlueprint& Blueprint, const TCHAR* TemplateName);
}

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslGraphsTestScope
{

using namespace BlueprintDslTest;

namespace
{
	FEdGraphPinType ExecType()
	{
		return PinType(UEdGraphSchema_K2::PC_Exec);
	}

	// The parenthesized statement of Text that starts with Head, through its closing parenthesis; empty when there is none.
	FString StatementAt(const FString& Text, const TCHAR* Head)
	{
		const int32 Start = Text.Find(Head, ESearchCase::CaseSensitive);
		int32 Depth = 0;
		for (int32 Index = Start; Start != INDEX_NONE && Index < Text.Len(); ++Index)
		{
			Depth += Text[Index] == TEXT('(') ? 1 : Text[Index] == TEXT(')') ? -1 : 0;
			if (Depth == 0)
			{
				return Text.Mid(Start, Index + 1 - Start);
			}
		}
		return FString();
	}

	// The event graph's nodes of type TNode.
	template <typename TNode>
	TArray<TNode*> NodesOf(UBlueprint& Blueprint)
	{
		TArray<TNode*> Found;
		FBlueprintEditorUtils::FindEventGraph(&Blueprint)->GetNodesOfClass(Found);
		return Found;
	}

	// A pin a builder puts on a tunnel: its name and type.
	using FTunnelPin = TPair<const TCHAR*, FEdGraphPinType>;

	// Builds the graphs no document creates: collapsed graphs and macros.
	struct FBuilder
	{
		UBlueprint& Blueprint;
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();

		UEdGraph& EventGraph() const
		{
			return *FBlueprintEditorUtils::FindEventGraph(&Blueprint);
		}

		template <typename TNode>
		TNode* Spawn(UEdGraph& Graph)
		{
			TNode* Node = NewObject<TNode>(&Graph);
			Graph.AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			Node->CreateNewGuid();
			Node->PostPlacedNewNode();
			Node->AllocateDefaultPins();
			return Node;
		}

		UK2Node_CustomEvent* Event(UEdGraph& Graph, const TCHAR* Name)
		{
			UK2Node_CustomEvent* Node = Spawn<UK2Node_CustomEvent>(Graph);
			Node->CustomFunctionName = FName(Name);
			Node->ReconstructNode();
			return Node;
		}

		UK2Node_CallFunction* Print(UEdGraph& Graph, const TCHAR* Text)
		{
			UK2Node_CallFunction* Node = NewObject<UK2Node_CallFunction>(&Graph);
			Node->FunctionReference.SetExternalMember(TEXT("PrintString"), UKismetSystemLibrary::StaticClass());
			Graph.AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			Node->CreateNewGuid();
			Node->PostPlacedNewNode();
			Node->AllocateDefaultPins();
			if (UEdGraphPin* In = Node->FindPin(TEXT("InString"), EGPD_Input))
			{
				Schema->TrySetDefaultValue(*In, Text);
			}
			return Node;
		}

		bool Wire(UEdGraphNode* From, const TCHAR* Out, UEdGraphNode* To, const TCHAR* In = TEXT("execute"))
		{
			UEdGraphPin* A = From ? From->FindPin(FName(Out), EGPD_Output) : nullptr;
			UEdGraphPin* B = To ? To->FindPin(FName(In), EGPD_Input) : nullptr;
			if (A && B && !Schema->TryCreateConnection(A, B))
			{
				A->MakeLinkTo(B);
			}
			return A && B && A->LinkedTo.Contains(B);
		}

		// A collapsed graph in Graph with one exec pin per side; its tunnels come back for the inner wiring.
		UK2Node_Composite* Collapsed(UEdGraph& Graph, const TCHAR* Title, UK2Node_Tunnel*& OutEntry, UK2Node_Tunnel*& OutExit)
		{
			UK2Node_Composite* Node = Spawn<UK2Node_Composite>(Graph);
			FBlueprintEditorUtils::RenameGraph(Node->BoundGraph, Title);
			OutEntry = Node->GetEntryNode();
			OutExit = Node->GetExitNode();
			OutEntry->CreateUserDefinedPin(TEXT("execute"), ExecType(), EGPD_Output);
			OutExit->CreateUserDefinedPin(TEXT("then"), ExecType(), EGPD_Input);
			Node->ReconstructNode();
			return Node;
		}

		// A macro of this Blueprint with one exec pin per side; its tunnels come back for the inner wiring.
		UEdGraph* Macro(const TCHAR* Name, UK2Node_Tunnel*& OutEntry, UK2Node_Tunnel*& OutExit)
		{
			UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(&Blueprint, FName(Name), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddMacroGraph(&Blueprint, Graph, /*bIsUserCreated*/ true, nullptr);
			OutEntry = nullptr;
			OutExit = nullptr;
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				if (UK2Node_Tunnel* Tunnel = Cast<UK2Node_Tunnel>(Node))
				{
					(Tunnel->bCanHaveOutputs ? OutEntry : OutExit) = Tunnel;
				}
			}
			if (OutEntry && OutExit)
			{
				OutEntry->CreateUserDefinedPin(TEXT("execute"), ExecType(), EGPD_Output);
				OutExit->CreateUserDefinedPin(TEXT("then"), ExecType(), EGPD_Input);
			}
			return Graph;
		}

		// A macro whose body prints each of Texts in order.
		UEdGraph* PrintsMacro(const TCHAR* Name, const TArray<const TCHAR*>& Texts)
		{
			UK2Node_Tunnel* Entry = nullptr;
			UK2Node_Tunnel* Exit = nullptr;
			UEdGraph* Graph = Macro(Name, Entry, Exit);
			UEdGraphNode* Last = Entry;
			const TCHAR* LastPin = TEXT("execute");
			for (const TCHAR* Text : Texts)
			{
				UK2Node_CallFunction* Print = this->Print(*Graph, Text);
				Wire(Last, LastPin, Print);
				Last = Print;
				LastPin = TEXT("then");
			}
			Wire(Last, LastPin, Exit, TEXT("then"));
			return Graph;
		}

		// A call to a static library function in Graph.
		UK2Node_CallFunction* Call(UEdGraph& Graph, UClass* Owner, const TCHAR* Function)
		{
			UK2Node_CallFunction* Node = NewObject<UK2Node_CallFunction>(&Graph);
			Node->FunctionReference.SetExternalMember(FName(Function), Owner);
			Graph.AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			Node->CreateNewGuid();
			Node->PostPlacedNewNode();
			Node->AllocateDefaultPins();
			return Node;
		}

		// Adds Ins to the entry tunnel's outputs and Outs to the exit tunnel's inputs.
		static void AddTunnelPins(UK2Node_Tunnel& Entry, UK2Node_Tunnel& Exit, const TArray<FTunnelPin>& Ins, const TArray<FTunnelPin>& Outs)
		{
			for (const FTunnelPin& Pin : Ins)
			{
				Entry.CreateUserDefinedPin(FName(Pin.Key), Pin.Value, EGPD_Output);
			}
			for (const FTunnelPin& Pin : Outs)
			{
				Exit.CreateUserDefinedPin(FName(Pin.Key), Pin.Value, EGPD_Input);
			}
		}

		// A collapsed graph in Graph whose sides carry exactly Ins and Outs, which may hold no exec pin.
		UK2Node_Composite* CollapsedWith(UEdGraph& Graph, const TCHAR* Title, const TArray<FTunnelPin>& Ins, const TArray<FTunnelPin>& Outs,
			UK2Node_Tunnel*& OutEntry, UK2Node_Tunnel*& OutExit)
		{
			UK2Node_Composite* Node = Spawn<UK2Node_Composite>(Graph);
			FBlueprintEditorUtils::RenameGraph(Node->BoundGraph, Title);
			OutEntry = Node->GetEntryNode();
			OutExit = Node->GetExitNode();
			AddTunnelPins(*OutEntry, *OutExit, Ins, Outs);
			Node->ReconstructNode();
			return Node;
		}

		// A macro of this Blueprint whose sides carry exactly Ins and Outs, which may hold no exec pin.
		UEdGraph* MacroWith(const TCHAR* Name, const TArray<FTunnelPin>& Ins, const TArray<FTunnelPin>& Outs,
			UK2Node_Tunnel*& OutEntry, UK2Node_Tunnel*& OutExit)
		{
			UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(&Blueprint, FName(Name), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddMacroGraph(&Blueprint, Graph, /*bIsUserCreated*/ true, nullptr);
			TunnelsOf(*Graph, OutEntry, OutExit);
			if (OutEntry && OutExit)
			{
				AddTunnelPins(*OutEntry, *OutExit, Ins, Outs);
			}
			return Graph;
		}

		// The entry and exit tunnels of a macro or collapsed graph.
		static void TunnelsOf(const UEdGraph& Graph, UK2Node_Tunnel*& OutEntry, UK2Node_Tunnel*& OutExit)
		{
			OutEntry = nullptr;
			OutExit = nullptr;
			for (UEdGraphNode* Node : Graph.Nodes)
			{
				UK2Node_Tunnel* Tunnel = Node && Node->GetClass() == UK2Node_Tunnel::StaticClass() ? Cast<UK2Node_Tunnel>(Node) : nullptr;
				if (Tunnel)
				{
					(Tunnel->bCanHaveOutputs ? OutEntry : OutExit) = Tunnel;
				}
			}
		}
	};

	// The nodes Pin links to.
	TArray<const UEdGraphNode*> LinkedNodes(const UEdGraphPin* Pin)
	{
		TArray<const UEdGraphNode*> Out;
		for (const UEdGraphPin* Linked : Pin ? Pin->LinkedTo : TArray<UEdGraphPin*>())
		{
			Out.Add(Linked->GetOwningNode());
		}
		return Out;
	}

	// The PrintString call in Graph whose InString default is Text.
	UEdGraphNode* PrintIn(const UEdGraph* Graph, const TCHAR* Text)
	{
		for (UEdGraphNode* Node : Graph ? Graph->Nodes : TArray<TObjectPtr<UEdGraphNode>>())
		{
			const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
			const UEdGraphPin* In = Call ? Call->FindPin(TEXT("InString"), EGPD_Input) : nullptr;
			if (In && In->DefaultValue.Equals(Text, ESearchCase::CaseSensitive))
			{
				return Node;
			}
		}
		return nullptr;
	}
}

BEGIN_DEFINE_SPEC(FBlueprintDslGraphsSpec, "GraphDsl.Blueprint.Graphs", BlueprintDslTest::SpecFlags)
	FTempBlueprints Temp;
	TUniquePtr<UE::ToolsetRegistry::FToolCallExceptionHandler> Errors;

	UBlueprint& Make(const TCHAR* Name) { return *Temp.Make(TEXT("GraphDslGraphs"), Name); }

	UBlueprint& MakeMacroLibrary(const TCHAR* Name)
	{
		Temp.Assets.Add(MakeUnique<UE::GraphDsl::TestKit::TGraphDslAssetFixture<UBlueprint>>(
			*FString::Printf(TEXT("/Temp/GraphDslGraphs_%s"), Name), Name,
			[this](UPackage* Package, const TCHAR* AssetName)
			{
				return Temp.Fixtures.Make(Package, AssetName, AActor::StaticClass(), UBlueprint::StaticClass(),
					UBlueprintGeneratedClass::StaticClass(), BPTYPE_MacroLibrary);
			}));
		return *Temp.Assets.Last()->Asset;
	}

	FString Read(UBlueprint& Blueprint, const FString& Scope = FString())
	{
		FGraphDslReadResult Result;
		Errors->CaptureErrorsIn([&Result, &Blueprint, &Scope]()
		{
			Result = UBlueprintDslToolset::Read(Blueprint.GetPathName(), Scope);
		});
		return Result.Dsl;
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

	// Reads the whole Blueprint, then replaces Old with New in that text.
	FGraphDslWriteResult Edit(UBlueprint& Blueprint, const FString& Old, const FString& New)
	{
		FGraphDslReadResult Before;
		Errors->CaptureErrorsIn([&Before, &Blueprint]()
		{
			Before = UBlueprintDslToolset::Read(Blueprint.GetPathName(), FString());
		});
		FGraphDslTextReplacement Replacement;
		Replacement.OldString = Old;
		Replacement.NewString = New;
		FGraphDslWriteResult Result;
		Errors->CaptureErrorsIn([&Result, &Blueprint, &Replacement, &Before]()
		{
			Result = UBlueprintDslToolset::Edit(Blueprint.GetPathName(), { Replacement }, Before.Revision, FString());
		});
		return Result;
	}

	// The tool error raised so far, which the case then expects; AfterEach fails on any left over.
	FString TakeError()
	{
		const FString Message = Errors->GetException();
		Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
		return Message;
	}

	// Reads, writes the read back whole, and expects the same text again.
	void ExpectRoundTrip(UBlueprint& Blueprint, const FString& First)
	{
		Write(Blueprint, First);
		TestEqualSensitive(TEXT("Read, Write, Read reads the same"), Read(Blueprint), First);
	}

	// Adds the timeline DslFade to Blueprint's event graph and compiles; false when it cannot.
	bool MakeTimeline(UBlueprint& Blueprint, UTimelineTemplate*& OutTemplate)
	{
		UEdGraph& Graph = *FBlueprintEditorUtils::FindEventGraph(&Blueprint);
		UEdGraphNode* Node = nullptr;
		Errors->CaptureErrorsIn([&Node, &Blueprint, &Graph]()
		{
			Node = UBlueprintToolset::AddTimeline(&Blueprint, &Graph, TEXT("DslFade"));
		});
		OutTemplate = Blueprint.FindTimelineTemplateByVariableName(TEXT("DslFade"));
		if (!TestNotNull(FString::Printf(TEXT("AddTimeline creates the timeline (%s)"), *TakeError()), Node)
			|| !TestNotNull(TEXT("the Blueprint holds the timeline"), OutTemplate))
		{
			return false;
		}
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		return true;
	}
END_DEFINE_SPEC(FBlueprintDslGraphsSpec)

void FBlueprintDslGraphsSpec::Define()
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

	It(TEXT("EditInsideCollapsedKeepsComposite"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("EditInside"));
		FBuilder G{ Blueprint };
		UEdGraph& Graph = G.EventGraph();
		UK2Node_CustomEvent* Event = G.Event(Graph, TEXT("DslFoo"));
		UK2Node_Tunnel* Entry = nullptr;
		UK2Node_Tunnel* Exit = nullptr;
		UK2Node_Composite* Composite = G.Collapsed(Graph, TEXT("Do Stuff"), Entry, Exit);
		UEdGraph* Bound = Composite->BoundGraph;
		UK2Node_CallFunction* Inner = G.Print(*Bound, TEXT("hi"));
		UK2Node_CallFunction* After = G.Print(Graph, TEXT("after"));
		TestTrue(TEXT("event into the collapsed graph"), G.Wire(Event, TEXT("then"), Composite));
		TestTrue(TEXT("entry tunnel into the inner print"), G.Wire(Entry, TEXT("execute"), Inner));
		TestTrue(TEXT("inner print into the exit tunnel"), G.Wire(Inner, TEXT("then"), Exit, TEXT("then")));
		TestTrue(TEXT("collapsed graph into the next print"), G.Wire(Composite, TEXT("then"), After));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);

		const FString Before = Read(Blueprint);
		TestTrue(FString::Printf(TEXT("the event calls the collapsed graph:\n%s"), *Before), Before.Contains(TEXT("(`Collapsed|Do Stuff`)")));
		TestTrue(FString::Printf(TEXT("the collapsed graph reads as its own entry:\n%s"), *Before), Before.Contains(TEXT("(collapsed `Do Stuff`")));

		Edit(Blueprint, TEXT("\"hi\""), TEXT("\"bye\""));
		TestTrue(TEXT("the collapsed node is kept"), Graph.Nodes.Contains(Composite));
		TestTrue(TEXT("with its bound graph"), Composite->BoundGraph == Bound);
		UEdGraphNode* Edited = PrintIn(Bound, TEXT("bye"));
		TestNotNull(TEXT("the edit lands in the bound graph"), Edited);
		TestNull(TEXT("which no longer holds the old print"), PrintIn(Bound, TEXT("hi")));
		TestNull(TEXT("nothing was flattened into the event graph"), PrintIn(&Graph, TEXT("bye")));
		const UEdGraphPin* EventThen = Event->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output);
		TestTrue(TEXT("the event still enters the collapsed node"), EventThen && EventThen->LinkedTo.Num() == 1 && EventThen->LinkedTo[0]->GetOwningNode() == Composite);
		const UEdGraphPin* Execute = Entry->FindPin(TEXT("execute"));
		TestTrue(TEXT("the entry tunnel enters the edited print"), Edited && Execute && Execute->LinkedTo.Num() == 1 && Execute->LinkedTo[0]->GetOwningNode() == Edited);
		const UEdGraphPin* ExitThen = Exit->FindPin(TEXT("then"));
		TestTrue(TEXT("which runs into the exit tunnel"), ExitThen && ExitThen->LinkedTo.Num() == 1 && ExitThen->LinkedTo[0]->GetOwningNode() == Edited);
		const FString AfterEdit = Read(Blueprint);
		TestEqualSensitive(TEXT("the read shows the edit and nothing else"), AfterEdit, Before.Replace(TEXT("\"hi\""), TEXT("\"bye\"")));
	});

	It(TEXT("CollapsedRoundTrip"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("Nested"));
		FBuilder G{ Blueprint };
		UEdGraph& Graph = G.EventGraph();
		UK2Node_CustomEvent* Event = G.Event(Graph, TEXT("DslFoo"));
		UK2Node_Tunnel* OuterEntry = nullptr;
		UK2Node_Tunnel* OuterExit = nullptr;
		UK2Node_Composite* Outer = G.Collapsed(Graph, TEXT("DslOuter"), OuterEntry, OuterExit);
		UK2Node_CallFunction* OuterPrint = G.Print(*Outer->BoundGraph, TEXT("outer"));
		UK2Node_Tunnel* InnerEntry = nullptr;
		UK2Node_Tunnel* InnerExit = nullptr;
		UK2Node_Composite* Inner = G.Collapsed(*Outer->BoundGraph, TEXT("DslInner"), InnerEntry, InnerExit);
		UK2Node_CallFunction* InnerPrint = G.Print(*Inner->BoundGraph, TEXT("inner"));
		UK2Node_CallFunction* After = G.Print(Graph, TEXT("after"));
		G.Wire(Event, TEXT("then"), Outer);
		G.Wire(OuterEntry, TEXT("execute"), OuterPrint);
		G.Wire(OuterPrint, TEXT("then"), Inner);
		G.Wire(InnerEntry, TEXT("execute"), InnerPrint);
		G.Wire(InnerPrint, TEXT("then"), InnerExit, TEXT("then"));
		G.Wire(Inner, TEXT("then"), OuterExit, TEXT("then"));
		G.Wire(Outer, TEXT("then"), After);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);

		const FString First = Read(Blueprint);
		for (const TCHAR* Expected : { TEXT("(`Collapsed|DslOuter`)"), TEXT("(collapsed `DslOuter`"), TEXT("(`Collapsed|DslInner`)"), TEXT("(collapsed `DslInner`") })
		{
			TestTrue(FString::Printf(TEXT("the read holds %s:\n%s"), Expected, *First), First.Contains(Expected));
		}
		ExpectRoundTrip(Blueprint, First);
		TestTrue(TEXT("the outer collapsed node is kept"), Graph.Nodes.Contains(Outer));
		TestTrue(TEXT("the inner collapsed node is kept"), Outer->BoundGraph->Nodes.Contains(Inner));
		TestTrue(TEXT("the innermost print is kept"), Inner->BoundGraph->Nodes.Contains(InnerPrint));
	});

	It(TEXT("LocalMacroRoundTrip"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("LocalMacro"));
		FBuilder G{ Blueprint };
		UEdGraph* Macro = G.PrintsMacro(TEXT("DslTwice"), { TEXT("one"), TEXT("two") });
		UK2Node_CustomEvent* Event = G.Event(G.EventGraph(), TEXT("DslFoo"));
		UK2Node_MacroInstance* Call = NewObject<UK2Node_MacroInstance>(&G.EventGraph());
		Call->SetMacroGraph(Macro);
		G.EventGraph().AddNode(Call, /*bFromUI*/ false, /*bSelectNewNode*/ false);
		Call->CreateNewGuid();
		Call->PostPlacedNewNode();
		Call->AllocateDefaultPins();
		G.Wire(Event, TEXT("then"), Call);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);

		const FString First = Read(Blueprint);
		TestTrue(FString::Printf(TEXT("the macro reads:\n%s"), *First), First.Contains(TEXT("(macro `DslTwice`")));
		ExpectRoundTrip(Blueprint, First);

		Edit(Blueprint, TEXT("\"two\""), TEXT("\"three\""));
		TestNotNull(TEXT("the edit lands in the macro graph"), PrintIn(Macro, TEXT("three")));
		TestNull(TEXT("and replaces the old print"), PrintIn(Macro, TEXT("two")));

		// A change only a macro holds shows in Diff.
		UBlueprint& Twin = Make(TEXT("LocalMacroTwin"));
		FBuilder T{ Twin };
		T.PrintsMacro(TEXT("DslTwice"), { TEXT("one"), TEXT("two") });
		FKismetEditorUtilities::CompileBlueprint(&Twin);
		FString Diff;
		Errors->CaptureErrorsIn([&Diff, &Blueprint, &Twin]()
		{
			Diff = UBlueprintDslToolset::Diff(Twin.GetPathName(), Blueprint.GetPathName());
		});
		TestTrue(FString::Printf(TEXT("Diff names the macro graph:\n%s"), *Diff), Diff.Contains(TEXT("macro DslTwice\n")));
		TestFalse(FString::Printf(TEXT("Diff shows the macro once:\n%s"), *Diff), Diff.Contains(TEXT("graph DslTwice")));
		TestTrue(FString::Printf(TEXT("Diff shows the macro change:\n%s"), *Diff), Diff.Contains(TEXT("three")));
	});

	It(TEXT("MacroLibraryRoundTrip"), [this]()
	{
		UBlueprint& Library = MakeMacroLibrary(TEXT("Library"));
		FBuilder G{ Library };
		UEdGraph* Macro = G.PrintsMacro(TEXT("DslLibraryMacro"), { TEXT("first") });
		FKismetEditorUtilities::CompileBlueprint(&Library);

		const FString First = Read(Library);
		TestTrue(FString::Printf(TEXT("the library's macro reads:\n%s"), *First), First.Contains(TEXT("(macro `DslLibraryMacro`")));
		ExpectRoundTrip(Library, First);
		Edit(Library, TEXT("\"first\""), TEXT("\"second\""));
		TestNotNull(TEXT("the edit lands in the library's macro"), PrintIn(Macro, TEXT("second")));
	});

	It(TEXT("TimelineCreateAndTracks"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("Timeline"));
		UEdGraph& Graph = *FBlueprintEditorUtils::FindEventGraph(&Blueprint);
		UEdGraphNode* Node = nullptr;
		Errors->CaptureErrorsIn([&Node, &Blueprint, &Graph]()
		{
			Node = UBlueprintToolset::AddTimeline(&Blueprint, &Graph, TEXT("DslFade"));
		});
		if (!TestNotNull(FString::Printf(TEXT("AddTimeline creates the timeline (%s)"), *TakeError()), Node))
		{
			return;
		}
		UTimelineTemplate* Template = Blueprint.FindTimelineTemplateByVariableName(TEXT("DslFade"));
		TestNotNull(TEXT("the Blueprint holds the timeline"), Template);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);

		Write(Blueprint, TEXT(
			"(event `DslGo`\n"
			"  (`Timeline|DslFade`\n"
			"    (tracks :length 2.0\n"
			"      (float `Alpha` (0.0 0.0) (2.0 1.0))\n"
			"      (event `Fire` 1.0))\n"
			"    (:`Fire` (`KismetSystemLibrary.PrintString` \"fired\"))))\n"));
		if (!TestNotNull(TEXT("the timeline survives the write"), Template))
		{
			return;
		}
		TestEqual(TEXT("the length is set"), Template->TimelineLength, 2.f);
		if (TestEqual(TEXT("one float track"), Template->FloatTracks.Num(), 1) && Template->FloatTracks[0].CurveFloat)
		{
			TestEqual(TEXT("named Alpha"), Template->FloatTracks[0].GetTrackName(), FName(TEXT("Alpha")));
			TestEqual(TEXT("with two keys"), Template->FloatTracks[0].CurveFloat->FloatCurve.GetNumKeys(), 2);
		}
		if (TestEqual(TEXT("one event track"), Template->EventTracks.Num(), 1) && Template->EventTracks[0].CurveKeys)
		{
			TestEqual(TEXT("named Fire"), Template->EventTracks[0].GetTrackName(), FName(TEXT("Fire")));
			TestEqual(TEXT("with one key"), Template->EventTracks[0].CurveKeys->FloatCurve.GetNumKeys(), 1);
		}
		const UEdGraphPin* Fire = Node->FindPin(TEXT("Fire"), EGPD_Output);
		TestTrue(TEXT("the event track's pin runs the print"), Fire && Fire->LinkedTo.Num() == 1);

		const FString First = Read(Blueprint);
		TestTrue(FString::Printf(TEXT("the read shows the float track:\n%s"), *First), First.Contains(TEXT("(float `Alpha` (0.0 0.0) (2.0 1.0))")));
		TestTrue(FString::Printf(TEXT("the read shows the event track:\n%s"), *First), First.Contains(TEXT("(event `Fire` 1.0)")));
		ExpectRoundTrip(Blueprint, First);
	});

	It(TEXT("TimelineRefusesTrackNameTooLongForFName"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("TimelineLongName"));
		UTimelineTemplate* Template = nullptr;
		if (!MakeTimeline(Blueprint, Template))
		{
			return;
		}
		const FString LongName = FString::ChrN(NAME_SIZE + 10, TEXT('A'));
		Write(Blueprint, FString::Printf(TEXT("(event `DslGo` (`Timeline|DslFade` (tracks (float `%s` (0.0 0.0)))))\n"), *LongName));
		const FString Error = TakeError();
		TestTrue(FString::Printf(TEXT("the write names the name limit: %s"), *Error), Error.Contains(FString::Printf(TEXT("at most %d"), NAME_SIZE - 1)));
		TestEqual(TEXT("no track is added"), Template->FloatTracks.Num(), 0);
	});

	It(TEXT("TimelineRefusesTrackNamedAfterBuiltInPin"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("TimelinePinName"));
		UTimelineTemplate* Template = nullptr;
		if (!MakeTimeline(Blueprint, Template))
		{
			return;
		}
		for (const TCHAR* PinName : { TEXT("Play"), TEXT("Update"), TEXT("Finished"), TEXT("Direction"), TEXT("NewTime"), TEXT("SetNewTime") })
		{
			Write(Blueprint, FString::Printf(TEXT("(event `DslGo` (`Timeline|DslFade` (tracks (float `%s` (0.0 0.0)))))\n"), PinName));
			const FString FloatError = TakeError();
			TestTrue(FString::Printf(TEXT("a float track `%s` is refused as a pin of the node: %s"), PinName, *FloatError),
				FloatError.Contains(FString::Printf(TEXT("`%s`"), PinName)) && FloatError.Contains(TEXT("pin")));
			Write(Blueprint, FString::Printf(TEXT("(event `DslGo` (`Timeline|DslFade` (tracks (event `%s` 1.0))))\n"), PinName));
			const FString EventError = TakeError();
			TestTrue(FString::Printf(TEXT("an event track `%s` is refused as a pin of the node: %s"), PinName, *EventError),
				EventError.Contains(FString::Printf(TEXT("`%s`"), PinName)) && EventError.Contains(TEXT("pin")));
		}
		TestEqual(TEXT("no float track is added"), Template->FloatTracks.Num(), 0);
		TestEqual(TEXT("no event track is added"), Template->EventTracks.Num(), 0);
	});

	It(TEXT("TimelineRefusesNonFiniteAndTinyNumbers"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("TimelineNumbers"));
		UTimelineTemplate* Template = nullptr;
		if (!MakeTimeline(Blueprint, Template))
		{
			return;
		}
		const float LengthBefore = Template->TimelineLength;
		for (const TCHAR* Length : { TEXT("inf"), TEXT("nan"), TEXT("1e39"), TEXT("0.00001"), TEXT("1e-30") })
		{
			Write(Blueprint, FString::Printf(TEXT("(event `DslGo` (`Timeline|DslFade` (tracks :length %s)))\n"), Length));
			const FString Error = TakeError();
			TestTrue(FString::Printf(TEXT(":length %s is refused naming the minimum: %s"), Length, *Error), Error.Contains(TEXT(":length")) && Error.Contains(TEXT("0.0001")));
		}
		TestEqual(TEXT("the length is unchanged"), Template->TimelineLength, LengthBefore);
		for (const TCHAR* Track : { TEXT("(float `Alpha` (nan 0.0))"), TEXT("(float `Alpha` (inf 0.0))"), TEXT("(float `Alpha` (0.0 1e39))"),
			TEXT("(float `Alpha` (0.0 -inf))"), TEXT("(event `Fire` nan)"), TEXT("(event `Fire` -1e39)") })
		{
			Write(Blueprint, FString::Printf(TEXT("(event `DslGo` (`Timeline|DslFade` (tracks %s)))\n"), Track));
			const FString Error = TakeError();
			TestTrue(FString::Printf(TEXT("%s is refused as not finite: %s"), Track, *Error), Error.Contains(TEXT("finite")));
		}
		TestEqual(TEXT("no float track is added"), Template->FloatTracks.Num(), 0);
		TestEqual(TEXT("no event track is added"), Template->EventTracks.Num(), 0);
	});

	It(TEXT("TimelineWrittenLengthTakesEffect"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("TimelineLengthMode"));
		UTimelineTemplate* Template = nullptr;
		if (!MakeTimeline(Blueprint, Template))
		{
			return;
		}
		Template->LengthMode = ETimelineLengthMode::TL_LastKeyFrame;
		Write(Blueprint, TEXT("(event `DslGo` (`Timeline|DslFade` (tracks :length 3.0)))\n"));
		TestEqual(TEXT("a written length makes the length the timeline's own"), Template->LengthMode.GetValue(), ETimelineLengthMode::TL_TimelineLength);
		TestEqual(TEXT("the written length is set"), Template->TimelineLength, 3.f);
		const FString Written = Read(Blueprint);
		TestTrue(FString::Printf(TEXT("the read shows the length:\n%s"), *Written), Written.Contains(TEXT("(tracks :length 3.0)")));

		Template->LengthMode = ETimelineLengthMode::TL_LastKeyFrame;
		const FString LastKey = Read(Blueprint);
		TestTrue(FString::Printf(TEXT("the read shows the last key sets the length:\n%s"), *LastKey), LastKey.Contains(TEXT("(tracks :length last-keyframe)")));
		ExpectRoundTrip(Blueprint, LastKey);
		TestEqual(TEXT("the round trip keeps the last-key mode"), Template->LengthMode.GetValue(), ETimelineLengthMode::TL_LastKeyFrame);

		Edit(Blueprint, TEXT(":length last-keyframe"), TEXT(":length 4.0"));
		TestEqual(TEXT("an edited length makes the length the timeline's own"), Template->LengthMode.GetValue(), ETimelineLengthMode::TL_TimelineLength);
		TestEqual(TEXT("the edited length is set"), Template->TimelineLength, 4.f);
		Edit(Blueprint, TEXT(":length 4.0"), TEXT(":length last-keyframe"));
		TestEqual(TEXT("last-keyframe hands the length to the last key"), Template->LengthMode.GetValue(), ETimelineLengthMode::TL_LastKeyFrame);
		TestEqual(TEXT("and leaves the stored length alone"), Template->TimelineLength, 4.f);
	});

	It(TEXT("TimelineKeysReadAtFullPrecision"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("TimelinePrecision"));
		UTimelineTemplate* Template = nullptr;
		if (!MakeTimeline(Blueprint, Template))
		{
			return;
		}
		const float Third = 1.f / 3.f;
		const float Fine = 0.123456789f;
		const float Tiny = 1.5e-7f;
		Write(Blueprint, TEXT("(event `DslGo` (`Timeline|DslFade` (tracks (float `Alpha` (0.0 0.0) (1.0 0.5)) (event `Fire` 1.0))))\n"));
		UCurveFloat* Curve = Template->FloatTracks.Num() == 1 ? Template->FloatTracks[0].CurveFloat.Get() : nullptr;
		UCurveFloat* Events = Template->EventTracks.Num() == 1 ? Template->EventTracks[0].CurveKeys.Get() : nullptr;
		if (!TestNotNull(TEXT("the float track has a curve"), Curve) || !TestNotNull(TEXT("the event track has a curve"), Events))
		{
			return;
		}
		check(Curve && Events);
		Curve->FloatCurve.Reset();
		Curve->FloatCurve.AddKey(Third, Fine);
		Curve->FloatCurve.AddKey(1.f, 0.5f);
		Curve->FloatCurve.AddKey(2.f, Tiny);
		Events->FloatCurve.Reset();
		Events->FloatCurve.AddKey(Third, 0.f);

		const FString First = Read(Blueprint);
		const FString Spelled = FString::Printf(TEXT("(float `Alpha` (%s %s) (1.0 0.5) (2.0 %s))"),
			*UE::GraphDsl::CanonicalFloatText(Third), *UE::GraphDsl::CanonicalFloatText(Fine), *UE::GraphDsl::CanonicalFloatText(Tiny));
		TestTrue(FString::Printf(TEXT("the read spells each key so it reads back as the same float, %s:\n%s"), *Spelled, *First), First.Contains(Spelled));
		ExpectRoundTrip(Blueprint, First);

		Edit(Blueprint, TEXT("(1.0 0.5)"), TEXT("(1.0 0.75)"));
		const TArray<FRichCurveKey>& Keys = Curve->FloatCurve.GetConstRefOfKeys();
		if (TestEqual(TEXT("three keys"), Keys.Num(), 3))
		{
			TestEqual(TEXT("the first key's time is kept exactly"), Keys[0].Time, Third);
			TestEqual(TEXT("the first key's value is kept exactly"), Keys[0].Value, Fine);
			TestEqual(TEXT("the edited key takes its value"), Keys[1].Value, 0.75f);
			TestEqual(TEXT("the last key's value is kept exactly"), Keys[2].Value, Tiny);
		}
		const TArray<FRichCurveKey>& EventKeys = Events->FloatCurve.GetConstRefOfKeys();
		TestTrue(TEXT("the event time is kept exactly"), EventKeys.Num() == 1 && EventKeys[0].Time == Third);
	});

	It(TEXT("TimelineKeyEditKeepsInterpolationAndTangents"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("TimelineInterp"));
		UTimelineTemplate* Template = nullptr;
		if (!MakeTimeline(Blueprint, Template))
		{
			return;
		}
		Write(Blueprint, TEXT("(event `DslGo` (`Timeline|DslFade` (tracks (float `Alpha` (0.0 0.0) (1.0 1.0) (2.0 1.0) (3.0 0.0)))))\n"));
		UCurveFloat* Curve = Template->FloatTracks.Num() == 1 ? Template->FloatTracks[0].CurveFloat.Get() : nullptr;
		if (!TestNotNull(TEXT("the float track has a curve"), Curve) || !Curve || !TestEqual(TEXT("four keys"), Curve->FloatCurve.GetNumKeys(), 4))
		{
			return;
		}
		// The engine flattens tangents beside a constant key, so the keys with set tangents sit before it.
		{
			TArray<FRichCurveKey>& Keys = Curve->FloatCurve.Keys;
			Keys[0].InterpMode = RCIM_Cubic;
			Keys[0].TangentMode = RCTM_User;
			Keys[0].ArriveTangent = 2.5f;
			Keys[0].LeaveTangent = -1.5f;
			Keys[1].InterpMode = RCIM_Cubic;
			Keys[1].TangentMode = RCTM_Break;
			Keys[1].ArriveTangent = 0.25f;
			Keys[1].LeaveTangent = 0.75f;
			Keys[2].InterpMode = RCIM_Constant;
			Keys[3].InterpMode = RCIM_Cubic;
			Keys[3].TangentMode = RCTM_Break;
		}

		Edit(Blueprint, TEXT("(1.0 1.0) (2.0 1.0) (3.0 0.0)"), TEXT("(1.0 0.5) (2.0 1.0) (3.0 0.0) (4.0 0.0)"));
		const TArray<FRichCurveKey>& Keys = Curve->FloatCurve.GetConstRefOfKeys();
		if (!TestEqual(TEXT("five keys"), Keys.Num(), 5))
		{
			return;
		}
		TestEqual(TEXT("the first key stays cubic"), Keys[0].InterpMode.GetValue(), RCIM_Cubic);
		TestEqual(TEXT("with user tangents"), Keys[0].TangentMode.GetValue(), RCTM_User);
		TestEqual(TEXT("its arrive tangent kept"), Keys[0].ArriveTangent, 2.5f);
		TestEqual(TEXT("its leave tangent kept"), Keys[0].LeaveTangent, -1.5f);
		TestEqual(TEXT("the edited key takes its value"), Keys[1].Value, 0.5f);
		TestEqual(TEXT("and stays cubic"), Keys[1].InterpMode.GetValue(), RCIM_Cubic);
		TestEqual(TEXT("with broken tangents"), Keys[1].TangentMode.GetValue(), RCTM_Break);
		TestEqual(TEXT("its arrive tangent kept"), Keys[1].ArriveTangent, 0.25f);
		TestEqual(TEXT("its leave tangent kept"), Keys[1].LeaveTangent, 0.75f);
		TestEqual(TEXT("the third key stays constant"), Keys[2].InterpMode.GetValue(), RCIM_Constant);
		// The curve editor gives a new key the interpolation and tangent mode of the key before it.
		TestEqual(TEXT("the new key interpolates as the key before it"), Keys[4].InterpMode.GetValue(), RCIM_Cubic);
		TestEqual(TEXT("with its tangent mode"), Keys[4].TangentMode.GetValue(), RCTM_Break);
	});

	It(TEXT("TimelineRefusesKeyEditOnExternalCurve"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("TimelineExternal"));
		UTimelineTemplate* Template = nullptr;
		if (!MakeTimeline(Blueprint, Template))
		{
			return;
		}
		Write(Blueprint, TEXT("(event `DslGo` (`Timeline|DslFade`))\n"));
		UPackage* Package = CreatePackage(TEXT("/Temp/GraphDslGraphs_ExternalCurve"));
		UCurveFloat* Asset = NewObject<UCurveFloat>(Package, TEXT("ExternalCurve"), RF_Public | RF_Standalone | RF_Transactional);
		ON_SCOPE_EXIT
		{
			Asset->ClearFlags(RF_Standalone);
		};
		Asset->FloatCurve.AddKey(0.f, 0.f);
		Asset->FloatCurve.AddKey(1.f, 1.f);
		FTTFloatTrack Track;
		Track.SetTrackName(TEXT("Shared"), Template);
		Track.CurveFloat = Asset;
		Track.bIsExternalCurve = true;
		Template->FloatTracks.Add(Track);
		Template->AddDisplayTrack(FTTTrackId(FTTTrackBase::TT_FloatInterp, 0));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);

		const FString First = Read(Blueprint);
		TestTrue(FString::Printf(TEXT("the read shows the asset's keys:\n%s"), *First), First.Contains(TEXT("(float `Shared` (0.0 0.0) (1.0 1.0))")));
		ExpectRoundTrip(Blueprint, First);
		Edit(Blueprint, TEXT("(1.0 1.0)"), TEXT("(1.0 2.0)"));
		const FString Error = TakeError();
		TestTrue(FString::Printf(TEXT("the key edit is refused naming the asset: %s"), *Error), Error.Contains(Asset->GetPathName()));
		TestEqual(TEXT("the asset keeps its keys"), Asset->FloatCurve.Eval(1.f), 1.f);
		TestTrue(TEXT("the track still plays the asset"), Template->FloatTracks.Num() == 1 && Template->FloatTracks[0].CurveFloat == Asset);
	});

	It(TEXT("TimelineKeyEditUndoesOnEditorCurve"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("TimelineUndo"));
		UTimelineTemplate* Template = nullptr;
		if (!MakeTimeline(Blueprint, Template) || !TestNotNull(TEXT("the editor"), GEditor))
		{
			return;
		}
		Write(Blueprint, TEXT("(event `DslGo` (`Timeline|DslFade`))\n"));
		// The timeline editor creates its curves public but not transactional.
		UCurveFloat* Curve = NewObject<UCurveFloat>(Blueprint.GeneratedClass, NAME_None, RF_Public);
		Curve->FloatCurve.AddKey(0.f, 0.f);
		Curve->FloatCurve.AddKey(1.f, 1.f);
		FTTFloatTrack Track;
		Track.SetTrackName(TEXT("Alpha"), Template);
		Track.CurveFloat = Curve;
		Template->FloatTracks.Add(Track);
		Template->AddDisplayTrack(FTTTrackId(FTTTrackBase::TT_FloatInterp, 0));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);

		Edit(Blueprint, TEXT("(1.0 1.0)"), TEXT("(1.0 2.0)"));
		if (!TestEqual(TEXT("the edit lands"), Curve->FloatCurve.Eval(1.f), 2.f))
		{
			return;
		}
		check(GEditor);
		GEditor->UndoTransaction();
		TestEqual(TEXT("undo restores the key"), Curve->FloatCurve.Eval(1.f), 1.f);

		// A write that fails after the tracks apply rolls their keys back.
		Write(Blueprint, TEXT(
			"(event `DslGo`\n"
			"  (`Timeline|DslFade` (tracks (float `Alpha` (0.0 0.0) (1.0 3.0)))\n"
			"    (:`Update` (`DslNoSuchFunction.Nothing`))))\n"));
		TestFalse(TEXT("the failing write raises an error"), TakeError().IsEmpty());
		TestEqual(TEXT("the failed write leaves the key"), Curve->FloatCurve.Eval(1.f), 1.f);
	});

	// A macro whose entry has no exec output reads as its own entry, and its body is kept.
	It(TEXT("PinlessAndDataOnlyMacrosReadAsEntries"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("DataMacro"));
		FBuilder G{ Blueprint };
		UK2Node_Tunnel* Entry = nullptr;
		UK2Node_Tunnel* Exit = nullptr;
		UEdGraph* Pinless = G.MacroWith(TEXT("DslPinless"), {}, {}, Entry, Exit);
		UEdGraph* Pure = G.MacroWith(TEXT("DslPure"), { { TEXT("In"), IntType() } }, { { TEXT("Out"), StringType() } }, Entry, Exit);
		UK2Node_CallFunction* Conv = G.Call(*Pure, UKismetStringLibrary::StaticClass(), TEXT("Conv_IntToString"));
		TestTrue(TEXT("the input feeds the conversion"), G.Wire(Entry, TEXT("In"), Conv, TEXT("InInt")));
		TestTrue(TEXT("the conversion feeds the output"), G.Wire(Conv, TEXT("ReturnValue"), Exit, TEXT("Out")));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);

		const FString First = Read(Blueprint);
		TestTrue(FString::Printf(TEXT("the pinless macro reads as its own entry:\n%s"), *First), First.Contains(TEXT("(macro `DslPinless`")));
		TestTrue(FString::Printf(TEXT("the data-only macro reads as its own entry:\n%s"), *First), First.Contains(TEXT("(macro `DslPure`")));
		const FString Scoped = Read(Blueprint, TEXT("DslPure"));
		TestTrue(FString::Printf(TEXT("the data-only macro's scope reads its entry:\n%s"), *Scoped), Scoped.Contains(TEXT("(macro `DslPure`")));
		Write(Blueprint, First);
		TestTrue(TEXT("the pinless macro is kept"), Blueprint.MacroGraphs.Contains(Pinless));
		TestTrue(TEXT("the data-only macro keeps its body"), Pure->Nodes.Contains(Conv));
		TestTrue(TEXT("which still feeds its output"), LinkedNodes(Exit->FindPin(TEXT("Out"))) == TArray<const UEdGraphNode*>{ Conv });
		TestTrue(TEXT("and still reads its input"), LinkedNodes(Entry->FindPin(TEXT("In"))) == TArray<const UEdGraphNode*>{ Conv });
		TestEqualSensitive(TEXT("Read, Write, Read reads the same"), Read(Blueprint), First);
	});

	// A collapsed graph with exec pins inside a pure collapsed graph reads as its own entry, and a write keeps its body.
	It(TEXT("ExecCollapsedInsidePureCollapsedReads"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("NestedInPure"));
		FBuilder G{ Blueprint };
		UEdGraph& Graph = G.EventGraph();
		UK2Node_CustomEvent* Event = G.Event(Graph, TEXT("DslFoo"));
		UK2Node_Tunnel* PureEntry = nullptr;
		UK2Node_Tunnel* PureExit = nullptr;
		UK2Node_Composite* Pure = G.CollapsedWith(Graph, TEXT("DslPureBox"), {}, { { TEXT("Value"), StringType() } }, PureEntry, PureExit);
		UK2Node_CallFunction* Name = G.Call(*Pure->BoundGraph, UKismetSystemLibrary::StaticClass(), TEXT("GetGameName"));
		TestTrue(TEXT("the inner value feeds the pure graph's output"), G.Wire(Name, TEXT("ReturnValue"), PureExit, TEXT("Value")));
		UK2Node_CallFunction* Shown = G.Print(Graph, TEXT("shown"));
		TestTrue(TEXT("the event runs the print"), G.Wire(Event, TEXT("then"), Shown));
		TestTrue(TEXT("the pure graph feeds the print"), G.Wire(Pure, TEXT("Value"), Shown, TEXT("InString")));
		UK2Node_Tunnel* DeepEntry = nullptr;
		UK2Node_Tunnel* DeepExit = nullptr;
		UK2Node_Composite* Deep = G.Collapsed(*Pure->BoundGraph, TEXT("DslDeep"), DeepEntry, DeepExit);
		UK2Node_CallFunction* DeepPrint = G.Print(*Deep->BoundGraph, TEXT("deep"));
		G.Wire(DeepEntry, TEXT("execute"), DeepPrint);
		G.Wire(DeepPrint, TEXT("then"), DeepExit, TEXT("then"));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);

		const FString First = Read(Blueprint);
		TestTrue(FString::Printf(TEXT("the nested collapsed graph reads as its own entry:\n%s"), *First), First.Contains(TEXT("(collapsed `DslDeep`")));
		TestTrue(FString::Printf(TEXT("with its body:\n%s"), *First), First.Contains(TEXT("\"deep\"")));
		ExpectRoundTrip(Blueprint, First);
		TestTrue(TEXT("the nested collapsed node is kept"), Pure->BoundGraph->Nodes.Contains(Deep));
		TestTrue(TEXT("with its body"), Deep->BoundGraph->Nodes.Contains(DeepPrint));

		// A statement that no longer reads the pure collapsed graph's value keeps the collapsed graph inside it.
		Edit(Blueprint, TEXT("(`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetGameName`))"), TEXT("(`KismetSystemLibrary.PrintString` \"plain\")"));
		AddInfo(FString::Printf(TEXT("after the edit the pure collapsed node is %s"), Graph.Nodes.Contains(Pure) ? TEXT("kept") : TEXT("gone")));
		const FString Edited = Read(Blueprint);
		TestTrue(FString::Printf(TEXT("the edit applied:\n%s"), *Edited), Edited.Contains(TEXT("\"plain\"")));
		TestTrue(FString::Printf(TEXT("the nested collapsed graph still reads as its own entry:\n%s"), *Edited), Edited.Contains(TEXT("(collapsed `DslDeep`")));
		TestTrue(FString::Printf(TEXT("with its body:\n%s"), *Edited), Edited.Contains(TEXT("\"deep\"")));
	});

	// A collapsed node with outputs only, pure or exec, leaves what follows it read or kept.
	It(TEXT("OutputOnlyCollapsedKeepsWhatFollows"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("OutputOnly"));
		FBuilder G{ Blueprint };
		UEdGraph& Graph = G.EventGraph();
		UK2Node_CustomEvent* Event = G.Event(Graph, TEXT("DslFoo"));
		UK2Node_Tunnel* Entry = nullptr;
		UK2Node_Tunnel* Exit = nullptr;
		UK2Node_Composite* Pure = G.CollapsedWith(Graph, TEXT("DslValue"), {}, { { TEXT("Value"), StringType() } }, Entry, Exit);
		G.Wire(G.Call(*Pure->BoundGraph, UKismetSystemLibrary::StaticClass(), TEXT("GetGameName")), TEXT("ReturnValue"), Exit, TEXT("Value"));
		UK2Node_CallFunction* Shown = G.Print(Graph, TEXT("shown"));
		UK2Node_CallFunction* Tail = G.Print(Graph, TEXT("tail"));
		G.Wire(Event, TEXT("then"), Shown);
		G.Wire(Pure, TEXT("Value"), Shown, TEXT("InString"));
		G.Wire(Shown, TEXT("then"), Tail);
		UK2Node_Composite* Starter = G.CollapsedWith(Graph, TEXT("DslStarter"), {}, { { TEXT("then"), ExecType() } }, Entry, Exit);
		UK2Node_CallFunction* Follow = G.Print(Graph, TEXT("follow"));
		TestTrue(TEXT("the exec-output-only collapsed node runs the print"), G.Wire(Starter, TEXT("then"), Follow));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);

		const FString First = Read(Blueprint);
		TestTrue(FString::Printf(TEXT("the statement after the pure collapsed node reads:\n%s"), *First), First.Contains(TEXT("\"tail\"")));
		AddInfo(FString::Printf(TEXT("the read %s the print after the exec-output-only collapsed node"), First.Contains(TEXT("\"follow\"")) ? TEXT("shows") : TEXT("does not show")));
		Write(Blueprint, First);
		TestTrue(TEXT("the print after the pure collapsed node is kept"), Graph.Nodes.Contains(Tail));
		TestTrue(TEXT("the exec-output-only collapsed node is kept"), Graph.Nodes.Contains(Starter));
		TestTrue(TEXT("the print it runs is kept"), Graph.Nodes.Contains(Follow));
		TestTrue(TEXT("and still runs from it"), LinkedNodes(Starter->FindPin(TEXT("then"))) == TArray<const UEdGraphNode*>{ Follow });
		TestEqualSensitive(TEXT("Read, Write, Read reads the same"), Read(Blueprint), First);
	});

	// Deleting an event keeps a collapsed graph it runs, which reads as an entry of its own.
	It(TEXT("DeletingAnEventKeepsItsCollapsedGraph"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("DeleteKeeps"));
		FBuilder G{ Blueprint };
		UEdGraph& Graph = G.EventGraph();
		UK2Node_CustomEvent* Event = G.Event(Graph, TEXT("DslFoo"));
		UK2Node_Tunnel* Entry = nullptr;
		UK2Node_Tunnel* Exit = nullptr;
		UK2Node_Composite* Composite = G.Collapsed(Graph, TEXT("DslKept"), Entry, Exit);
		UK2Node_CallFunction* Inner = G.Print(*Composite->BoundGraph, TEXT("hi"));
		G.Wire(Event, TEXT("then"), Composite);
		G.Wire(Entry, TEXT("execute"), Inner);
		G.Wire(Inner, TEXT("then"), Exit, TEXT("then"));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		TestTrue(TEXT("the collapsed graph reads as its own entry"), Read(Blueprint).Contains(TEXT("(collapsed `DslKept`")));

		Write(Blueprint, TEXT("(event `DslFoo` :!delete)\n"));
		TakeError();
		TestTrue(TEXT("the collapsed node is kept"), Graph.Nodes.Contains(Composite));
		TestTrue(TEXT("with its body"), Composite->BoundGraph && Composite->BoundGraph->Nodes.Contains(Inner));
		TestTrue(TEXT("and still reads as its own entry"), Read(Blueprint).Contains(TEXT("(collapsed `DslKept`")));
	});

	// An event head scoped to a macro graph of the same name does not rewrite the macro's entry.
	It(TEXT("EventHeadLeavesSameNamedMacro"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("EventHeadMacro"));
		FBuilder G{ Blueprint };
		UEdGraph* Macro = G.PrintsMacro(TEXT("DslTwice"), { TEXT("one"), TEXT("two") });
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		Write(Blueprint, TEXT("(event `DslTwice`\n  (:`execute`\n    (`KismetSystemLibrary.PrintString` \"x\")\n    (exit `then`)))\n"), TEXT("DslTwice"));
		const FString Error = TakeError();
		TestTrue(FString::Printf(TEXT("the write is refused and says to write the macro head (got: %s)"), *Error), Error.Contains(TEXT("(macro `DslTwice` ...)")));
		TestNotNull(TEXT("the macro keeps its first print"), PrintIn(Macro, TEXT("one")));
		TestNotNull(TEXT("and its second"), PrintIn(Macro, TEXT("two")));
		TestNull(TEXT("and takes no new print"), PrintIn(Macro, TEXT("x")));
	});

	// A whole-document event named like a collapsed graph is an event, not the collapsed graph's entry.
	It(TEXT("EventNamedLikeCollapsedGraphStaysAnEvent"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("EventLikeCollapsed"));
		FBuilder G{ Blueprint };
		UEdGraph& Graph = G.EventGraph();
		UK2Node_CustomEvent* Event = G.Event(Graph, TEXT("DslFoo"));
		UK2Node_Tunnel* Entry = nullptr;
		UK2Node_Tunnel* Exit = nullptr;
		UK2Node_Composite* Composite = G.Collapsed(Graph, TEXT("DslStuff"), Entry, Exit);
		UK2Node_CallFunction* Inner = G.Print(*Composite->BoundGraph, TEXT("hi"));
		G.Wire(Event, TEXT("then"), Composite);
		G.Wire(Entry, TEXT("execute"), Inner);
		G.Wire(Inner, TEXT("then"), Exit, TEXT("then"));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);

		Write(Blueprint, TEXT("(event `DslStuff`\n  (:`execute`\n    (`KismetSystemLibrary.PrintString` \"evt\")\n    (exit `then`)))\n"));
		AddInfo(FString::Printf(TEXT("the write returned: %s"), *TakeError()));
		TestNotNull(TEXT("the collapsed graph keeps its body"), PrintIn(Composite->BoundGraph, TEXT("hi")));
		TestNull(TEXT("and takes nothing of the event's"), PrintIn(Composite->BoundGraph, TEXT("evt")));
		TestTrue(TEXT("the entry tunnel still runs the inner print"), LinkedNodes(Entry->FindPin(TEXT("execute"))) == TArray<const UEdGraphNode*>{ Inner });
	});

	// A scoped macro or collapsed entry must name the graph the scope selects.
	It(TEXT("ScopedTunnelEntryNamesItsGraph"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("ScopedTunnel"));
		FBuilder G{ Blueprint };
		UEdGraph* Macro = G.PrintsMacro(TEXT("DslTwice"), { TEXT("one") });
		G.PrintsMacro(TEXT("DslOther"), { TEXT("other") });
		UEdGraph& Graph = G.EventGraph();
		UK2Node_Tunnel* Entry = nullptr;
		UK2Node_Tunnel* Exit = nullptr;
		UK2Node_Composite* Composite = G.Collapsed(Graph, TEXT("DslStuff"), Entry, Exit);
		G.Wire(G.Event(Graph, TEXT("DslFoo")), TEXT("then"), Composite);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Body = TEXT("\n  (:`execute`\n    (`KismetSystemLibrary.PrintString` \"x\")\n    (exit `then`)))\n");

		Write(Blueprint, FString(TEXT("(macro `DslOther`")) + Body, TEXT("DslTwice"));
		TestFalse(TEXT("another macro's entry scoped to this macro is refused"), TakeError().IsEmpty());
		TestNotNull(TEXT("the macro keeps its print"), PrintIn(Macro, TEXT("one")));
		TestNull(TEXT("and takes no new print"), PrintIn(Macro, TEXT("x")));

		Write(Blueprint, FString(TEXT("(collapsed `DslStuff`")) + Body, TEXT("EventGraph"));
		TestFalse(TEXT("a collapsed graph's entry scoped to the graph holding its node is refused"), TakeError().IsEmpty());
		TestNull(TEXT("the event graph takes no new print"), PrintIn(&Graph, TEXT("x")));
		TestNull(TEXT("nor does the collapsed graph"), PrintIn(Composite->BoundGraph, TEXT("x")));
	});

	// Rewriting a sectioned macro entry with a section left out or left bare clears that section's old flow.
	It(TEXT("SectionedEntryRewriteClearsOldFlow"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("SectionClears"));
		FBuilder G{ Blueprint };
		UEdGraph* Omitted = G.PrintsMacro(TEXT("DslOmitted"), { TEXT("one") });
		UEdGraph* Bare = G.PrintsMacro(TEXT("DslBare"), { TEXT("one") });
		UEdGraph* Direct = G.PrintsMacro(TEXT("DslDirect"), {});
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString DirectRead = Read(Blueprint, TEXT("DslDirect"));
		TestTrue(FString::Printf(TEXT("the direct flow reads as an exit:\n%s"), *DirectRead), DirectRead.Contains(TEXT("(exit `then`)")));

		const TPair<UEdGraph*, FString> Cases[] = {
			{ Omitted, TEXT("(macro `DslOmitted`)\n") },
			{ Bare, TEXT("(macro `DslBare`\n  (:`execute`))\n") },
			{ Direct, TEXT("(macro `DslDirect`\n  (:`execute`))\n") },
		};
		for (const TPair<UEdGraph*, FString>& Case : Cases)
		{
			Write(Blueprint, Case.Value, Case.Key->GetName());
			UK2Node_Tunnel* Entry = nullptr;
			UK2Node_Tunnel* Exit = nullptr;
			FBuilder::TunnelsOf(*Case.Key, Entry, Exit);
			const FString Name = Case.Key->GetName();
			TestTrue(FString::Printf(TEXT("%s: the entry's exec output runs nothing"), *Name), Entry && LinkedNodes(Entry->FindPin(TEXT("execute"))).IsEmpty());
			TestTrue(FString::Printf(TEXT("%s: nothing runs into the exit"), *Name), Exit && LinkedNodes(Exit->FindPin(TEXT("then"))).IsEmpty());
			TestNull(FString::Printf(TEXT("%s: the old print is gone"), *Name), PrintIn(Case.Key, TEXT("one")));
		}
	});

	// An exit output changed from a linked value to a literal takes the literal, and undo restores it.
	It(TEXT("ExitOutputLiteralReplacesLink"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("ExitLiteral"));
		FBuilder G{ Blueprint };
		UK2Node_Tunnel* Entry = nullptr;
		UK2Node_Tunnel* Exit = nullptr;
		UEdGraph* Macro = G.MacroWith(TEXT("DslPass"), { { TEXT("execute"), ExecType() }, { TEXT("In"), IntType() } },
			{ { TEXT("then"), ExecType() }, { TEXT("Out"), IntType() } }, Entry, Exit);
		G.Wire(Entry, TEXT("execute"), Exit, TEXT("then"));
		G.Wire(Entry, TEXT("In"), Exit, TEXT("Out"));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString First = Read(Blueprint, TEXT("DslPass"));
		if (!TestTrue(FString::Printf(TEXT("the exit reads the input:\n%s"), *First), First.Contains(TEXT("(exit `then` :`Out` In)"))))
		{
			return;
		}
		Write(Blueprint, First.Replace(TEXT(":`Out` In)"), TEXT(":`Out` 5)")), TEXT("DslPass"));
		const UEdGraphPin* Out = Exit->FindPin(TEXT("Out"));
		TestTrue(TEXT("the output no longer reads the input"), Out && Out->LinkedTo.IsEmpty());
		TestEqualSensitive(TEXT("it holds the literal"), Out ? Out->DefaultValue : FString(), FString(TEXT("5")));
		TestTrue(FString::Printf(TEXT("the read shows the literal:\n%s"), *Read(Blueprint, TEXT("DslPass"))), Read(Blueprint, TEXT("DslPass")).Contains(TEXT(":`Out` 5)")));

		Write(Blueprint, First.Replace(TEXT(":`Out` In)"), TEXT(":`Out` 7)")), TEXT("DslPass"));
		TestEqualSensitive(TEXT("the second write sets its literal"), Out ? Out->DefaultValue : FString(), FString(TEXT("7")));
		if (!TestNotNull(TEXT("the editor"), GEditor))
		{
			return;
		}
		check(GEditor);
		GEditor->UndoTransaction();
		UK2Node_Tunnel* UndoneEntry = nullptr;
		UK2Node_Tunnel* UndoneExit = nullptr;
		FBuilder::TunnelsOf(*Macro, UndoneEntry, UndoneExit);
		const UEdGraphPin* Undone = UndoneExit ? UndoneExit->FindPin(TEXT("Out")) : nullptr;
		TestEqualSensitive(TEXT("undo restores the first literal"), Undone ? Undone->DefaultValue : FString(), FString(TEXT("5")));
	});

	// Flows that join at the exit read as an exit, not a return, and write back; flows giving one output different values are refused by name.
	It(TEXT("ExitFlowsShareOneOutput"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("ExitFlows"));
		FBuilder G{ Blueprint };
		UK2Node_Tunnel* Entry = nullptr;
		UK2Node_Tunnel* Exit = nullptr;
		UEdGraph* Macro = G.MacroWith(TEXT("DslAlt"), { { TEXT("execute"), ExecType() }, { TEXT("In"), IntType() } },
			{ { TEXT("then"), ExecType() }, { TEXT("Out"), IntType() } }, Entry, Exit);
		UK2Node_ExecutionSequence* Sequence = G.Spawn<UK2Node_ExecutionSequence>(*Macro);
		UK2Node_CallFunction* First = G.Print(*Macro, TEXT("first"));
		G.Wire(Entry, TEXT("execute"), Sequence);
		G.Wire(Sequence, TEXT("then_0"), First);
		G.Wire(First, TEXT("then"), Exit, TEXT("then"));
		G.Wire(Sequence, TEXT("then_1"), Exit, TEXT("then"));
		G.Wire(Entry, TEXT("In"), Exit, TEXT("Out"));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);

		const FString Read1 = Read(Blueprint, TEXT("DslAlt"));
		TestFalse(FString::Printf(TEXT("no flow reads as a return:\n%s"), *Read1), Read1.Contains(TEXT("(return")));
		TestTrue(FString::Printf(TEXT("the flows leave by an exit:\n%s"), *Read1), Read1.Contains(TEXT("(exit `then` :`Out` In)")));
		Write(Blueprint, Read1, TEXT("DslAlt"));
		TestTrue(TEXT("the first flow still leaves by the exit"), LinkedNodes(First->FindPin(TEXT("then"))) == TArray<const UEdGraphNode*>{ Exit });
		TestTrue(TEXT("and so does the second"), LinkedNodes(Sequence->FindPin(TEXT("then_1"))) == TArray<const UEdGraphNode*>{ Exit });
		TestTrue(TEXT("the output still reads the input"), LinkedNodes(Exit->FindPin(TEXT("Out"))) == TArray<const UEdGraphNode*>{ Entry });
		TestEqualSensitive(TEXT("Read, Write, Read reads the same"), Read(Blueprint, TEXT("DslAlt")), Read1);

		// Two flows giving the one output different values cannot both hold.
		const FString Params = Read1.Contains(TEXT("(params (In :type Integer))")) ? TEXT("(params (In :type Integer))") : TEXT("");
		Write(Blueprint, FString::Printf(TEXT(
			"(macro `DslAlt`\n"
			"  %s\n"
			"  (:`execute`\n"
			"    (if (`KismetMathLibrary.RandomBool`)\n"
			"      (exit `then` :`Out` 1)\n"
			"      (else\n"
			"        (exit `then` :`Out` 2)))))\n"), *Params), TEXT("DslAlt"));
		const FString Error = TakeError();
		TestTrue(FString::Printf(TEXT("the write is refused and names the output (got: %s)"), *Error), Error.Contains(TEXT("\"Out\"")));
		TestTrue(TEXT("the output still reads the input"), LinkedNodes(Exit->FindPin(TEXT("Out"))) == TArray<const UEdGraphNode*>{ Entry });
	});

	// An anchored statement written with :!delete removes its node; leaving the statement out keeps it.
	It(TEXT("DeleteAnchoredTimeline"), [this]()
	{
		for (const bool bByEdit : { false, true })
		{
			UBlueprint& Blueprint = Make(bByEdit ? TEXT("DeleteTimelineEdit") : TEXT("DeleteTimelineWrite"));
			UTimelineTemplate* Template = nullptr;
			if (!MakeTimeline(Blueprint, Template) || !TestNotNull(TEXT("the editor"), GEditor))
			{
				return;
			}
			const FString Statement = TEXT("(`Timeline|DslFade`\n    (:`Update` (`KismetSystemLibrary.PrintString` \"tick\")))");
			Write(Blueprint, FString::Printf(TEXT("(event `DslGo`\n  %s)\n"), *Statement));
			Write(Blueprint, TEXT("(event `DslGo`)\n"));
			TestNotNull(TEXT("omitting the statement keeps the timeline"), Blueprint.FindTimelineTemplateByVariableName(TEXT("DslFade")));
			TestEqual(TEXT("and its node"), NodesOf<UK2Node_Timeline>(Blueprint).Num(), 1);
			Write(Blueprint, FString::Printf(TEXT("(event `DslGo`\n  %s)\n"), *Statement));

			const FString Before = Read(Blueprint);
			TestTrue(FString::Printf(TEXT("the read before the delete shows what the timeline ran:\n%s"), *Before), Before.Contains(TEXT("\"tick\"")));
			TestEqual(TEXT("and its print node exists"), CountCallsTo(Blueprint, TEXT("PrintString")), 1);
			if (bByEdit)
			{
				TestTrue(FString::Printf(TEXT("the read shows the statement:\n%s"), *Before), Before.Contains(TEXT("(`Timeline|DslFade`")));
				Edit(Blueprint, StatementAt(Before, TEXT("(`Timeline|DslFade`")), TEXT("(`Timeline|DslFade` :!delete)"));
			}
			else
			{
				Write(Blueprint, TEXT("(event `DslGo`\n  (`Timeline|DslFade` :!delete))\n"));
			}
			TestEqualSensitive(TEXT("the delete raises no error"), TakeError(), FString());
			TestNull(TEXT("the timeline's template is removed"), Blueprint.FindTimelineTemplateByVariableName(TEXT("DslFade")));
			TestEqual(TEXT("its node is removed"), NodesOf<UK2Node_Timeline>(Blueprint).Num(), 0);
			const FString After = Read(Blueprint);
			TestFalse(FString::Printf(TEXT("the read no longer shows it:\n%s"), *After), After.Contains(TEXT("Timeline|")));
			TestFalse(TEXT("nor what it ran"), After.Contains(TEXT("\"tick\"")));
			TestEqual(TEXT("whose print node is removed"), CountCallsTo(Blueprint, TEXT("PrintString")), 0);

			GEditor->UndoTransaction();
			TestNotNull(TEXT("undo restores the template"), Blueprint.FindTimelineTemplateByVariableName(TEXT("DslFade")));
			TestEqual(TEXT("and the node"), NodesOf<UK2Node_Timeline>(Blueprint).Num(), 1);
			FKismetEditorUtilities::CompileBlueprint(&Blueprint);
			TestEqualSensitive(TEXT("and the read before the delete"), Read(Blueprint), Before);
		}
	});

	It(TEXT("DeleteAnchoredAddComponent"), [this]()
	{
		for (const bool bByEdit : { false, true })
		{
			UBlueprint& Blueprint = Make(bByEdit ? TEXT("DeleteAddCompEdit") : TEXT("DeleteAddCompWrite"));
			BlueprintDslTest::AddComponentNode(Blueprint, TEXT("Fx_gone"));
			FKismetEditorUtilities::CompileBlueprint(&Blueprint);
			Write(Blueprint, TEXT("(event `DslGo`\n  (`AddComponent|Fx_gone`))\n"));
			Write(Blueprint, TEXT("(event `DslGo`)\n"));
			TestEqual(TEXT("omitting the statement keeps the node"), NodesOf<UK2Node_AddComponent>(Blueprint).Num(), 1);
			Write(Blueprint, TEXT("(event `DslGo`\n  (`AddComponent|Fx_gone`))\n"));
			const FString Before = Read(Blueprint);
			TestTrue(FString::Printf(TEXT("the read shows the statement:\n%s"), *Before), Before.Contains(TEXT("(`AddComponent|Fx_gone`")));
			if (bByEdit)
			{
				Edit(Blueprint, StatementAt(Before, TEXT("(`AddComponent|Fx_gone`")), TEXT("(`AddComponent|Fx_gone` :!delete)"));
			}
			else
			{
				Write(Blueprint, TEXT("(event `DslGo`\n  (`AddComponent|Fx_gone` :!delete))\n"));
			}
			TestEqualSensitive(TEXT("the delete raises no error"), TakeError(), FString());
			TestEqual(TEXT("the add-component node is removed"), NodesOf<UK2Node_AddComponent>(Blueprint).Num(), 0);
			TestFalse(TEXT("the read no longer shows it"), Read(Blueprint).Contains(TEXT("AddComponent|")));
		}
	});

	It(TEXT("DeleteAnchoredCollapsedNode"), [this]()
	{
		for (const bool bByEdit : { false, true })
		{
			UBlueprint& Blueprint = Make(bByEdit ? TEXT("DeleteCollapsedEdit") : TEXT("DeleteCollapsedWrite"));
			FBuilder G{ Blueprint };
			UEdGraph& Graph = G.EventGraph();
			UK2Node_CustomEvent* Event = G.Event(Graph, TEXT("DslFoo"));
			UK2Node_Tunnel* Entry = nullptr;
			UK2Node_Tunnel* Exit = nullptr;
			UK2Node_Composite* Composite = G.Collapsed(Graph, TEXT("DslDoomed"), Entry, Exit);
			UK2Node_CallFunction* Inner = G.Print(*Composite->BoundGraph, TEXT("hi"));
			G.Wire(Event, TEXT("then"), Composite);
			G.Wire(Entry, TEXT("execute"), Inner);
			G.Wire(Inner, TEXT("then"), Exit, TEXT("then"));
			FKismetEditorUtilities::CompileBlueprint(&Blueprint);
			UEdGraph* Bound = Composite->BoundGraph;

			Write(Blueprint, TEXT("(event `DslFoo`)\n"));
			TestEqualSensitive(TEXT("the write that omits the statement raises no error"), TakeError(), FString());
			TestTrue(TEXT("omitting the statement keeps the collapsed node"), Graph.Nodes.Contains(Composite));
			Write(Blueprint, TEXT("(event `DslFoo`\n  (`Collapsed|DslDoomed`))\n"));
			const FString Before = Read(Blueprint);
			TestTrue(FString::Printf(TEXT("the read shows the statement:\n%s"), *Before), Before.Contains(TEXT("(`Collapsed|DslDoomed`)")));
			if (bByEdit)
			{
				Edit(Blueprint, TEXT("(`Collapsed|DslDoomed`)"), TEXT("(`Collapsed|DslDoomed` :!delete)"));
			}
			else
			{
				Write(Blueprint, TEXT("(event `DslFoo`\n  (`Collapsed|DslDoomed` :!delete))\n"));
			}
			TestEqualSensitive(TEXT("the delete raises no error"), TakeError(), FString());
			TestFalse(TEXT("the collapsed node is removed"), Graph.Nodes.Contains(Composite));
			TestFalse(TEXT("and its graph"), Graph.SubGraphs.Contains(Bound));
			TestFalse(TEXT("the read no longer shows either"), Read(Blueprint).Contains(TEXT("DslDoomed")));
		}
	});

	It(TEXT("AnchoredDeleteRefusals"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("AnchorDeleteRefusals"));
		FBuilder G{ Blueprint };
		UEdGraph& Graph = G.EventGraph();
		UK2Node_CustomEvent* Event = G.Event(Graph, TEXT("DslFoo"));
		UK2Node_Tunnel* Entry = nullptr;
		UK2Node_Tunnel* Exit = nullptr;
		UK2Node_Composite* Composite = G.Collapsed(Graph, TEXT("DslKept"), Entry, Exit);
		G.Wire(Event, TEXT("then"), Composite);
		G.Wire(Entry, TEXT("execute"), Exit, TEXT("then"));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);

		Write(Blueprint, TEXT("(event `DslFoo`\n  (`KismetSystemLibrary.PrintString` :!delete))\n"));
		const FString NotAnchor = TakeError();
		TestTrue(FString::Printf(TEXT("a node call cannot take :!delete, and the refusal says to leave it out (got: %s)"), *NotAnchor),
			NotAnchor.Contains(TEXT("KismetSystemLibrary.PrintString")) && NotAnchor.Contains(TEXT("leave")));

		Write(Blueprint, TEXT("(event `DslFoo`\n  (`Timeline|DslFade` :`Play` 1 :!delete))\n"));
		const FString WithArgs = TakeError();
		TestTrue(FString::Printf(TEXT("a delete takes no other arguments (got: %s)"), *WithArgs), WithArgs.Contains(TEXT(":!delete")));

		Write(Blueprint, TEXT(
			"(event `DslFoo`\n  (`Collapsed|DslKept` :!delete))\n"
			"(collapsed `DslKept`\n  (:`execute`\n    (exit `then`)))\n"));
		const FString Both = TakeError();
		TestTrue(FString::Printf(TEXT("a document cannot delete a collapsed node and write its graph (got: %s)"), *Both),
			Both.Contains(TEXT("DslKept")) && Both.Contains(TEXT("cannot both")));
		TestTrue(TEXT("the refused write keeps the collapsed node"), Graph.Nodes.Contains(Composite));

		const FGraphDslWriteResult Missing = Write(Blueprint, TEXT("(event `DslFoo`\n  (`Timeline|DslNoSuch` :!delete))\n"));
		TestEqualSensitive(TEXT("deleting a missing anchor is no error"), TakeError(), FString());
		TestTrue(FString::Printf(TEXT("it warns instead (got: %s)"), *FString::Join(Missing.Warnings, TEXT(" | "))),
			Missing.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("Timeline|DslNoSuch")); }));
	});

	// A delete statement belongs directly in an entry's body; nested in a control-flow body or a value it is refused and deletes nothing.
	It(TEXT("AnchoredDeleteOnlyInEntryBody"), [this]()
	{
		const TCHAR* const ControlFlow = TEXT("(event `DslGo`\n  (if true\n    (`Timeline|DslFade` :!delete)))\n");
		const TCHAR* const AsValue = TEXT("(event `DslGo`\n  (`KismetSystemLibrary.PrintString` :`InString` (`Timeline|DslFade` :!delete)))\n");
		for (const TCHAR* const Document : { ControlFlow, AsValue })
		{
			UBlueprint& Blueprint = Make(Document == ControlFlow ? TEXT("NestedDeleteControl") : TEXT("NestedDeleteValue"));
			UTimelineTemplate* Template = nullptr;
			if (!MakeTimeline(Blueprint, Template))
			{
				return;
			}
			Write(Blueprint, TEXT("(event `DslGo`\n  (`Timeline|DslFade`\n    (:`Update` (`KismetSystemLibrary.PrintString` \"tick\"))))\n"));
			TestEqualSensitive(TEXT("the setup writes"), TakeError(), FString());
			const FString Before = Read(Blueprint);

			Write(Blueprint, Document);
			const FString Error = TakeError();
			TestTrue(FString::Printf(TEXT("%s: refused, naming the head and saying where a delete goes (got: %s)"), Document, *Error),
				Error.Contains(TEXT("Timeline|DslFade")) && Error.Contains(TEXT("entry's body")));
			TestNotNull(FString::Printf(TEXT("%s: the timeline's template is kept"), Document), Blueprint.FindTimelineTemplateByVariableName(TEXT("DslFade")));
			TestEqual(FString::Printf(TEXT("%s: and its node"), Document), NodesOf<UK2Node_Timeline>(Blueprint).Num(), 1);
			TestEqualSensitive(FString::Printf(TEXT("%s: and the graph reads as before"), Document), Read(Blueprint), Before);
		}
	});

	// A delete names only a node in its own entry's footprint: another entry's timeline is refused, naming that entry.
	It(TEXT("AnchoredDeleteRefusesAnotherEntrysNode"), [this]()
	{
		for (const bool bScoped : { true, false })
		{
			UBlueprint& Blueprint = Make(bScoped ? TEXT("CrossDeleteScoped") : TEXT("CrossDeleteWhole"));
			UTimelineTemplate* Template = nullptr;
			if (!MakeTimeline(Blueprint, Template))
			{
				return;
			}
			Write(Blueprint, TEXT(
				"(event `DslA`\n  (`KismetSystemLibrary.PrintString` \"a\"))\n"
				"(event `DslB`\n  (`Timeline|DslFade`\n    (:`Update` (`KismetSystemLibrary.PrintString` \"tick\"))))\n"));
			TestEqualSensitive(TEXT("the setup writes"), TakeError(), FString());
			const FString Before = Read(Blueprint);
			TestTrue(FString::Printf(TEXT("the timeline reads in B:\n%s"), *Before), Before.Contains(TEXT("(event `DslB`\n  (`Timeline|DslFade`")));

			Write(Blueprint, TEXT("(event `DslA`\n  (`Timeline|DslFade` :!delete))\n"), bScoped ? EntryScope(TEXT("DslA")) : FString());
			const FString Error = TakeError();
			TestTrue(FString::Printf(TEXT("scoped %d: refused, naming the timeline and the entry it belongs to (got: %s)"), bScoped, *Error),
				Error.Contains(TEXT("Timeline|DslFade")) && Error.Contains(TEXT("DslB")));
			TestNotNull(FString::Printf(TEXT("scoped %d: the template is kept"), bScoped), Blueprint.FindTimelineTemplateByVariableName(TEXT("DslFade")));
			TestEqual(FString::Printf(TEXT("scoped %d: and the node"), bScoped), NodesOf<UK2Node_Timeline>(Blueprint).Num(), 1);
			TestEqualSensitive(FString::Printf(TEXT("scoped %d: and the graph reads as before"), bScoped), Read(Blueprint), Before);
		}
	});

	// A node no entry reaches may be deleted from any entry, and a node the writing entry shares with another is its own to delete.
	It(TEXT("AnchoredDeleteTakesADanglingOrSharedNode"), [this]()
	{
		for (const bool bScoped : { true, false })
		{
			UBlueprint& Blueprint = Make(bScoped ? TEXT("DanglingDeleteScoped") : TEXT("DanglingDeleteWhole"));
			UTimelineTemplate* Template = nullptr;
			if (!MakeTimeline(Blueprint, Template))
			{
				return;
			}
			Write(Blueprint, TEXT(
				"(event `DslA`\n  (`KismetSystemLibrary.PrintString` \"a\"))\n"
				"(event `DslB`\n  (`KismetSystemLibrary.PrintString` \"b\"))\n"));
			TestEqualSensitive(TEXT("the setup writes"), TakeError(), FString());
			Write(Blueprint, TEXT("(event `DslA`\n  (`KismetSystemLibrary.PrintString` \"a\")\n  (`Timeline|DslFade` :!delete))\n"),
				bScoped ? EntryScope(TEXT("DslA")) : FString());
			TestEqualSensitive(FString::Printf(TEXT("scoped %d: a dangling timeline deletes without an error"), bScoped), TakeError(), FString());
			TestNull(FString::Printf(TEXT("scoped %d: its template is removed"), bScoped), Blueprint.FindTimelineTemplateByVariableName(TEXT("DslFade")));
			TestEqual(FString::Printf(TEXT("scoped %d: and its node"), bScoped), NodesOf<UK2Node_Timeline>(Blueprint).Num(), 0);
		}

		UBlueprint& Blueprint = Make(TEXT("SharedDelete"));
		UTimelineTemplate* Template = nullptr;
		if (!MakeTimeline(Blueprint, Template))
		{
			return;
		}
		FBuilder G{ Blueprint };
		UEdGraph& Graph = G.EventGraph();
		UK2Node_CustomEvent* EventA = G.Event(Graph, TEXT("DslA"));
		UK2Node_CustomEvent* EventB = G.Event(Graph, TEXT("DslB"));
		const TArray<UK2Node_Timeline*> Timelines = NodesOf<UK2Node_Timeline>(Blueprint);
		if (!TestEqual(TEXT("one timeline"), Timelines.Num(), 1)
			|| !TestTrue(TEXT("A plays it"), G.Wire(EventA, TEXT("then"), Timelines[0], TEXT("Play")))
			|| !TestTrue(TEXT("B reverses it"), G.Wire(EventB, TEXT("then"), Timelines[0], TEXT("Reverse"))))
		{
			return;
		}
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		Write(Blueprint, TEXT("(event `DslA`\n  (`Timeline|DslFade` :!delete))\n"));
		TestEqualSensitive(TEXT("a timeline A shares with B deletes from A without an error"), TakeError(), FString());
		TestNull(TEXT("the shared timeline's template is removed"), Blueprint.FindTimelineTemplateByVariableName(TEXT("DslFade")));
		TestEqual(TEXT("and its node"), NodesOf<UK2Node_Timeline>(Blueprint).Num(), 0);
		TestTrue(TEXT("B is kept"), Graph.Nodes.Contains(EventB));
	});
	// :!delete on a control-flow head is refused before the statement lowers, so no node is made for it.
	It(TEXT("DeleteOnAControlFlowHeadIsRefused"), [this]()
	{
		for (const TCHAR* const Head : { TEXT("if"), TEXT("sequence") })
		{
			UBlueprint& Blueprint = Make(*FString::Printf(TEXT("ControlDelete_%s"), Head));
			Write(Blueprint, TEXT("(event `DslGo`\n  (`KismetSystemLibrary.PrintString` \"a\"))\n"));
			TestEqualSensitive(TEXT("the setup writes"), TakeError(), FString());
			const FString Before = Read(Blueprint);
			const int32 NodesBefore = FBlueprintEditorUtils::FindEventGraph(&Blueprint)->Nodes.Num();

			Write(Blueprint, FString::Printf(TEXT("(event `DslGo`\n  (%s :!delete)\n  (`KismetSystemLibrary.PrintString` \"a\"))\n"), Head));
			const FString Error = TakeError();
			TestTrue(FString::Printf(TEXT("(%s :!delete) is refused, naming the head (got: %s)"), Head, *Error),
				Error.Contains(FString::Printf(TEXT("(%s :!delete)"), Head)));
			TestEqual(FString::Printf(TEXT("%s: no node is created"), Head), FBlueprintEditorUtils::FindEventGraph(&Blueprint)->Nodes.Num(), NodesBefore);
			TestEqual(FString::Printf(TEXT("%s: no branch"), Head), NodesOf<UK2Node_IfThenElse>(Blueprint).Num(), 0);
			TestEqual(FString::Printf(TEXT("%s: no sequence"), Head), NodesOf<UK2Node_ExecutionSequence>(Blueprint).Num(), 0);
			TestEqualSensitive(FString::Printf(TEXT("%s: the graph reads as before"), Head), Read(Blueprint), Before);
		}
	});
	// A section body of a sectioned entry is the entry's body: a delete directly in it removes the node; deeper is refused.
	It(TEXT("AnchoredDeleteInASectionBody"), [this]()
	{
		// 0: beside another statement in the section; 1: the section's only statement; 2: inside an if in the section.
		for (const int32 Variant : { 0, 1, 2 })
		{
			UBlueprint& Blueprint = Make(*FString::Printf(TEXT("SectionDelete%d"), Variant));
			UTimelineTemplate* Template = nullptr;
			if (!MakeTimeline(Blueprint, Template))
			{
				return;
			}
			const FString Scope = EntryScope(TEXT("Key|F5"));
			const FString Head = TEXT("(event `Key|F5`\n  (params (Key :type \"Key Structure\"))\n  (:`Pressed`\n");
			const FString Released = TEXT("  (:`Released`\n    (`KismetSystemLibrary.PrintString` \"up\")))\n");
			Write(Blueprint, Head + TEXT("    (`Timeline|DslFade`\n      (:`Update` (`KismetSystemLibrary.PrintString` \"tick\"))))\n") + Released, Scope);
			TestEqualSensitive(TEXT("the setup writes"), TakeError(), FString());
			TestEqual(TEXT("the setup keeps the timeline"), NodesOf<UK2Node_Timeline>(Blueprint).Num(), 1);
			const FString Before = Read(Blueprint);
			TestTrue(FString::Printf(TEXT("the timeline reads in the section:\n%s"), *Before), Before.Contains(TEXT("(:`Pressed`\n    (`Timeline|DslFade`")));

			const TCHAR* const Pressed = Variant == 0 ? TEXT("    (`KismetSystemLibrary.PrintString` \"down\")\n    (`Timeline|DslFade` :!delete))\n")
				: Variant == 1 ? TEXT("    (`Timeline|DslFade` :!delete))\n")
				: TEXT("    (if true\n      (`Timeline|DslFade` :!delete)))\n");
			Write(Blueprint, Head + Pressed + Released, Scope);
			const FString Error = TakeError();
			if (Variant < 2)
			{
				TestEqualSensitive(FString::Printf(TEXT("variant %d deletes without an error"), Variant), Error, FString());
				TestNull(FString::Printf(TEXT("variant %d removes the template"), Variant), Blueprint.FindTimelineTemplateByVariableName(TEXT("DslFade")));
				TestEqual(FString::Printf(TEXT("variant %d removes the node"), Variant), NodesOf<UK2Node_Timeline>(Blueprint).Num(), 0);
				const FString After = Read(Blueprint);
				TestFalse(FString::Printf(TEXT("variant %d no longer reads the timeline:\n%s"), Variant, *After), After.Contains(TEXT("Timeline|")));
			}
			else
			{
				TestTrue(FString::Printf(TEXT("a delete inside an if in a section is refused, saying where a delete goes (got: %s)"), *Error),
					Error.Contains(TEXT("Timeline|DslFade")) && Error.Contains(TEXT("directly in an entry's body or one of its section bodies")));
				TestNotNull(TEXT("the template is kept"), Blueprint.FindTimelineTemplateByVariableName(TEXT("DslFade")));
				TestEqual(TEXT("and the node"), NodesOf<UK2Node_Timeline>(Blueprint).Num(), 1);
				TestEqualSensitive(TEXT("and the graph reads as before"), Read(Blueprint), Before);
			}
		}
	});
	// Two add-component nodes can name one template; deleting one keeps the template while the other still uses it.
	It(TEXT("DeleteOneAddComponentKeepsASharedTemplate"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("SharedTemplate"));
		BlueprintDslTest::AddComponentNode(Blueprint, TEXT("Fx_shared"));
		UEdGraph& Graph = *FBlueprintEditorUtils::FindEventGraph(&Blueprint);
		UK2Node_AddComponent* Second = NewObject<UK2Node_AddComponent>(&Graph);
		Second->FunctionReference.SetExternalMember(GET_FUNCTION_NAME_CHECKED(AActor, AddComponent), AActor::StaticClass());
		Second->TemplateType = UStaticMeshComponent::StaticClass();
		Graph.AddNode(Second, /*bFromUI*/ false, /*bSelectNewNode*/ false);
		Second->CreateNewGuid();
		Second->PostPlacedNewNode();
		Second->AllocateDefaultPins();
		Second->GetTemplateNamePinChecked()->DefaultValue = TEXT("Fx_shared");
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const TArray<UK2Node_AddComponent*> Nodes = NodesOf<UK2Node_AddComponent>(Blueprint);
		if (!TestEqual(TEXT("two nodes"), Nodes.Num(), 2)
			|| !TestTrue(TEXT("which share one template"), Nodes[0]->GetTemplateFromNode() != nullptr && Nodes[0]->GetTemplateFromNode() == Nodes[1]->GetTemplateFromNode()))
		{
			return;
		}
		UActorComponent* Template = Nodes[0]->GetTemplateFromNode();

		Write(Blueprint, TEXT("(event `DslGo`\n  (`AddComponent|Fx_shared`)\n  (`AddComponent|Fx_shared`))\n"));
		TestEqualSensitive(TEXT("the setup writes"), TakeError(), FString());
		Write(Blueprint, TEXT("(event `DslGo`\n  (`AddComponent|Fx_shared`)\n  (`AddComponent|Fx_shared` :!delete))\n"));
		TestEqualSensitive(TEXT("the delete raises no error"), TakeError(), FString());
		const TArray<UK2Node_AddComponent*> Left = NodesOf<UK2Node_AddComponent>(Blueprint);
		if (TestEqual(TEXT("one node is removed"), Left.Num(), 1))
		{
			TestTrue(TEXT("the other still finds the template"), Left[0]->GetTemplateFromNode() == Template);
		}
		TestTrue(TEXT("the Blueprint keeps the template"), Blueprint.ComponentTemplates.Contains(Template));

		Write(Blueprint, TEXT("(event `DslGo`\n  (`AddComponent|Fx_shared` :!delete))\n"));
		TestEqualSensitive(TEXT("the last delete raises no error"), TakeError(), FString());
		TestEqual(TEXT("the last node is removed"), NodesOf<UK2Node_AddComponent>(Blueprint).Num(), 0);
		TestFalse(TEXT("and with it the template"), Blueprint.ComponentTemplates.Contains(Template));
	});
	// A whole write that leaves an entry out keeps that entry's free-standing box, as it keeps the entry.
	It(TEXT("WholeWriteKeepsAnOmittedEntrysFreeBox"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("OmittedFreeBox"));
		const FString BoxedB = TEXT("(event `DslB`\n  ; Notes\n  _\n  (`KismetSystemLibrary.PrintString` \"b\"))\n");
		Write(Blueprint, TEXT("(event `DslA`\n  (`KismetSystemLibrary.PrintString` \"a\"))\n\n") + BoxedB);
		TestEqualSensitive(TEXT("the setup writes"), TakeError(), FString());
		const TArray<UEdGraphNode_Comment*> Boxes = NodesOf<UEdGraphNode_Comment>(Blueprint);
		if (!TestEqual(TEXT("one box"), Boxes.Num(), 1))
		{
			return;
		}
		const FString Before = Read(Blueprint);
		TestTrue(FString::Printf(TEXT("the box reads in B:\n%s"), *Before), Before.Contains(BoxedB));

		Write(Blueprint, TEXT("(event `DslA`\n  (`KismetSystemLibrary.PrintString` \"a2\"))\n"));
		TestEqualSensitive(TEXT("the write raises no error"), TakeError(), FString());
		const TArray<UEdGraphNode_Comment*> Kept = NodesOf<UEdGraphNode_Comment>(Blueprint);
		TestTrue(TEXT("a write that leaves B out keeps B's box"), Kept.Num() == 1 && Kept[0] == Boxes[0]);
		const FString After = Read(Blueprint);
		TestTrue(FString::Printf(TEXT("which still reads in B:\n%s"), *After), After.Contains(BoxedB));
	});
	// A free-standing box written under an entry reads back under that entry, however the write lays the graph out.
	It(TEXT("FreeBoxReadsUnderItsEntry"), [this]()
	{
		const FString TextA = TEXT("(event `DslA`\n  (`KismetSystemLibrary.PrintString` \"a\"))\n");
		const FString TextB = TEXT("(event `DslB`\n  (`KismetSystemLibrary.PrintString` \"b\"))\n");
		const FString TextC = TEXT("(event `DslC`\n  (`KismetSystemLibrary.PrintString` \"c\"))\n");
		const FString BoxedB = TEXT("(event `DslB`\n  ; Notes\n  _\n  (`KismetSystemLibrary.PrintString` \"b\"))\n");
		const auto EventNamed = [](UBlueprint& Blueprint, const TCHAR* Name) -> UK2Node_CustomEvent*
		{
			for (UK2Node_CustomEvent* Event : NodesOf<UK2Node_CustomEvent>(Blueprint))
			{
				if (Event->CustomFunctionName == FName(Name))
				{
					return Event;
				}
			}
			return nullptr;
		};
		// Writes A and B, then puts A at x=0 and B at x=2000 on one row.
		const auto Spread = [this, &TextA, &TextB, &EventNamed](UBlueprint& Blueprint)
		{
			Write(Blueprint, TextA + TEXT("\n") + TextB);
			UK2Node_CustomEvent* EventA = EventNamed(Blueprint, TEXT("DslA"));
			UK2Node_CustomEvent* EventB = EventNamed(Blueprint, TEXT("DslB"));
			if (!TestNotNull(TEXT("A exists"), EventA) || !TestNotNull(TEXT("B exists"), EventB))
			{
				return false;
			}
			EventA->NodePosX = 0;
			EventA->NodePosY = 0;
			EventB->NodePosX = 2000;
			EventB->NodePosY = 0;
			return true;
		};
		const auto ExpectUnderB = [this, &BoxedB](UBlueprint& Blueprint, const TCHAR* What)
		{
			TestEqualSensitive(FString::Printf(TEXT("%s: the write raises no error"), What), TakeError(), FString());
			TestEqual(FString::Printf(TEXT("%s: one box"), What), NodesOf<UEdGraphNode_Comment>(Blueprint).Num(), 1);
			const FString Text = Read(Blueprint);
			TestTrue(FString::Printf(TEXT("%s: the box reads under B:\n%s"), What, *Text), Text.Contains(BoxedB));
		};

		// A scoped write of B.
		{
			UBlueprint& Blueprint = Make(TEXT("FreeBoxOwnerScoped"));
			if (Spread(Blueprint))
			{
				Write(Blueprint, BoxedB, EntryScope(TEXT("DslB")));
				ExpectUnderB(Blueprint, TEXT("scoped"));
			}
		}
		// A whole write that creates the box, then another that restates it and lays the graph out again.
		{
			UBlueprint& Blueprint = Make(TEXT("FreeBoxOwnerWhole"));
			if (Spread(Blueprint))
			{
				Write(Blueprint, TextA + TEXT("\n") + BoxedB);
				ExpectUnderB(Blueprint, TEXT("whole"));
				Write(Blueprint, TextA + TEXT("\n") + BoxedB);
				ExpectUnderB(Blueprint, TEXT("whole again"));
			}
		}
		// A scoped write that creates the box, then a whole write that lays the graph out again and reuses it.
		{
			UBlueprint& Blueprint = Make(TEXT("FreeBoxOwnerRelayout"));
			if (Spread(Blueprint))
			{
				Write(Blueprint, BoxedB, EntryScope(TEXT("DslB")));
				ExpectUnderB(Blueprint, TEXT("before the layout"));
				const TArray<UEdGraphNode_Comment*> Boxes = NodesOf<UEdGraphNode_Comment>(Blueprint);
				Write(Blueprint, TextA + TEXT("\n") + BoxedB);
				ExpectUnderB(Blueprint, TEXT("after the layout"));
				const TArray<UEdGraphNode_Comment*> Kept = NodesOf<UEdGraphNode_Comment>(Blueprint);
				TestTrue(TEXT("the layout reuses the box"), Boxes.Num() == 1 && Kept.Num() == 1 && Kept[0] == Boxes[0]);
			}
		}
		// Three entries, the box under the middle one.
		{
			UBlueprint& Blueprint = Make(TEXT("FreeBoxOwnerThree"));
			Write(Blueprint, TextA + TEXT("\n") + BoxedB + TEXT("\n") + TextC);
			ExpectUnderB(Blueprint, TEXT("three entries"));
			Write(Blueprint, TextA + TEXT("\n") + BoxedB + TEXT("\n") + TextC);
			ExpectUnderB(Blueprint, TEXT("three entries again"));
		}
	});

	// A graph crowded enough that none of the first 96 slots beside B can hold B's box: A sits left of B, so the columns past
	// the first read under A, and a bare event stands in each slot of the first column. The new box still goes under B.
	It(TEXT("FreeBoxInACrowdedGraphReadsUnderItsEntry"), [this]()
	{
		using namespace UE::GraphDsl::BlueprintDsl;
		UBlueprint& Blueprint = Make(TEXT("FreeBoxCrowded"));
		FBuilder G{ Blueprint };
		UEdGraph& Graph = G.EventGraph();
		const auto Place = [](UEdGraphNode* Node, int32 X, int32 Y)
		{
			Node->NodePosX = X;
			Node->NodePosY = Y;
		};
		UK2Node_CustomEvent* EventA = G.Event(Graph, TEXT("DslA"));
		UK2Node_CallFunction* PrintA = G.Print(Graph, TEXT("a"));
		UK2Node_CustomEvent* EventB = G.Event(Graph, TEXT("DslB"));
		UK2Node_CallFunction* PrintB = G.Print(Graph, TEXT("b"));
		if (!TestTrue(TEXT("A is wired"), G.Wire(EventA, TEXT("then"), PrintA))
			|| !TestTrue(TEXT("B is wired"), G.Wire(EventB, TEXT("then"), PrintB)))
		{
			return;
		}
		constexpr int32 StepX = FreeCommentBoxWidth + FreeCommentBoxGap;
		constexpr int32 StepY = FreeCommentBoxHeight + FreeCommentBoxGap;
		const FIntPoint BAt(1000, 0);
		Place(EventA, 0, 0);
		Place(PrintA, 300, 0);
		Place(EventB, BAt.X, BAt.Y);
		Place(PrintB, BAt.X + 300, BAt.Y);
		// A's own free-standing box, left of A.
		UEdGraphNode_Comment* BoxA = NewObject<UEdGraphNode_Comment>(&Graph);
		Graph.AddNode(BoxA, /*bFromUI*/ false, /*bSelectNewNode*/ false);
		BoxA->CreateNewGuid();
		BoxA->NodeComment = TEXT("A notes");
		BoxA->NodeWidth = FreeCommentBoxWidth;
		BoxA->NodeHeight = FreeCommentBoxHeight;
		Place(BoxA, -StepX, 0);
		// A bare event in each of the eight slots of the first column, the only one nearer to B than to A.
		constexpr int32 SlotRows = 8;
		for (int32 Row = 0; Row < SlotRows; ++Row)
		{
			UK2Node_CustomEvent* Crowd = G.Event(Graph, *FString::Printf(TEXT("DslCrowd%d"), Row));
			Place(Crowd, BAt.X - StepX + 50, BAt.Y - Row * StepY + 20);
		}

		const FString BoxedB = TEXT("(event `DslB`\n  ; Notes\n  _\n  (`KismetSystemLibrary.PrintString` \"b\"))\n");
		Write(Blueprint, BoxedB, EntryScope(TEXT("DslB")));
		TestEqualSensitive(TEXT("the write raises no error"), TakeError(), FString());
		TestTrue(TEXT("B stays where the crowd blocks its first slots"), EventB->NodePosX == BAt.X && EventB->NodePosY == BAt.Y);
		const FString Text = Read(Blueprint);
		TestTrue(FString::Printf(TEXT("the box reads under B:\n%s"), *Text), Text.Contains(BoxedB));
		const TArray<UEdGraphNode_Comment*> Boxes = NodesOf<UEdGraphNode_Comment>(Blueprint);
		UEdGraphNode_Comment* const* Written = Boxes.FindByPredicate([](const UEdGraphNode_Comment* Box) { return Box->NodeComment == TEXT("Notes"); });
		if (!TestTrue(TEXT("the write made B's box and kept A's"), Boxes.Num() == 2 && Written != nullptr) || !Written)
		{
			return;
		}
		const auto RectOf = [](const UEdGraphNode* Box)
		{
			return FIntRect(Box->NodePosX, Box->NodePosY, Box->NodePosX + Box->NodeWidth, Box->NodePosY + Box->NodeHeight);
		};
		for (const UEdGraphNode_Comment* Other : Boxes)
		{
			TestTrue(FString::Printf(TEXT("B's box overlaps no other box (%s)"), *Other->NodeComment),
				Other == *Written || !RectOf(*Written).Intersect(RectOf(Other)));
		}
	});

	// A box beside an editor-placed ghost event belongs to the visible entry, so a scoped write of that entry reuses it.
	It(TEXT("FreeBoxNextToAGhostEventIsReused"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("FreeBoxGhost"));
		const FString Boxed = TEXT("(event `DslGo`\n  ; Notes\n  _\n  (`KismetSystemLibrary.PrintString` \"a\"))\n");
		Write(Blueprint, Boxed, EntryScope(TEXT("DslGo")));
		TestEqualSensitive(TEXT("the setup writes"), TakeError(), FString());
		const TArray<UEdGraphNode_Comment*> Boxes = NodesOf<UEdGraphNode_Comment>(Blueprint);
		if (!TestEqual(TEXT("one box"), Boxes.Num(), 1))
		{
			return;
		}
		// A ghost event just left of the box, nearer to it than the entry is.
		FBuilder G{ Blueprint };
		UK2Node_CustomEvent* Ghost = G.Event(G.EventGraph(), TEXT("DslGhost"));
		Ghost->MakeAutomaticallyPlacedGhostNode();
		Ghost->NodePosX = Boxes[0]->NodePosX - 10;
		Ghost->NodePosY = Boxes[0]->NodePosY + Boxes[0]->NodeHeight / 2;
		const FString Before = Read(Blueprint, EntryScope(TEXT("DslGo")));
		TestTrue(FString::Printf(TEXT("the read prints the box under the visible entry:\n%s"), *Before), Before.Contains(Boxed));

		Write(Blueprint, Boxed, EntryScope(TEXT("DslGo")));
		TestEqualSensitive(TEXT("the scoped write raises no error"), TakeError(), FString());
		const TArray<UEdGraphNode_Comment*> Kept = NodesOf<UEdGraphNode_Comment>(Blueprint);
		TestTrue(FString::Printf(TEXT("the write reuses the box instead of adding one (%d boxes)"), Kept.Num()), Kept.Num() == 1 && Kept[0] == Boxes[0]);
		TestTrue(TEXT("which still reads under the entry"), Read(Blueprint, EntryScope(TEXT("DslGo"))).Contains(Boxed));
	});
	// Deleting a collapsed node would remove a collapsed graph nested in it that the same document writes; the delete is refused.
	It(TEXT("CollapsedDeleteRefusesAWrittenNestedGraph"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("NestedCollapsedDelete"));
		FBuilder G{ Blueprint };
		UEdGraph& Graph = G.EventGraph();
		UK2Node_CustomEvent* Event = G.Event(Graph, TEXT("DslFoo"));
		UK2Node_Tunnel* OuterEntry = nullptr;
		UK2Node_Tunnel* OuterExit = nullptr;
		UK2Node_Composite* Outer = G.Collapsed(Graph, TEXT("DslOuter"), OuterEntry, OuterExit);
		UK2Node_Tunnel* InnerEntry = nullptr;
		UK2Node_Tunnel* InnerExit = nullptr;
		UK2Node_Composite* Inner = G.Collapsed(*Outer->BoundGraph, TEXT("DslInner"), InnerEntry, InnerExit);
		G.Wire(Event, TEXT("then"), Outer);
		G.Wire(OuterEntry, TEXT("execute"), Inner);
		G.Wire(Inner, TEXT("then"), OuterExit, TEXT("then"));
		G.Wire(InnerEntry, TEXT("execute"), InnerExit, TEXT("then"));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		UEdGraph* InnerGraph = Inner->BoundGraph;
		const FString Before = Read(Blueprint);
		TestTrue(FString::Printf(TEXT("the nested graph reads:\n%s"), *Before), Before.Contains(TEXT("(collapsed `DslInner`")));

		Write(Blueprint, TEXT(
			"(event `DslFoo`\n  (`Collapsed|DslOuter` :!delete))\n"
			"(collapsed `DslInner`\n  (:`execute`\n    (`KismetSystemLibrary.PrintString` \"inner\")\n    (exit `then`)))\n"));
		const FString Error = TakeError();
		TestTrue(FString::Printf(TEXT("refused, naming the written nested graph (got: %s)"), *Error),
			Error.Contains(TEXT("DslOuter")) && Error.Contains(TEXT("DslInner")));
		TestTrue(TEXT("the collapsed node is kept"), Graph.Nodes.Contains(Outer));
		TestTrue(TEXT("and the nested graph"), Outer->BoundGraph && Outer->BoundGraph->SubGraphs.Contains(InnerGraph));
		TestEqualSensitive(TEXT("and the Blueprint reads as before"), Read(Blueprint), Before);
	});

	It(TEXT("AnchoredDeleteIsDocumented"), [this]()
	{
		const FString& Docs = UE::GraphDsl::BlueprintDsl::UsageDocs();
		TestTrue(TEXT("the anchor docs spell the delete"), Docs.Contains(TEXT("``(`Timeline|Name` :!delete)``")));
		TestTrue(TEXT("and say a delete takes the timeline's template"), Docs.Contains(TEXT("Deleting a timeline also removes its template")));
	});

	// G-7 (UE-412061), the :!delete half: an entry tombstone through Edit and through Write removes the entry with its nodes and box, and keeps the others.
	It(TEXT("EntryTombstoneRemovesEntryAndKeepsSiblings"), [this]()
	{
		const FString Doomed = TEXT(
			"(event `DslA`\n"
			"  ; Doomed box\n"
			"  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_IntToString` (+ 1 2))))\n");
		const FString Kept = TEXT(
			"(event `DslB`\n"
			"  (`KismetSystemLibrary.PrintString` \"b\"))\n");
		for (const int32 Variant : { 0, 1, 2, 3 })
		{
			// 0: Edit swaps the entry for its tombstone; 1: Write of the kept entry and the tombstone; 2: the same with an empty body first; 3: a tombstone alone.
			UBlueprint& Blueprint = Make(*FString::Printf(TEXT("Tombstone%d"), Variant));
			if (!TestNotNull(TEXT("the editor"), GEditor))
			{
				return;
			}
			Write(Blueprint, Doomed + TEXT("\n") + Kept);
			if (Variant == 2)
			{
				// The body keeps no statement, only its box, so the tombstone still has a box to remove.
				Write(Blueprint, TEXT("(event `DslA`\n  ; Doomed box\n  _)\n") + Kept);
			}
			TestEqualSensitive(FString::Printf(TEXT("variant %d: the setup writes"), Variant), TakeError(), FString());
			TestEqual(FString::Printf(TEXT("variant %d: the doomed entry's box exists before the tombstone"), Variant), NodesOf<UEdGraphNode_Comment>(Blueprint).Num(), 1);
			TArray<UK2Node_CallFunction*> Calls = NodesOf<UK2Node_CallFunction>(Blueprint);
			UK2Node_CallFunction* const* KeptPrint = Calls.FindByPredicate([](const UK2Node_CallFunction* Call)
			{
				const UEdGraphPin* In = Call->FindPin(TEXT("InString"), EGPD_Input);
				return In && In->DefaultValue == TEXT("b");
			});
			if (!TestNotNull(TEXT("the kept entry's print exists"), KeptPrint))
			{
				return;
			}
			UK2Node_CallFunction* const Print = *KeptPrint;
			const FString Before = Read(Blueprint);
			const FString KeptRead = Before.Mid(Before.Find(TEXT("(event `DslB`")));
			FGraphDslWriteResult Result;
			if (Variant == 0)
			{
				const int32 Start = Before.Find(TEXT("(event `DslA`"));
				const int32 End = Before.Find(TEXT("(event `DslB`"));
				Result = Edit(Blueprint, Before.Mid(Start, End - Start).TrimEnd(), TEXT("(event `DslA` :!delete)"));
			}
			else if (Variant == 3)
			{
				Result = Write(Blueprint, TEXT("(event `DslA` :!delete)\n"));
			}
			else
			{
				Result = Write(Blueprint, KeptRead + TEXT("\n(event `DslA` :!delete)\n"));
			}
			const FString Error = TakeError();
			TestEqualSensitive(FString::Printf(TEXT("variant %d deletes without an error"), Variant), Error, FString());
			TestTrue(FString::Printf(TEXT("variant %d keeps the other entry's node"), Variant), FBlueprintEditorUtils::FindEventGraph(&Blueprint)->Nodes.Contains(Print));
			TestEqual(FString::Printf(TEXT("variant %d leaves only the kept print"), Variant), NodesOf<UK2Node_CallFunction>(Blueprint).Num(), 1);
			TestEqual(FString::Printf(TEXT("variant %d removes the deleted entry's box"), Variant), NodesOf<UEdGraphNode_Comment>(Blueprint).Num(), 0);
			TestEqual(FString::Printf(TEXT("variant %d leaves one custom event"), Variant), NodesOf<UK2Node_CustomEvent>(Blueprint).Num(), 1);
			TestEqualSensitive(FString::Printf(TEXT("variant %d reads only the kept entry"), Variant), Read(Blueprint), KeptRead);

			GEditor->UndoTransaction();
			FKismetEditorUtilities::CompileBlueprint(&Blueprint);
			TestEqualSensitive(FString::Printf(TEXT("variant %d undoes to the read before"), Variant), Read(Blueprint), Before);
		}
	});

	// A comment header over the empty statement _ is a free-standing box: it wraps no node, reads back, and goes when a write leaves it out.
	It(TEXT("FreeStandingCommentBox"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("FreeBox"));
		const FString Print = TEXT("  (`KismetSystemLibrary.PrintString` \"a\"))\n");
		const FString Boxed = TEXT(
			"(event `DslGo`\n"
			"  ;[1 0 0] Notes\n"
			"  _\n"
			"  (`KismetSystemLibrary.PrintString` \"a\"))\n");
		const FString Other = TEXT("(event `DslOther`\n  (`KismetSystemLibrary.PrintString` \"o\"))\n");
		Write(Blueprint, Boxed + TEXT("\n") + Other);
		TArray<UEdGraphNode_Comment*> Boxes = NodesOf<UEdGraphNode_Comment>(Blueprint);
		if (!TestEqual(TEXT("the write creates one box"), Boxes.Num(), 1))
		{
			return;
		}
		TestEqualSensitive(TEXT("with the label"), Boxes[0]->NodeComment, FString(TEXT("Notes")));
		TestEqual(TEXT("and the color"), Boxes[0]->CommentColor, FLinearColor(1.f, 0.f, 0.f));
		TestEqual(TEXT("wrapping no node"), Boxes[0]->GetNodesUnderComment().Num(), 0);
		const UEdGraphNode* Printed = nullptr;
		for (const UK2Node_CallFunction* Call : NodesOf<UK2Node_CallFunction>(Blueprint))
		{
			Printed = Call;
		}
		TestTrue(TEXT("and not over the print"), Printed && !(Printed->NodePosX >= Boxes[0]->NodePosX && Printed->NodePosX <= Boxes[0]->NodePosX + Boxes[0]->NodeWidth
			&& Printed->NodePosY >= Boxes[0]->NodePosY && Printed->NodePosY <= Boxes[0]->NodePosY + Boxes[0]->NodeHeight));
		const FIntPoint BoxPosition(Boxes[0]->NodePosX, Boxes[0]->NodePosY);
		const FString First = Read(Blueprint);
		TestTrue(FString::Printf(TEXT("the read prints the box over _ in its entry:\n%s"), *First), First.Contains(Boxed));
		ExpectRoundTrip(Blueprint, First);
		const TArray<UEdGraphNode_Comment*> Kept = NodesOf<UEdGraphNode_Comment>(Blueprint);
		TestTrue(TEXT("the round trip keeps the same box where it was"), Kept.Num() == 1 && Kept[0] == Boxes[0]
			&& Kept[0]->NodePosX == BoxPosition.X && Kept[0]->NodePosY == BoxPosition.Y);

		// A write of another entry, whole or scoped, keeps it.
		Write(Blueprint, TEXT("(event `DslOther`\n  (`KismetSystemLibrary.PrintString` \"o2\"))\n"), EntryScope(TEXT("DslOther")));
		TestEqualSensitive(TEXT("the scoped write raises no error"), TakeError(), FString());
		TestEqual(TEXT("a scoped write of another entry keeps the box"), NodesOf<UEdGraphNode_Comment>(Blueprint).Num(), 1);
		TestTrue(TEXT("which still reads in its entry"), Read(Blueprint).Contains(Boxed));

		// Leaving it out of a write removes it.
		Write(Blueprint, TEXT("(event `DslGo`\n") + Print + TEXT("\n") + Other);
		TestEqual(TEXT("a write that omits the box removes it"), NodesOf<UEdGraphNode_Comment>(Blueprint).Num(), 0);
		TestEqual(TEXT("and keeps the print"), NodesOf<UK2Node_CallFunction>(Blueprint).Num(), 2);

		// An edit adds two, which read back in order, and an edit removes one.
		Edit(Blueprint, TEXT("(event `DslGo`"), TEXT("(event `DslGo`\n  ; One\n  _\n  ; Two\n  _"));
		TestEqualSensitive(TEXT("the edit raises no error"), TakeError(), FString());
		TestEqual(TEXT("an edit adds both boxes"), NodesOf<UEdGraphNode_Comment>(Blueprint).Num(), 2);
		const FString Two = Read(Blueprint);
		TestTrue(FString::Printf(TEXT("both read back in order:\n%s"), *Two), Two.Contains(TEXT("(event `DslGo`\n  ; One\n  _\n  ; Two\n  _\n")));
		Edit(Blueprint, TEXT("\n  ; One\n  _"), TEXT(""));
		TestEqualSensitive(TEXT("the removing edit raises no error"), TakeError(), FString());
		const TArray<UEdGraphNode_Comment*> Left = NodesOf<UEdGraphNode_Comment>(Blueprint);
		TestTrue(TEXT("an edit removes the one it drops"), Left.Num() == 1 && Left[0]->NodeComment == TEXT("Two"));
		if (TestNotNull(TEXT("the editor"), GEditor))
		{
			GEditor->UndoTransaction();
			TestEqual(TEXT("undo restores it"), NodesOf<UEdGraphNode_Comment>(Blueprint).Num(), 2);
		}
	});

	// A free-standing box with a large title keeps the title room SetCommentFontSize gives it when the write places it beside its entry.
	It(TEXT("FreeStandingCommentBoxKeepsTitleClearance"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("FreeBoxTitle"));
		Write(Blueprint, TEXT(
			"(event `DslGo`\n"
			"  ; [1 1 1 1 48] Big\n"
			"  _\n"
			"  (`KismetSystemLibrary.PrintString` \"a\"))\n"));
		TestEqualSensitive(TEXT("the write raises no error"), TakeError(), FString());
		const TArray<UEdGraphNode_Comment*> Boxes = NodesOf<UEdGraphNode_Comment>(Blueprint);
		const TArray<UK2Node_CustomEvent*> Events = NodesOf<UK2Node_CustomEvent>(Blueprint);
		if (!TestEqual(TEXT("one box"), Boxes.Num(), 1) || !TestEqual(TEXT("one event"), Events.Num(), 1))
		{
			return;
		}
		const int32 Extension = (48 - GetDefault<UEdGraphNode_Comment>()->GetFontSize()) * 2;
		TestEqual(TEXT("the box keeps its 48pt title"), Boxes[0]->GetFontSize(), 48);
		TestEqual(TEXT("it is taller by the title room"), Boxes[0]->NodeHeight, UE::GraphDsl::BlueprintDsl::FreeCommentBoxHeight + Extension);
		TestEqual(TEXT("which sits above the entry's level"), Boxes[0]->NodePosY, Events[0]->NodePosY - Extension);
		ExpectRoundTrip(Blueprint, Read(Blueprint));
		const TArray<UEdGraphNode_Comment*> Kept = NodesOf<UEdGraphNode_Comment>(Blueprint);
		TestTrue(TEXT("a restating write keeps the box and its size"), Kept.Num() == 1 && Kept[0] == Boxes[0]
			&& Kept[0]->NodeHeight == UE::GraphDsl::BlueprintDsl::FreeCommentBoxHeight + Extension);
	});

	It(TEXT("FreeStandingCommentBoxIsDocumented"), [this]()
	{
		TestTrue(TEXT("the comment docs spell the form"), UE::GraphDsl::BlueprintDsl::UsageDocs().Contains(TEXT("A header over `_` alone is a free-standing box")));
	});
}

}

#endif // WITH_DEV_AUTOMATION_TESTS
