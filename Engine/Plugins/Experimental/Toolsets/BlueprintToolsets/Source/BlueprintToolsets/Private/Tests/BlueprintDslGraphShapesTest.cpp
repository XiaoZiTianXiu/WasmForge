// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslTestFixture.h"
#include "BlueprintDslShared.h"

#include "BlueprintEditorLibrary.h"
#include "EdGraphNode_Comment.h"
#include "InputCoreTypes.h"
#include "K2Node_BreakStruct.h"
#include "K2Node_Composite.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_InputKey.h"
#include "K2Node_Knot.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_MakeStruct.h"
#include "K2Node_MathExpression.h"
#include "K2Node_Select.h"
#include "K2Node_Self.h"
#include "K2Node_SwitchInteger.h"
#include "K2Node_Tunnel.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetSystemLibrary.h"

namespace BlueprintDslTest
{
	/** Builds K2 graphs the way the editor leaves them: reroute knots, collapsed graphs, hidden
	 *  struct members, split pins, hand-wired cycles. No document can write these, so the read is
	 *  checked on its own. */
	struct FGraphBuilder
	{
		FAutomationTestBase& Test;
		UBlueprint& Blueprint;
		UEdGraph* Graph;
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();

		FGraphBuilder(FAutomationTestBase& InTest, UBlueprint& InBlueprint)
			: Test(InTest)
			, Blueprint(InBlueprint)
			, Graph(FBlueprintEditorUtils::FindEventGraph(&InBlueprint))
		{
			ClearEventGraphs(Blueprint);
		}

		template <typename TNode>
		TNode* Spawn(UEdGraph* InGraph = nullptr)
		{
			UEdGraph* Target = InGraph ? InGraph : Graph;
			TNode* Node = NewObject<TNode>(Target);
			Target->AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			Node->CreateNewGuid();
			Node->PostPlacedNewNode();
			Node->AllocateDefaultPins();
			return Node;
		}

		UK2Node_CustomEvent* Event(const TCHAR* Name, int32 Y = 0, UEdGraph* InGraph = nullptr)
		{
			UK2Node_CustomEvent* Node = Spawn<UK2Node_CustomEvent>(InGraph);
			Node->CustomFunctionName = FName(Name);
			Node->NodePosY = Y;
			Node->ReconstructNode();
			return Node;
		}

		UK2Node_CallFunction* Call(UClass* Owner, const TCHAR* Function, UEdGraph* InGraph = nullptr)
		{
			UEdGraph* Target = InGraph ? InGraph : Graph;
			UK2Node_CallFunction* Node = NewObject<UK2Node_CallFunction>(Target);
			Node->FunctionReference.SetExternalMember(FName(Function), Owner);
			Target->AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			Node->CreateNewGuid();
			Node->PostPlacedNewNode();
			Node->AllocateDefaultPins();
			Test.TestNotNull(FString::Printf(TEXT("%s is a reflected function"), Function), Node->GetTargetFunction());
			return Node;
		}

		// A call to one of the Blueprint's own functions, resolved through self like the editor's.
		UK2Node_CallFunction* OwnCall(const TCHAR* Function, UEdGraph* InGraph = nullptr)
		{
			UEdGraph* Target = InGraph ? InGraph : Graph;
			UK2Node_CallFunction* Node = NewObject<UK2Node_CallFunction>(Target);
			Node->FunctionReference.SetSelfMember(FName(Function));
			Target->AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			Node->CreateNewGuid();
			Node->PostPlacedNewNode();
			Node->AllocateDefaultPins();
			Test.TestNotNull(FString::Printf(TEXT("%s is an own function"), Function), Node->GetTargetFunction());
			return Node;
		}

		UK2Node_CallFunction* Print(const TCHAR* Text = TEXT(""))
		{
			UK2Node_CallFunction* Node = Call(UKismetSystemLibrary::StaticClass(), TEXT("PrintString"));
			Set(Node, TEXT("InString"), Text);
			return Node;
		}

		UK2Node_IfThenElse* Branch(const TCHAR* Condition = TEXT("true"))
		{
			UK2Node_IfThenElse* Node = Spawn<UK2Node_IfThenElse>();
			Set(Node, TEXT("Condition"), Condition);
			return Node;
		}

		UK2Node_MacroInstance* Macro(const TCHAR* Name)
		{
			UBlueprint* Library = LoadObject<UBlueprint>(nullptr, TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
			UEdGraph* MacroGraph = nullptr;
			for (UEdGraph* Candidate : Library ? Library->MacroGraphs : TArray<TObjectPtr<UEdGraph>>())
			{
				if (Candidate && Candidate->GetFName() == FName(Name))
				{
					MacroGraph = Candidate;
				}
			}
			return Macro(MacroGraph);
		}

		/** A collapsed graph with the given exec/data tunnel pins. Its entry and exit tunnels come
		 *  back so the caller can wire the inner statements. */
		UK2Node_Composite* Composite(const TCHAR* Title, const TArray<FPin>& Inputs, const TArray<FPin>& Outputs,
			UK2Node_Tunnel*& OutEntry, UK2Node_Tunnel*& OutExit)
		{
			UK2Node_Composite* Node = Spawn<UK2Node_Composite>();
			FBlueprintEditorUtils::RenameGraph(Node->BoundGraph, Title);
			OutEntry = Node->GetEntryNode();
			OutExit = Node->GetExitNode();
			for (const FPin& Pin : Inputs)
			{
				OutEntry->CreateUserDefinedPin(Pin.Name, Pin.Type, EGPD_Output);
			}
			for (const FPin& Pin : Outputs)
			{
				OutExit->CreateUserDefinedPin(Pin.Name, Pin.Type, EGPD_Input);
			}
			Node->ReconstructNode();
			return Node;
		}

		/** A macro of this Blueprint with the given tunnel pins. Its entry and exit tunnels come
		 *  back so the caller can wire the inner nodes. */
		UEdGraph* MacroGraph(const TCHAR* Name, const TArray<FPin>& Inputs, const TArray<FPin>& Outputs,
			UK2Node_Tunnel*& OutEntry, UK2Node_Tunnel*& OutExit)
		{
			UEdGraph* Macro = FBlueprintEditorUtils::CreateNewGraph(&Blueprint, FName(Name), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddMacroGraph(&Blueprint, Macro, /*bIsUserCreated*/ false, nullptr);
			OutEntry = nullptr;
			OutExit = nullptr;
			for (UEdGraphNode* Node : Macro->Nodes)
			{
				if (UK2Node_Tunnel* Tunnel = Cast<UK2Node_Tunnel>(Node))
				{
					(Tunnel->bCanHaveOutputs ? OutEntry : OutExit) = Tunnel;
				}
			}
			for (const FPin& Pin : Inputs)
			{
				OutEntry->CreateUserDefinedPin(Pin.Name, Pin.Type, EGPD_Output);
			}
			for (const FPin& Pin : Outputs)
			{
				OutExit->CreateUserDefinedPin(Pin.Name, Pin.Type, EGPD_Input);
			}
			return Macro;
		}

		UK2Node_MacroInstance* Macro(UEdGraph* MacroGraph)
		{
			UK2Node_MacroInstance* Node = NewObject<UK2Node_MacroInstance>(Graph);
			Node->SetMacroGraph(MacroGraph);
			Graph->AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			Node->CreateNewGuid();
			Node->PostPlacedNewNode();
			Node->AllocateDefaultPins();
			return Node;
		}

		/** DslMerge, a macro of this Blueprint that picks between two wildcard inputs A and B by a
		 *  bool Pick and returns the choice as a wildcard Out, all through one inner Select. With
		 *  bExec it also passes execution straight through, so a call to it is a statement. */
		UEdGraph* PickMacro(bool bExec = false)
		{
			UK2Node_Tunnel* Entry = nullptr;
			UK2Node_Tunnel* Exit = nullptr;
			TArray<FPin> Inputs = { { TEXT("Pick"), PinType(UEdGraphSchema_K2::PC_Boolean) }, { TEXT("A"), PinType(UEdGraphSchema_K2::PC_Wildcard) }, { TEXT("B"), PinType(UEdGraphSchema_K2::PC_Wildcard) } };
			TArray<FPin> Outputs = { { TEXT("Out"), PinType(UEdGraphSchema_K2::PC_Wildcard) } };
			if (bExec)
			{
				Inputs.Insert({ TEXT("execute"), PinType(UEdGraphSchema_K2::PC_Exec) }, 0);
				Outputs.Insert({ TEXT("then"), PinType(UEdGraphSchema_K2::PC_Exec) }, 0);
			}
			UEdGraph* Merge = MacroGraph(TEXT("DslMerge"), Inputs, Outputs, Entry, Exit);
			if (bExec)
			{
				Exec(Entry, TEXT("execute"), Exit, TEXT("then"));
			}
			UK2Node_Select* Inner = Spawn<UK2Node_Select>(Merge);
			Data(Entry, TEXT("Pick"), Inner, TEXT("Index"));
			Data(Entry, TEXT("A"), Inner, TEXT("Option 0"));
			Data(Entry, TEXT("B"), Inner, TEXT("Option 1"));
			Data(Inner, TEXT("ReturnValue"), Exit, TEXT("Out"));
			return Merge;
		}

		UK2Node_Knot* Knot()
		{
			return Spawn<UK2Node_Knot>();
		}

		// A knot has one pin per direction, whatever the caller names it.
		UEdGraphPin* Pin(UEdGraphNode* Node, const TCHAR* Name, EEdGraphPinDirection Direction)
		{
			if (UK2Node_Knot* AsKnot = Cast<UK2Node_Knot>(Node))
			{
				return Direction == EGPD_Input ? AsKnot->GetInputPin() : AsKnot->GetOutputPin();
			}
			return Node ? Node->FindPin(FName(Name), Direction) : nullptr;
		}

		void Exec(UEdGraphNode* From, const TCHAR* Out, UEdGraphNode* To, const TCHAR* In = TEXT("execute"))
		{
			Data(From, Out, To, In);
		}

		// Wires go through the schema so wildcard pins, knots included, take the connected type.
		void Data(UEdGraphNode* From, const TCHAR* Out, UEdGraphNode* To, const TCHAR* In)
		{
			UEdGraphPin* A = Pin(From, Out, EGPD_Output);
			UEdGraphPin* B = Pin(To, In, EGPD_Input);
			if (A && B && !Schema->TryCreateConnection(A, B))
			{
				A->MakeLinkTo(B);
			}
			Test.TestTrue(FString::Printf(TEXT("wire %s -> %s"), Out, In), A && B && A->LinkedTo.Contains(B));
		}

		void Set(UEdGraphNode* Node, const TCHAR* Name, const TCHAR* Value)
		{
			if (UEdGraphPin* P = Pin(Node, Name, EGPD_Input))
			{
				Schema->TrySetDefaultValue(*P, Value);
			}
		}

		UEdGraphPin* Split(UEdGraphNode* Node, const TCHAR* Name, EEdGraphPinDirection Direction)
		{
			UEdGraphPin* P = Pin(Node, Name, Direction);
			if (P)
			{
				Schema->SplitPin(P, /*bNotify*/ false);
			}
			return P;
		}

		UEdGraphNode_Comment* Box(const TCHAR* Text, FIntPoint Position, FIntPoint Size, const TArray<UEdGraphNode*>& Members)
		{
			UEdGraphNode_Comment* Node = Spawn<UEdGraphNode_Comment>();
			Node->NodeComment = Text;
			Node->NodePosX = Position.X;
			Node->NodePosY = Position.Y;
			Node->NodeWidth = Size.X;
			Node->NodeHeight = Size.Y;
			for (UEdGraphNode* Member : Members)
			{
				Node->AddNodeUnderComment(Member);
			}
			return Node;
		}
	};
}

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslGraphShapesTestScope
{

using namespace BlueprintDslTest;
using namespace UE::GraphDsl;

// Read coverage for editor-built graph shapes that the DSL cannot construct.
BEGIN_DEFINE_SPEC(FBlueprintDslGraphShapesSpec, "GraphDsl.Blueprint.GraphShapes", BlueprintDslTest::SpecFlags)
	FBlueprintFixtures Fixtures;
	TUniquePtr<TestKit::TGraphDslAssetFixture<UBlueprint>> Asset;

	UBlueprint& Fixture()
	{
		Asset = MakeUnique<TestKit::TGraphDslAssetFixture<UBlueprint>>(TEXT("/Temp/GraphDslShapes"), TEXT("ShapesBP"),
			[this](UPackage* Package, const TCHAR* AssetName) { return Fixtures.Make(Package, AssetName); });
		return *Asset->Asset;
	}

	FString ReadOk(const FString& Scope = GraphScope())
	{
		const TValueOrError<FGraphDslResult, FGraphDslError> Read =
			FGraphDslService::Get().Read(BlueprintDsl::FBlueprintDslDomain::Get(), Asset->Path, Scope, /*bIncludePositions*/ false);
		if (Read.HasError())
		{
			AddError(FString::Printf(TEXT("read failed: %s"), *Read.GetError().FormatForModel()));
			return FString();
		}
		return Read.GetValue().Dsl;
	}

	FString ReadErr(FName Code, const FString& Scope = GraphScope())
	{
		const TValueOrError<FGraphDslResult, FGraphDslError> Read =
			FGraphDslService::Get().Read(BlueprintDsl::FBlueprintDslDomain::Get(), Asset->Path, Scope, /*bIncludePositions*/ false);
		if (!Read.HasError())
		{
			AddError(FString::Printf(TEXT("read unexpectedly succeeded:\n%s"), *Read.GetValue().Dsl));
			return FString();
		}
		const FString Rendered = Read.GetError().FormatForModel();
		TestTrue(FString::Printf(TEXT("error carries [%s] (got: %s)"), *Code.ToString(), *Rendered), TestKit::HasErrorCode(Rendered, Code));
		return Rendered;
	}
END_DEFINE_SPEC(FBlueprintDslGraphShapesSpec)

void FBlueprintDslGraphShapesSpec::Define()
{
	AfterEach([this]()
	{
		Asset.Reset();
		Fixtures.Release();
	});

	Describe(TEXT("LibraryReferences"), [this]()
	{
		It(TEXT("reads a call to an engine function by its authored name"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Move = G.Call(AActor::StaticClass(), TEXT("K2_SetActorLocation"));
			G.Exec(Event, TEXT("then"), Move);
			const FString Text = ReadOk();
			const FString Authored = UE::BlueprintReferences::GetMemberReference(*Move->GetTargetFunction(), &G.Blueprint);
			TestTrue(TEXT("the call head is the library's member reference"), Text.Contains(FString::Printf(TEXT("`%s`"), *Authored), ESearchCase::CaseSensitive));
			TestTrue(TEXT("and that is the authored function name"), Authored.EndsWith(Move->GetTargetFunction()->GetName()));
			TestFalse(TEXT("the display-name spelling is gone"), Text.Contains(TEXT("`self.SetActorLocation`"), ESearchCase::CaseSensitive));
		});

		It(TEXT("reads a key event with modifiers as its chord, and keeps two chords of one key apart"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_InputKey* Chorded = G.Spawn<UK2Node_InputKey>();
			Chorded->InputKey = EKeys::F5;
			Chorded->bControl = true;
			Chorded->bShift = true;
			Chorded->ReconstructNode();
			UK2Node_InputKey* Plain = G.Spawn<UK2Node_InputKey>();
			Plain->InputKey = EKeys::F5;
			Plain->NodePosY = 300;
			Plain->ReconstructNode();
			const FString Text = ReadOk();
			TestTrue(TEXT("the chord reads as the literal identity"), Text.Contains(TEXT("(event `Key|Ctrl+Shift+F5`"), ESearchCase::CaseSensitive));
			TestTrue(TEXT("the bare key reads beside it"), Text.Contains(TEXT("(event `Key|F5`"), ESearchCase::CaseSensitive));
			for (const TCHAR* Keyword : { TEXT(":ctrl"), TEXT(":alt"), TEXT(":shift"), TEXT(":cmd") })
			{
				TestFalse(FString::Printf(TEXT("no %s configuration keyword"), Keyword), Text.Contains(Keyword, ESearchCase::CaseSensitive));
			}
		});

		It(TEXT("heads function entries with fn, the construction script included"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			AddOwnFunction(G.Blueprint, TEXT("DslMyFn"), TEXT("Test"));
			TestTrue(TEXT("an own function"), ReadOk(TEXT("DslMyFn")).StartsWith(TEXT("(fn `DslMyFn`"), ESearchCase::CaseSensitive));
			const FString Construction = UEdGraphSchema_K2::FN_UserConstructionScript.ToString();
			TestTrue(TEXT("the construction script reads as the function of its name"),
				ReadOk(Construction).StartsWith(FString::Printf(TEXT("(fn `%s`"), *Construction), ESearchCase::CaseSensitive));
		});

		It(TEXT("reads a dispatcher handler against its dispatcher and an in-chain dispatcher on self"), [this]()
		{
			using namespace UE::BlueprintReferences;
			FGraphBuilder G(*this, Fixture());
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			const FString Dispatcher = FString(SelfOwner) + MemberSeparator + TEXT("DslDied");
			UBlueprintEditorLibrary::AddEventDispatcher(&G.Blueprint, TEXT("DslDied"));
			UBlueprintEditorLibrary::AddEventDispatcherParameter(&G.Blueprint, TEXT("DslDied"), TEXT("Damage"), IntType);
			UBlueprintEditorLibrary::CompileBlueprint(&G.Blueprint);
			FString Error;
			UEdGraphNode* Handler = CreateEntryPoint(*G.Graph, MakeReference(EReferenceVerb::Entry, FString(UE::BlueprintReferences::SignatureEventPrefix) + Dispatcher + PartSeparator + TEXT("DslHandle")), FVector2D::ZeroVector, Error);
			UEdGraphNode* Bind = CreateNodeFromReference(*G.Graph, MakeReference(EReferenceVerb::Add, Dispatcher), FVector2D(0, 300), Error);
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"), 600);
			if (!TestNotNull(*Error, Handler) || !TestNotNull(*Error, Bind))
			{
				return;
			}
			G.Exec(Event, TEXT("then"), Bind);
			const FString Text = ReadOk();
			TestTrue(TEXT("the handler keeps its own name"), Text.Contains(TEXT("(event `DslHandle`"), ESearchCase::CaseSensitive));
			TestTrue(TEXT("and borrows the dispatcher's signature"), Text.Contains(FString::Printf(TEXT(":!signature `%s`"), *Dispatcher), ESearchCase::CaseSensitive));
			TestTrue(TEXT("a dispatcher of the Blueprint's own chain reads on self"), Text.Contains(FString::Printf(TEXT("(add `%s`"), *Dispatcher), ESearchCase::CaseSensitive));
		});

		It(TEXT("reads a node the library cannot name as the unresolved marker"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			AddOwnFunction(G.Blueprint, TEXT("DslGone"), TEXT("Test"));
			UK2Node_CallFunction* Gone = G.OwnCall(TEXT("DslGone"));
			FBlueprintEditorUtils::RemoveGraph(&G.Blueprint, FindFunctionGraph(G.Blueprint, TEXT("DslGone")));
			TestTrue(TEXT("the library names nothing"), UE::BlueprintReferences::GetNodeReference(*Gone).IsEmpty());
			BlueprintDsl::FBlueprintDslOps Ops;
			TestEqualSensitive(TEXT("the type id is the marker over the node's title"), Ops.GetNodeInfo(Gone).TypeId,
				TEXT("|") + Gone->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString());
		});
	});

	Describe(TEXT("Knots"), [this]()
	{
		It(TEXT("re-emits a return re-entered through a knot"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			AddOwnFunction(G.Blueprint, TEXT("DslPick"), TEXT("Test"), {}, { { TEXT("Out"), IntType() } });
			UEdGraph* Fn = FindFunctionGraph(G.Blueprint,TEXT("DslPick"));
			UK2Node_FunctionEntry* Entry = nullptr;
			UK2Node_FunctionResult* RetA = nullptr;
			for (UEdGraphNode* Node : Fn->Nodes)
			{
				Entry = Entry ? Entry : Cast<UK2Node_FunctionEntry>(Node);
				RetA = RetA ? RetA : Cast<UK2Node_FunctionResult>(Node);
			}
			UK2Node_FunctionResult* RetB = G.Spawn<UK2Node_FunctionResult>(Fn);
			G.Set(RetA, TEXT("Out"), TEXT("1"));
			G.Set(RetB, TEXT("Out"), TEXT("2"));
			UK2Node_SwitchInteger* Switch = G.Spawn<UK2Node_SwitchInteger>(Fn);
			G.Set(Switch, TEXT("Selection"), TEXT("2"));
			while (!Switch->FindPin(FName(TEXT("3")), EGPD_Output))
			{
				Switch->AddPinToSwitchNode();
			}
			UK2Node_Knot* Knot = G.Spawn<UK2Node_Knot>(Fn);
			G.Exec(Entry, TEXT("then"), Switch);
			G.Exec(Switch, TEXT("0"), RetA);
			G.Exec(Switch, TEXT("1"), Knot, TEXT("InputPin"));
			G.Exec(Knot, TEXT("OutputPin"), RetB);
			G.Exec(Switch, TEXT("2"), RetA);
			G.Exec(Switch, TEXT("3"), Knot, TEXT("InputPin"));
			TestEqualSensitive(TEXT("the knot dissolves and the shared return follows the switch"), ReadOk(TEXT("DslPick")), FString(TEXT(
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
				"  (return 1))\n")));
		});

		It(TEXT("joins through knots on both sides of a timeline convergence"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			AddTimelineNode(G.Blueprint, TEXT("TL"));
			UK2Node_Timeline* Timeline = SoleNode<UK2Node_Timeline>(*this, G.Blueprint);
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_IfThenElse* Branch = G.Branch();
			UK2Node_Knot* Knot = G.Knot();
			UK2Node_CallFunction* Shared = G.Print(TEXT("x"));
			G.Exec(Event, TEXT("then"), Branch);
			G.Exec(Branch, TEXT("then"), Timeline, TEXT("Play"));
			G.Exec(Timeline, TEXT("Update"), Knot, TEXT("InputPin"));
			G.Exec(Knot, TEXT("OutputPin"), Shared);
			G.Exec(Branch, TEXT("else"), Knot, TEXT("InputPin"));
			TestEqualSensitive(TEXT("the join is chased through the knot"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  (if true\n"
				"    (`Timeline|TL`\n"
				"      (:`Update`\n"
				"        _)))\n"
				"  (`KismetSystemLibrary.PrintString` \"x\"))\n")));
		});

		It(TEXT("spells a loop body escaping into the completed chain through a knot"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_MacroInstance* Loop = G.Macro(TEXT("ForLoop"));
			G.Set(Loop, TEXT("FirstIndex"), TEXT("0"));
			G.Set(Loop, TEXT("LastIndex"), TEXT("4"));
			UK2Node_CallFunction* A = G.Print(TEXT("a"));
			UK2Node_Knot* Knot = G.Knot();
			UK2Node_CallFunction* B = G.Print(TEXT("b"));
			G.Exec(Event, TEXT("then"), Loop);
			G.Exec(Loop, TEXT("LoopBody"), A);
			G.Exec(A, TEXT("then"), Knot, TEXT("InputPin"));
			G.Exec(Loop, TEXT("Completed"), Knot, TEXT("InputPin"));
			G.Exec(Knot, TEXT("OutputPin"), B);
			TestEqualSensitive(TEXT("the completed flow re-enters the body's chain by label"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  (for _ (range 5)\n"
				"    (`KismetSystemLibrary.PrintString` \"a\")\n"
				"    (`KismetSystemLibrary.PrintString` \"b\" :!label _label))\n"
				"  (goto _label))\n")));
		});

		It(TEXT("refuses a reroute-only exec cycle"), [this]()
		{
			// A cycle with no statement node has nothing to label.
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_Knot* Knot1 = G.Knot();
			UK2Node_Knot* Knot2 = G.Knot();
			G.Exec(Event, TEXT("then"), Knot1, TEXT("InputPin"));
			G.Exec(Knot1, TEXT("OutputPin"), Knot2, TEXT("InputPin"));
			G.Exec(Knot2, TEXT("OutputPin"), Knot1, TEXT("InputPin"));
			const FString Error = ReadErr(BlueprintDsl::ErrorCodes::ExecReentry);
			TestTrue(TEXT("explains what cannot be labeled"), Error.Contains(TEXT("cannot carry a ':!label'"), ESearchCase::CaseSensitive));
		});

		It(TEXT("refuses a data cycle through reroute knots"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Print = G.Print();
			G.Exec(Event, TEXT("then"), Print);
			UK2Node_Knot* KnotA = G.Knot();
			UK2Node_Knot* KnotB = G.Knot();
			G.Pin(KnotB, TEXT("OutputPin"), EGPD_Output)->MakeLinkTo(G.Pin(KnotA, TEXT("InputPin"), EGPD_Input));
			G.Pin(KnotA, TEXT("OutputPin"), EGPD_Output)->MakeLinkTo(G.Pin(KnotB, TEXT("InputPin"), EGPD_Input));
			G.Pin(KnotA, TEXT("OutputPin"), EGPD_Output)->MakeLinkTo(G.Pin(Print, TEXT("InString"), EGPD_Input));
			const FString Error = ReadErr(BlueprintDsl::ErrorCodes::KnotCycle);
			TestTrue(TEXT("says the knots cycle"), Error.Contains(TEXT("reroute (knot) nodes"), ESearchCase::CaseSensitive));
		});
	});

	Describe(TEXT("Hoists"), [this]()
	{
		// A literal node reads as its value, which writes back as a pin default and so needs no bind.
		It(TEXT("reads a literal node used twice inline"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Literal = G.Call(UKismetSystemLibrary::StaticClass(), TEXT("MakeLiteralDouble"));
			G.Set(Literal, TEXT("Value"), TEXT("0.15"));
			UK2Node_CallFunction* First = G.Call(AActor::StaticClass(), TEXT("SetActorTickInterval"));
			UK2Node_CallFunction* Second = G.Call(AActor::StaticClass(), TEXT("SetActorTickInterval"));
			G.Exec(Event, TEXT("then"), First);
			G.Exec(First, TEXT("then"), Second);
			G.Data(Literal, TEXT("ReturnValue"), First, TEXT("TickInterval"));
			G.Data(Literal, TEXT("ReturnValue"), Second, TEXT("TickInterval"));
			const FString Expected = TEXT(
				"(event `DslFoo`\n"
				"  (`self.SetActorTickInterval` 0.15)\n"
				"  (`self.SetActorTickInterval` 0.15))\n");
			TestEqualSensitive(TEXT("the literal inline at both readers"), ReadOk(), Expected);
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(G.Blueprint, Expected, GraphScope());
			TestFalse(FString::Printf(TEXT("the read text writes back (%s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
			TestEqualSensitive(TEXT("and reads the same"), ReadOk(), Expected);
		});

		/** The length is created before the owner, so it sorts first; its dependency on the owner
		 *  runs through the unhoisted location call and must still print the owner's bind first. */
		It(TEXT("orders hoisted binds through an unhoisted call"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Length = G.Call(UKismetMathLibrary::StaticClass(), TEXT("VSize"));
			UK2Node_CallFunction* Location = G.Call(AActor::StaticClass(), TEXT("K2_GetActorLocation"));
			UK2Node_CallFunction* Owner = G.Call(AActor::StaticClass(), TEXT("GetOwner"));
			UK2Node_CallFunction* Name = G.Call(UKismetSystemLibrary::StaticClass(), TEXT("GetDisplayName"));
			UK2Node_CallFunction* First = G.Call(AActor::StaticClass(), TEXT("SetActorTickInterval"));
			UK2Node_CallFunction* Second = G.Call(AActor::StaticClass(), TEXT("SetActorTickInterval"));
			UK2Node_CallFunction* Print = G.Call(UKismetSystemLibrary::StaticClass(), TEXT("PrintString"));
			G.Exec(Event, TEXT("then"), First);
			G.Exec(First, TEXT("then"), Second);
			G.Exec(Second, TEXT("then"), Print);
			G.Data(Owner, TEXT("ReturnValue"), Location, TEXT("self"));
			G.Data(Location, TEXT("ReturnValue"), Length, TEXT("A"));
			G.Data(Length, TEXT("ReturnValue"), First, TEXT("TickInterval"));
			G.Data(Length, TEXT("ReturnValue"), Second, TEXT("TickInterval"));
			G.Data(Owner, TEXT("ReturnValue"), Name, TEXT("Object"));
			G.Data(Name, TEXT("ReturnValue"), Print, TEXT("InString"));
			const FString Expected = TEXT(
				"(event `DslFoo`\n"
				"  (bind _returnvalue (`self.GetOwner`))\n"
				"  (bind _returnvalue_2 (`KismetMathLibrary.VSize` (`self.K2_GetActorLocation` _returnvalue)))\n"
				"  (`self.SetActorTickInterval` _returnvalue_2)\n"
				"  (`self.SetActorTickInterval` _returnvalue_2)\n"
				"  (`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetDisplayName` _returnvalue)))\n");
			TestEqualSensitive(TEXT("the owner's bind comes first"), ReadOk(), Expected);
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(G.Blueprint, Expected, GraphScope());
			TestFalse(FString::Printf(TEXT("the read text writes back (%s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
			TestEqualSensitive(TEXT("and reads the same"), ReadOk(), Expected);
		});
	});

	Describe(TEXT("Cycles"), [this]()
	{
		It(TEXT("spells a hand-wired exec cycle as a goto back to its label"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* A = G.Print(TEXT("a"));
			UK2Node_CallFunction* B = G.Print(TEXT("b"));
			G.Exec(Event, TEXT("then"), A);
			G.Exec(A, TEXT("then"), B);
			G.Exec(B, TEXT("then"), A);
			TestEqualSensitive(TEXT("full text"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  (`KismetSystemLibrary.PrintString` \"a\" :!label _label)\n"
				"  (`KismetSystemLibrary.PrintString` \"b\")\n"
				"  (goto _label))\n")));
		});

		It(TEXT("refuses a data-flow cycle among pure nodes"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Print = G.Print();
			G.Exec(Event, TEXT("then"), Print);
			UK2Node_CallFunction* PureA = G.Call(UKismetSystemLibrary::StaticClass(), TEXT("MakeLiteralString"));
			UK2Node_CallFunction* PureB = G.Call(UKismetSystemLibrary::StaticClass(), TEXT("MakeLiteralString"));
			G.Pin(PureA, TEXT("ReturnValue"), EGPD_Output)->MakeLinkTo(G.Pin(PureB, TEXT("Value"), EGPD_Input));
			G.Pin(PureB, TEXT("ReturnValue"), EGPD_Output)->MakeLinkTo(G.Pin(PureA, TEXT("Value"), EGPD_Input));
			G.Pin(PureA, TEXT("ReturnValue"), EGPD_Output)->MakeLinkTo(G.Pin(Print, TEXT("InString"), EGPD_Input));
			const FString Error = ReadErr(BlueprintDsl::ErrorCodes::DataflowCycle);
			TestTrue(TEXT("says the data flow cycles"), Error.Contains(TEXT("Cycle detected in data-flow graph"), ESearchCase::CaseSensitive));
		});
	});

	Describe(TEXT("SplitPins"), [this]()
	{
		It(TEXT("collapses split vector sub-pins to a tuple at the parent's slot"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Move = G.Call(AActor::StaticClass(), TEXT("K2_SetActorLocation"));
			G.Split(Move, TEXT("NewLocation"), EGPD_Input);
			G.Set(Move, TEXT("NewLocation_X"), TEXT("1.0"));
			G.Set(Move, TEXT("NewLocation_Y"), TEXT("2.0"));
			G.Set(Move, TEXT("NewLocation_Z"), TEXT("0.5"));
			G.Exec(Event, TEXT("then"), Move);
			TestEqualSensitive(TEXT("tuple at the parent slot"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  (`self.K2_SetActorLocation` (1.0 2.0 0.5)))\n")));
		});

		It(TEXT("collapses a connected split sub-pin into a Make call"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Move = G.Call(AActor::StaticClass(), TEXT("K2_SetActorLocation"));
			G.Split(Move, TEXT("NewLocation"), EGPD_Input);
			UK2Node_CallFunction* Src = G.Call(UKismetMathLibrary::StaticClass(), TEXT("RandomFloat"));
			G.Data(Src, TEXT("ReturnValue"), Move, TEXT("NewLocation_X"));
			G.Exec(Event, TEXT("then"), Move);
			TestEqualSensitive(TEXT("Make call at the parent slot"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  (`self.K2_SetActorLocation` (`KismetMathLibrary.MakeVector` (`KismetMathLibrary.RandomFloat`))))\n")));
		});

		// Numbers typed into split options name no type, so the read carries it and the text writes back.
		It(TEXT("reads a select over split literal options with its type"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Tick = G.Call(AActor::StaticClass(), TEXT("SetActorTickInterval"));
			UK2Node_CallFunction* Length = G.Call(UKismetMathLibrary::StaticClass(), TEXT("VSize"));
			UK2Node_CallFunction* Coin = G.Call(UKismetMathLibrary::StaticClass(), TEXT("RandomBool"));
			UK2Node_Select* Select = G.Spawn<UK2Node_Select>();
			G.Exec(Event, TEXT("then"), Tick);
			G.Data(Length, TEXT("ReturnValue"), Tick, TEXT("TickInterval"));
			G.Data(Select, TEXT("ReturnValue"), Length, TEXT("A"));
			G.Data(Coin, TEXT("ReturnValue"), Select, TEXT("Index"));
			const TCHAR* Values[] = { TEXT("1.0"), TEXT("2.0"), TEXT("3.0"), TEXT("4.0"), TEXT("5.0"), TEXT("6.0") };
			for (int32 Option = 0; Option < 2; ++Option)
			{
				const FString Name = FString::Printf(TEXT("Option %d"), Option);
				G.Split(Select, *Name, EGPD_Input);
				for (int32 Axis = 0; Axis < 3; ++Axis)
				{
					G.Set(Select, *FString::Printf(TEXT("%s_%s"), *Name, Axis == 0 ? TEXT("X") : Axis == 1 ? TEXT("Y") : TEXT("Z")), Values[Option * 3 + Axis]);
				}
			}
			const FString Expected = TEXT(
				"(event `DslFoo`\n"
				"  (`self.SetActorTickInterval` (`KismetMathLibrary.VSize` (select `bool` (`KismetMathLibrary.RandomBool`) :`false` (1.0 2.0 3.0) :`true` (4.0 5.0 6.0) :!type \"Vector Structure\"))))\n");
			TestEqualSensitive(TEXT("one value per split option, typed"), ReadOk(), Expected);
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(G.Blueprint, Expected, GraphScope());
			TestFalse(FString::Printf(TEXT("the read text writes back (%s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
			TestEqualSensitive(TEXT("and reads the same"), ReadOk(), Expected);
		});

		// A wired member makes the option a Make call, which types the Select on write without :!type.
		It(TEXT("reads a select over a split option with a wired member"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Tick = G.Call(AActor::StaticClass(), TEXT("SetActorTickInterval"));
			UK2Node_CallFunction* Length = G.Call(UKismetMathLibrary::StaticClass(), TEXT("VSize"));
			UK2Node_CallFunction* Coin = G.Call(UKismetMathLibrary::StaticClass(), TEXT("RandomBool"));
			UK2Node_CallFunction* Src = G.Call(UKismetMathLibrary::StaticClass(), TEXT("RandomFloat"));
			UK2Node_Select* Select = G.Spawn<UK2Node_Select>();
			G.Exec(Event, TEXT("then"), Tick);
			G.Data(Length, TEXT("ReturnValue"), Tick, TEXT("TickInterval"));
			G.Data(Select, TEXT("ReturnValue"), Length, TEXT("A"));
			G.Data(Coin, TEXT("ReturnValue"), Select, TEXT("Index"));
			G.Split(Select, TEXT("Option 0"), EGPD_Input);
			G.Data(Src, TEXT("ReturnValue"), Select, TEXT("Option 0_X"));
			const FString Expected = TEXT(
				"(event `DslFoo`\n"
				"  (`self.SetActorTickInterval` (`KismetMathLibrary.VSize` (select `bool` (`KismetMathLibrary.RandomBool`) :`false` (`KismetMathLibrary.MakeVector` (`KismetMathLibrary.RandomFloat`))))))\n");
			TestEqualSensitive(TEXT("the wired option as a Make call, untyped"), ReadOk(), Expected);
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(G.Blueprint, Expected, GraphScope());
			TestFalse(FString::Printf(TEXT("the read text writes back (%s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
			TestEqualSensitive(TEXT("and reads the same"), ReadOk(), Expected);
		});

		/** The Select took its type from the pin it feeds, wider than either wired option, so
		 *  replaying the options alone would narrow it: only :!type restores it. */
		It(TEXT("annotates a select typed wider than its wired options"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Owner = G.Call(AActor::StaticClass(), TEXT("SetOwner"));
			UK2Node_CallFunction* Coin = G.Call(UKismetMathLibrary::StaticClass(), TEXT("RandomBool"));
			UK2Node_Select* Select = G.Spawn<UK2Node_Select>();
			UK2Node_Self* First = G.Spawn<UK2Node_Self>();
			UK2Node_Self* Second = G.Spawn<UK2Node_Self>();
			G.Exec(Event, TEXT("then"), Owner);
			G.Data(Select, TEXT("ReturnValue"), Owner, TEXT("NewOwner"));
			G.Data(Coin, TEXT("ReturnValue"), Select, TEXT("Index"));
			G.Data(First, TEXT("self"), Select, TEXT("Option 0"));
			G.Data(Second, TEXT("self"), Select, TEXT("Option 1"));
			const FString Expected = TEXT(
				"(event `DslFoo`\n"
				"  (`self.SetOwner` (select `bool` (`KismetMathLibrary.RandomBool`) :`false` self :`true` self :!type \"Actor Object Reference\")))\n");
			TestEqualSensitive(TEXT("typed by the pin it feeds"), ReadOk(), Expected);
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(G.Blueprint, Expected, GraphScope());
			TestFalse(FString::Printf(TEXT("the read text writes back (%s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
			TestEqualSensitive(TEXT("and reads the same"), ReadOk(), Expected);
		});

		/** Feeding a by-ref parameter marks the Select's own pins by-ref. That marker is how the value
		 *  is passed, not what the options are, so it neither triggers nor appears in :!type. */
		It(TEXT("reads a select feeding a by-ref pin without a type annotation"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Normalize = G.Call(UKismetMathLibrary::StaticClass(), TEXT("Vector_Normalize"));
			UK2Node_CallFunction* Coin = G.Call(UKismetMathLibrary::StaticClass(), TEXT("RandomBool"));
			UK2Node_CallFunction* First = G.Call(AActor::StaticClass(), TEXT("K2_GetActorLocation"));
			UK2Node_CallFunction* Second = G.Call(AActor::StaticClass(), TEXT("K2_GetActorLocation"));
			UK2Node_Select* Select = G.Spawn<UK2Node_Select>();
			G.Exec(Event, TEXT("then"), Normalize);
			G.Data(Select, TEXT("ReturnValue"), Normalize, TEXT("A"));
			G.Data(Coin, TEXT("ReturnValue"), Select, TEXT("Index"));
			G.Data(First, TEXT("ReturnValue"), Select, TEXT("Option 0"));
			G.Data(Second, TEXT("ReturnValue"), Select, TEXT("Option 1"));
			const FString Expected = TEXT(
				"(event `DslFoo`\n"
				"  (`KismetMathLibrary.Vector_Normalize` (select `bool` (`KismetMathLibrary.RandomBool`) :`false` (`self.K2_GetActorLocation`) :`true` (`self.K2_GetActorLocation`))))\n");
			TestEqualSensitive(TEXT("no annotation for the by-ref marker"), ReadOk(), Expected);
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(G.Blueprint, Expected, GraphScope());
			TestFalse(FString::Printf(TEXT("the read text writes back (%s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
			TestEqualSensitive(TEXT("and reads the same"), ReadOk(), Expected);
		});

		/** A macro's wildcard pins resolve together like a Select's options. Wired to a narrower
		 *  and a wider object, the macro is typed to the base both share before either connects,
		 *  which is the type the read saw, so the text carries no annotation. */
		It(TEXT("types a macro's wildcard pins from every wired operand"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UEdGraph* Merge = G.PickMacro();
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Owner = G.Call(AActor::StaticClass(), TEXT("SetOwner"));
			UK2Node_MacroInstance* Node = G.Macro(Merge);
			UK2Node_Self* Self = G.Spawn<UK2Node_Self>();
			UK2Node_CallFunction* Wider = G.Call(AActor::StaticClass(), TEXT("GetOwner"));
			G.Exec(Event, TEXT("then"), Owner);
			// The wider operand connects first, so the macro resolves to Actor and takes self after.
			G.Data(Wider, TEXT("ReturnValue"), Node, TEXT("B"));
			G.Data(Self, TEXT("self"), Node, TEXT("A"));
			G.Data(Node, TEXT("Out"), Owner, TEXT("NewOwner"));
			const FString Expected = TEXT(
				"(event `DslFoo`\n"
				"  (`self.SetOwner` (`self.DslMerge` false self (`self.GetOwner`))))\n");
			TestEqualSensitive(TEXT("operands replay to the macro's type"), ReadOk(), Expected);
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(G.Blueprint, Expected, GraphScope());
			TestFalse(FString::Printf(TEXT("the read text writes back (%s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
			TestEqualSensitive(TEXT("and reads the same"), ReadOk(), Expected);
		});

		/** The write types a macro's wildcard pins itself when the first typed pin connects. The
		 *  node's own inference expands the macro to infer them and has dropped a class pin's
		 *  class, leaving the loop's element unconnectable to a pin of that class. */
		It(TEXT("keeps a class array's class through a for loop"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			FEdGraphPinType ClassType = PinType(UEdGraphSchema_K2::PC_Class, AActor::StaticClass());
			FBlueprintEditorUtils::AddMemberVariable(&G.Blueprint, TEXT("DslClass"), ClassType);
			ClassType.ContainerType = EPinContainerType::Array;
			FBlueprintEditorUtils::AddMemberVariable(&G.Blueprint, TEXT("DslClasses"), ClassType);
			const FString Expected = TEXT(
				"(event `DslFoo`\n"
				"  (for _array_element (`self.DslClasses`)\n"
				"    (set `self.DslClass` _array_element)))\n");
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(G.Blueprint, Expected, GraphScope());
			TestFalse(FString::Printf(TEXT("the loop writes (%s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
			for (UEdGraphNode* Node : G.Graph->Nodes)
			{
				if (const UK2Node_MacroInstance* Loop = Cast<UK2Node_MacroInstance>(Node))
				{
					const UEdGraphPin* Element = Loop->FindPin(TEXT("Array Element"), EGPD_Output);
					TestTrue(TEXT("the element pin keeps the class"), Element && Element->PinType.PinSubCategoryObject == AActor::StaticClass());
				}
			}
			TestEqualSensitive(TEXT("and reads the same"), ReadOk(), Expected);
		});

		// Literals alone type a macro's wildcard pins, as they type a Make container's.
		It(TEXT("types a macro's wildcard pins from its literals"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			G.PickMacro();
			const FString Expected = TEXT(
				"(event `DslFoo`\n"
				"  (`self.SetActorTickInterval` (`self.DslMerge` false 2.0 1.0)))\n");
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(G.Blueprint, Expected, GraphScope());
			TestFalse(FString::Printf(TEXT("the literals write (%s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
			TestEqual(TEXT("no literal node was needed"), CountCallsTo(G.Blueprint, TEXT("MakeLiteralDouble")), 0);
			TestEqualSensitive(TEXT("and reads the same"), ReadOk(), Expected);
		});

		/** A macro's operand read from a node that runs after it prints as a stale read, which the
		 *  write wires only once that node exists. The read replays only the operands the write can
		 *  see, so here it names the Actor type the stale operand widened the macro to. */
		It(TEXT("annotates a macro whose widening operand is a stale read"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UEdGraph* Merge = G.PickMacro(/*bExec*/ true);
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_MacroInstance* Node = G.Macro(Merge);
			UK2Node_CallFunction* Later = G.Call(UGameplayStatics::StaticClass(), TEXT("GetActorOfClass"));
			UK2Node_CallFunction* Owner = G.Call(AActor::StaticClass(), TEXT("SetOwner"));
			UK2Node_Self* Self = G.Spawn<UK2Node_Self>();
			G.Exec(Event, TEXT("then"), Node);
			G.Exec(Node, TEXT("then"), Later);
			G.Exec(Later, TEXT("then"), Owner);
			// The Actor operand connects first, so the macro resolves to Actor and then takes self.
			G.Data(Later, TEXT("ReturnValue"), Node, TEXT("B"));
			G.Data(Self, TEXT("self"), Node, TEXT("A"));
			G.Data(Node, TEXT("Out"), Owner, TEXT("NewOwner"));
			const FString Read = ReadOk();
			TestTrue(FString::Printf(TEXT("the stale operand and the type annotation both read (got: %s)"), *Read),
				Read.Contains(TEXT("(stale "), ESearchCase::CaseSensitive)
				&& Read.Contains(TEXT(":!type \"Actor Object Reference\""), ESearchCase::CaseSensitive));
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(G.Blueprint, Read, GraphScope());
			TestFalse(FString::Printf(TEXT("the read text writes back (%s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
			TestEqualSensitive(TEXT("and reads the same"), ReadOk(), Read);
		});

		/** A macro whose operands decide nothing is typed by the pin its output feeds. The read has
		 *  no operand to replay that type from, so it annotates it, and the annotated text writes
		 *  back to the same graph. */
		It(TEXT("types a macro from the pin its output feeds"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			G.PickMacro();
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(G.Blueprint, TEXT(
				"(event `DslFoo`\n"
				"  (`self.SetOwner` (`self.DslMerge` false null null)))\n"), GraphScope());
			TestFalse(FString::Printf(TEXT("the macro writes (%s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
			const FString Read = ReadOk();
			TestTrue(FString::Printf(TEXT("the read names the type (got: %s)"), *Read),
				Read.Contains(TEXT(":!type \"Actor Object Reference\""), ESearchCase::CaseSensitive));
			const TValueOrError<FGraphDslResult, FGraphDslError> Again = WriteDoc(G.Blueprint, Read, GraphScope());
			TestFalse(FString::Printf(TEXT("the annotated text writes back (%s)"), Again.HasError() ? *Again.GetError().FormatForModel() : TEXT("")), Again.HasError());
			TestEqualSensitive(TEXT("and reads the same"), ReadOk(), Read);
		});

		/** A vector divided by a double product. The product meets a divide the vector has already
		 *  typed, so the divide's operand is converted to double before the link, and the product
		 *  keeps its type. A double ranks below the divide's vector parameter, so the operand reads
		 *  as its bare source and the text settles on the first read. */
		It(TEXT("keeps an operator's type when it feeds another operator typed otherwise"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(G.Blueprint, TEXT(
				"(event `DslFoo`\n"
				"  (`self.K2_SetActorLocation` (/ (- (`self.K2_GetActorLocation`) (`self.K2_GetActorLocation`)) (* (`KismetMathLibrary.RandomFloat`) 0.5))))\n"), GraphScope());
			TestFalse(FString::Printf(TEXT("the operators write (%s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
			TestEqual(TEXT("the product stays double * double"), CountCallsTo(G.Blueprint, TEXT("Multiply_DoubleDouble")), 1);
			TestEqual(TEXT("no conversion node was created"), CountCallsTo(G.Blueprint, TEXT("Conv_DoubleToVector")), 0);
			const FString Read = ReadOk();
			TestFalse(TEXT("the read text writes back"), WriteDoc(G.Blueprint, Read, GraphScope()).HasError());
			TestEqualSensitive(TEXT("and reads the same"), ReadOk(), Read);
		});

		/** An operand another operator produces is converted to that operator's type before it is
		 *  wired, so the divide keeps its double type even though an int operand typed the multiply
		 *  first. Without the conversion the engine would retype the divide to int to match. */
		It(TEXT("wires an operator operand before an int operand"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(G.Blueprint, TEXT(
				"(event `DslFoo`\n"
				"  (`self.SetActorTickInterval` (* (`KismetMathLibrary.Round` 2.5) (/ 360.0 12.0))))\n"), GraphScope());
			TestFalse(FString::Printf(TEXT("the operators write (%s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
			TestEqual(TEXT("the divide stays double / double"), CountCallsTo(G.Blueprint, TEXT("Divide_DoubleDouble")), 1);
			TestEqual(TEXT("the multiply is double * double"), CountCallsTo(G.Blueprint, TEXT("Multiply_DoubleDouble")), 1);
			const FString Read = ReadOk();
			TestFalse(TEXT("the read text writes back"), WriteDoc(G.Blueprint, Read, GraphScope()).HasError());
			TestEqualSensitive(TEXT("and reads the same"), ReadOk(), Read);
		});

		/** An int sum read by a vector multiply and by a float divide. The multiply's operand is
		 *  converted to int before the sum is wired, so the sum keeps its int type for the divide,
		 *  whose result reaches a float pin. */
		It(TEXT("keeps an int producer int when a vector operator reads it"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(G.Blueprint, TEXT(
				"(event `DslFoo`\n"
				"  (bind _sum (+ (`KismetMathLibrary.Round` 1.5) (`KismetMathLibrary.Round` 2.5)))\n"
				"  (`self.K2_SetActorLocation` (* (`KismetMathLibrary.MakeVector` 5.0 5.0 5.0) _sum))\n"
				"  (`self.SetActorTickInterval` (`KismetMathLibrary.Fraction` (/ (* _sum 1.0) 2.0))))\n"), GraphScope());
			TestFalse(FString::Printf(TEXT("the operators write (%s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
			TestEqual(TEXT("the sum stays int + int"), CountCallsTo(G.Blueprint, TEXT("Add_IntInt")), 1);
			const FString Read = ReadOk();
			TestFalse(TEXT("the read text writes back"), WriteDoc(G.Blueprint, Read, GraphScope()).HasError());
			TestEqualSensitive(TEXT("and reads the same"), ReadOk(), Read);
		});

		// A split operand reads as one value, so the operator keeps its sugar.
		It(TEXT("reads an operator over a split operand"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			const TValueOrError<FGraphDslResult, FGraphDslError> Seeded = WriteDoc(G.Blueprint, TEXT(
				"(event `DslFoo`\n"
				"  (`self.K2_SetActorLocation` (+ (`self.K2_GetActorLocation`) (1.0 2.0 3.0))))\n"), GraphScope());
			TestFalse(TEXT("the seed document writes"), Seeded.HasError());
			UK2Node_PromotableOperator* Add = SoleNode<UK2Node_PromotableOperator>(*this, G.Blueprint);
			if (!Add)
			{
				return;
			}
			G.Split(Add, TEXT("B"), EGPD_Input);
			G.Data(G.Call(UKismetMathLibrary::StaticClass(), TEXT("RandomFloat")), TEXT("ReturnValue"), Add, TEXT("B_X"));
			G.Set(Add, TEXT("B_Y"), TEXT("2.0"));
			G.Set(Add, TEXT("B_Z"), TEXT("3.0"));
			const FString Expected = TEXT(
				"(event `DslFoo`\n"
				"  (`self.K2_SetActorLocation` (+ (`self.K2_GetActorLocation`) (`KismetMathLibrary.MakeVector` (`KismetMathLibrary.RandomFloat`) 2.0 3.0))))\n");
			TestEqualSensitive(TEXT("the split operand as a Make call"), ReadOk(), Expected);
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(G.Blueprint, Expected, GraphScope());
			TestFalse(FString::Printf(TEXT("the read text writes back (%s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
			TestEqualSensitive(TEXT("and reads the same"), ReadOk(), Expected);
		});

		It(TEXT("folds a split return pin into one value"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			AddOwnFunction(G.Blueprint, TEXT("DslWhere"), TEXT("Test"), {}, { { TEXT("ResultingLocation"), VectorType() } });
			UEdGraph* Fn = FindFunctionGraph(G.Blueprint,TEXT("DslWhere"));
			UK2Node_FunctionEntry* Entry = nullptr;
			UK2Node_FunctionResult* Ret = nullptr;
			for (UEdGraphNode* Node : Fn->Nodes)
			{
				Entry = Entry ? Entry : Cast<UK2Node_FunctionEntry>(Node);
				Ret = Ret ? Ret : Cast<UK2Node_FunctionResult>(Node);
			}
			G.Split(Ret, TEXT("ResultingLocation"), EGPD_Input);
			G.Set(Ret, TEXT("ResultingLocation_X"), TEXT("1.0"));
			G.Set(Ret, TEXT("ResultingLocation_Y"), TEXT("2.0"));
			G.Set(Ret, TEXT("ResultingLocation_Z"), TEXT("3.0"));
			G.Exec(Entry, TEXT("then"), Ret);
			TestEqualSensitive(TEXT("one folded return value"), ReadOk(TEXT("DslWhere")), FString(TEXT(
				"(fn `DslWhere`\n"
				"  (returns (ResultingLocation :type \"Vector Structure\"))\n"
				"  (return (1.0 2.0 3.0)))\n")));
		});

		It(TEXT("binds a split statement output and breaks it right after"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			AddBoundsFunction(G.Blueprint);
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Bounds = G.OwnCall(TEXT("DslBounds"));
			G.Split(Bounds, TEXT("Origin"), EGPD_Output);
			UK2Node_CallFunction* Tick = G.Call(AActor::StaticClass(), TEXT("SetActorTickInterval"));
			G.Exec(Event, TEXT("then"), Bounds);
			G.Exec(Bounds, TEXT("then"), Tick);
			G.Data(Bounds, TEXT("Origin_X"), Tick, TEXT("TickInterval"));
			TestEqualSensitive(TEXT("statement bind then Break bind"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  (bind _origin (`self.DslBounds`))\n"
				"  (bind _origin_x (`KismetMathLibrary.BreakVector` _origin))\n"
				"  (`self.SetActorTickInterval` _origin_x))\n")));
		});

		// A split output always reads through a Break bind, whose slots run through the last used member.
		It(TEXT("reads a pure split output through a Break bind"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Src = G.Call(AActor::StaticClass(), TEXT("K2_GetActorLocation"));
			G.Split(Src, TEXT("ReturnValue"), EGPD_Output);
			UK2Node_CallFunction* Tick = G.Call(AActor::StaticClass(), TEXT("SetActorTickInterval"));
			G.Exec(Event, TEXT("then"), Tick);
			G.Data(Src, TEXT("ReturnValue_Y"), Tick, TEXT("TickInterval"));
			TestEqualSensitive(TEXT("Break bind with slots named through the last used"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  (bind (_returnvalue_x _returnvalue_y) (`KismetMathLibrary.BreakVector` (`self.K2_GetActorLocation`)))\n"
				"  (`self.SetActorTickInterval` _returnvalue_y))\n")));
		});

		It(TEXT("breaks a nested split output level by level"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Src = G.Call(AActor::StaticClass(), TEXT("GetTransform"));
			G.Split(Src, TEXT("ReturnValue"), EGPD_Output);
			G.Split(Src, TEXT("ReturnValue_Rotation"), EGPD_Output);
			UK2Node_CallFunction* Tick = G.Call(AActor::StaticClass(), TEXT("SetActorTickInterval"));
			G.Exec(Event, TEXT("then"), Tick);
			G.Data(Src, TEXT("ReturnValue_Rotation_Pitch"), Tick, TEXT("TickInterval"));
			TestEqualSensitive(TEXT("one Break bind per split level"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  (bind (_returnvalue_location _returnvalue_rotation) (`KismetMathLibrary.BreakTransform` (`self.GetTransform`)))\n"
				"  (bind (_returnvalue_rotation_roll _returnvalue_rotation_pitch) (`KismetMathLibrary.BreakRotator` _returnvalue_rotation))\n"
				"  (`self.SetActorTickInterval` _returnvalue_rotation_pitch))\n")));
		});

		// A statement output's Break bind follows its producer, ahead of the arm that reads it.
		It(TEXT("emits a split statement output's Break bind after its producer"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			AddBoundsFunction(G.Blueprint);
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Bounds = G.OwnCall(TEXT("DslBounds"));
			G.Split(Bounds, TEXT("Origin"), EGPD_Output);
			UK2Node_IfThenElse* Branch = G.Branch();
			UK2Node_CallFunction* Tick = G.Call(AActor::StaticClass(), TEXT("SetActorTickInterval"));
			G.Exec(Event, TEXT("then"), Bounds);
			G.Exec(Bounds, TEXT("then"), Branch);
			G.Exec(Branch, TEXT("then"), Tick);
			G.Data(Bounds, TEXT("Origin_Y"), Tick, TEXT("TickInterval"));
			TestEqualSensitive(TEXT("Break bind after the producer"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  (bind _origin (`self.DslBounds`))\n"
				"  (bind (_origin_x _origin_y) (`KismetMathLibrary.BreakVector` _origin))\n"
				"  (if true\n"
				"    (`self.SetActorTickInterval` _origin_y)))\n")));
		});

		It(TEXT("uses the native HitResult Break spelling"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Move = G.Call(AActor::StaticClass(), TEXT("K2_SetActorLocation"));
			G.Split(Move, TEXT("SweepHitResult"), EGPD_Output);
			UK2Node_CallFunction* Tick = G.Call(AActor::StaticClass(), TEXT("SetActorTickInterval"));
			G.Exec(Event, TEXT("then"), Move);
			G.Exec(Move, TEXT("then"), Tick);
			G.Data(Move, TEXT("SweepHitResult_Distance"), Tick, TEXT("TickInterval"));
			const FString Text = ReadOk();
			TestTrue(FString::Printf(TEXT("GameplayStatics.BreakHitResult head (got: %s)"), *Text),
				Text.Contains(TEXT("(`GameplayStatics.BreakHitResult` _sweephitresult)"), ESearchCase::CaseSensitive));
		});

		// A struct with no Break node splits through the native break function its metadata names.
		It(TEXT("spells a split through the struct's native break function"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Now = G.Call(UKismetMathLibrary::StaticClass(), TEXT("UtcNow"));
			G.Split(Now, TEXT("ReturnValue"), EGPD_Output);
			UK2Node_CallFunction* Set = G.Call(UKismetSystemLibrary::StaticClass(), TEXT("SetIntPropertyByName"));
			G.Exec(Event, TEXT("then"), Set);
			G.Data(Now, TEXT("ReturnValue_Year"), Set, TEXT("Value"));
			const FString Text = ReadOk();
			TestTrue(FString::Printf(TEXT("KismetMathLibrary.BreakDateTime head (got: %s)"), *Text),
				Text.Contains(TEXT("(bind _returnvalue_year (`KismetMathLibrary.BreakDateTime` (`KismetMathLibrary.UtcNow`)))"), ESearchCase::CaseSensitive));
		});
	});

	Describe(TEXT("HiddenMembers"), [this]()
	{
		// The editor lets a Break hide members; a recreated Break exposes every member first.
		It(TEXT("names an inline call's output when the node hides members"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Box = G.Call(UKismetMathLibrary::StaticClass(), TEXT("MakeBox"));
			G.Set(Box, TEXT("Min"), TEXT("1.0, 2.0, 3.0"));
			G.Set(Box, TEXT("Max"), TEXT("4.0, 5.0, 6.0"));
			UK2Node_BreakStruct* Break = G.Spawn<UK2Node_BreakStruct>();
			Break->StructType = FindObject<UScriptStruct>(nullptr, TEXT("/Script/CoreUObject.Box"));
			Break->AllocateDefaultPins();
			for (FOptionalPinFromProperty& Record : Break->ShowPinForProperties)
			{
				Record.bShowPin = Record.PropertyName == FName(TEXT("Max"));
			}
			Break->ReconstructNode();
			UK2Node_CallFunction* Move = G.Call(AActor::StaticClass(), TEXT("K2_SetActorLocation"));
			G.Exec(Event, TEXT("then"), Move);
			G.Data(Box, TEXT("ReturnValue"), Break, TEXT("Box"));
			G.Data(Break, TEXT("Max"), Move, TEXT("NewLocation"));
			TestEqualSensitive(TEXT("the hidden-member output is named"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  (`self.K2_SetActorLocation` (`.Max` (break `Box` (`KismetMathLibrary.MakeBox` (1.0 2.0 3.0) (4.0 5.0 6.0))))))\n")));
		});

		It(TEXT("names a hoisted bind's outputs when the node hides members"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Box = G.Call(UKismetMathLibrary::StaticClass(), TEXT("MakeBox"));
			G.Set(Box, TEXT("Min"), TEXT("1.0, 2.0, 3.0"));
			G.Set(Box, TEXT("Max"), TEXT("4.0, 5.0, 6.0"));
			UK2Node_BreakStruct* Break = G.Spawn<UK2Node_BreakStruct>();
			Break->StructType = FindObject<UScriptStruct>(nullptr, TEXT("/Script/CoreUObject.Box"));
			Break->AllocateDefaultPins();
			for (FOptionalPinFromProperty& Record : Break->ShowPinForProperties)
			{
				Record.bShowPin = Record.PropertyName == FName(TEXT("Max"));
			}
			Break->ReconstructNode();
			UK2Node_CallFunction* First = G.Call(AActor::StaticClass(), TEXT("K2_SetActorLocation"));
			UK2Node_CallFunction* Second = G.Call(AActor::StaticClass(), TEXT("K2_SetActorLocation"));
			G.Exec(Event, TEXT("then"), First);
			G.Exec(First, TEXT("then"), Second);
			G.Data(Box, TEXT("ReturnValue"), Break, TEXT("Box"));
			G.Data(Break, TEXT("Max"), First, TEXT("NewLocation"));
			G.Data(Break, TEXT("Max"), Second, TEXT("NewLocation"));
			TestEqualSensitive(TEXT("the hoisted bind names the output"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  (bind _max (`.Max` (break `Box` (`KismetMathLibrary.MakeBox` (1.0 2.0 3.0) (4.0 5.0 6.0)))))\n"
				"  (`self.K2_SetActorLocation` _max)\n"
				"  (`self.K2_SetActorLocation` _max))\n")));
		});

		// A recreated Make shows every member, so a positional value would land on the first one.
		It(TEXT("names a make's inputs when the node hides members"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UScriptStruct* Margin = FindObject<UScriptStruct>(nullptr, TEXT("/Script/SlateCore.Margin"));
			UK2Node_MakeStruct* Make = G.Spawn<UK2Node_MakeStruct>();
			UK2Node_BreakStruct* Break = G.Spawn<UK2Node_BreakStruct>();
			for (UK2Node_StructOperation* Node : TArray<UK2Node_StructOperation*>{ Make, Break })
			{
				Node->StructType = Margin;
				Node->AllocateDefaultPins();
			}
			for (TArray<FOptionalPinFromProperty>* Records : { &Make->ShowPinForProperties, &Break->ShowPinForProperties })
			{
				for (FOptionalPinFromProperty& Record : *Records)
				{
					Record.bShowPin = Record.PropertyName == FName(TEXT("Right"));
				}
			}
			Make->ReconstructNode();
			Break->ReconstructNode();
			G.Set(Make, TEXT("Right"), TEXT("3.0"));
			UK2Node_CallFunction* Tick = G.Call(AActor::StaticClass(), TEXT("SetActorTickInterval"));
			G.Exec(Event, TEXT("then"), Tick);
			G.Data(Make, TEXT("Margin"), Break, TEXT("Margin"));
			G.Data(Break, TEXT("Right"), Tick, TEXT("TickInterval"));
			const FString Expected = TEXT(
				"(event `DslFoo`\n"
				"  (`self.SetActorTickInterval` (`.Right` (break `Margin` (make `Margin` :`Right` 3.0)))))\n");
			TestEqualSensitive(TEXT("the shown member is named"), ReadOk(), Expected);
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(G.Blueprint, Expected, GraphScope());
			TestFalse(FString::Printf(TEXT("the read text writes back (%s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
			const UK2Node_MakeStruct* Remade = SoleNode<UK2Node_MakeStruct>(*this, G.Blueprint);
			const UEdGraphPin* Right = Remade ? Remade->FindPin(FName(TEXT("Right")), EGPD_Input) : nullptr;
			TestTrue(TEXT("the value lands on the named member"), Right && FCString::Atof(*Right->DefaultValue) == 3.0f);
		});
	});

	Describe(TEXT("Composites"), [this]()
	{
		It(TEXT("reads a collapsed node as an anchored call and its graph as an entry of its own"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_Tunnel* Entry = nullptr;
			UK2Node_Tunnel* Exit = nullptr;
			UK2Node_Composite* Comp = G.Composite(TEXT("Do Stuff"),
				{ { TEXT("execute"), PinType(UEdGraphSchema_K2::PC_Exec) } }, { { TEXT("then"), PinType(UEdGraphSchema_K2::PC_Exec) } }, Entry, Exit);
			UK2Node_CallFunction* Inner = G.Call(UKismetSystemLibrary::StaticClass(), TEXT("PrintString"), Comp->BoundGraph);
			G.Set(Inner, TEXT("InString"), TEXT("hi"));
			UK2Node_CallFunction* After = G.Print(TEXT("after"));
			G.Exec(Event, TEXT("then"), Comp);
			G.Exec(Entry, TEXT("execute"), Inner);
			G.Exec(Inner, TEXT("then"), Exit, TEXT("then"));
			G.Exec(Comp, TEXT("then"), After);
			TestEqualSensitive(TEXT("full text"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  (`Collapsed|Do Stuff`)\n"
				"  (`KismetSystemLibrary.PrintString` \"after\"))\n")));
			const FString Collapsed = ReadOk(TEXT("Do Stuff"));
			for (const TCHAR* Expected : { TEXT("(collapsed `Do Stuff`"), TEXT("(`KismetSystemLibrary.PrintString` \"hi\")"), TEXT("(exit `then`)") })
			{
				TestTrue(FString::Printf(TEXT("the collapsed graph reads %s:\n%s"), Expected, *Collapsed), Collapsed.Contains(Expected));
			}
		});

		// An event placed inside a collapsed graph reads, and stays, with that graph.
		It(TEXT("reads an event placed inside a collapsed graph with that graph"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_Tunnel* Entry = nullptr;
			UK2Node_Tunnel* Exit = nullptr;
			UK2Node_Composite* Comp = G.Composite(TEXT("Box"),
				{ { TEXT("execute"), PinType(UEdGraphSchema_K2::PC_Exec) } }, { { TEXT("then"), PinType(UEdGraphSchema_K2::PC_Exec) } }, Entry, Exit);
			UK2Node_CallFunction* Inner = G.Call(UKismetSystemLibrary::StaticClass(), TEXT("PrintString"), Comp->BoundGraph);
			G.Set(Inner, TEXT("InString"), TEXT("hi"));
			UK2Node_CustomEvent* Boxed = G.Event(TEXT("DslBoxed"), 300, Comp->BoundGraph);
			UK2Node_CallFunction* Late = G.Call(UKismetSystemLibrary::StaticClass(), TEXT("PrintString"), Comp->BoundGraph);
			G.Set(Late, TEXT("InString"), TEXT("late"));
			G.Exec(Event, TEXT("then"), Comp);
			G.Exec(Entry, TEXT("execute"), Inner);
			G.Exec(Inner, TEXT("then"), Exit, TEXT("then"));
			G.Exec(Boxed, TEXT("then"), Late);
			const FString Expected = TEXT(
				"(event `DslFoo`\n"
				"  (`Collapsed|Box`))\n");
			TestEqualSensitive(TEXT("full text"), ReadOk(), Expected);
			const FString Collapsed = ReadOk(TEXT("Box"));
			TestTrue(FString::Printf(TEXT("the collapsed graph holds the event:\n%s"), *Collapsed),
				Collapsed.Contains(TEXT("(collapsed `Box`")) && Collapsed.Contains(TEXT("(event `DslBoxed`")));
			// Without a session the unchanged text still rebuilds; the event stays where it is.
			FGraphDslService::Get().GetSessionManager().InvalidateAsset(G.Blueprint.GetPathName());
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(G.Blueprint, Collapsed, TEXT("Box"));
			TestFalse(FString::Printf(TEXT("the read text writes back (%s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
			TestTrue(TEXT("the event still lives in the collapsed graph"), Boxed->GetGraph() == Comp->BoundGraph);
			TestEqualSensitive(TEXT("and reads the same"), ReadOk(TEXT("Box")), Collapsed);
		});

		It(TEXT("tunnels data both ways: literal defaults in, inner producers out"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			AddOwnFunction(G.Blueprint, TEXT("DslProbe"), TEXT("Test"), { { TEXT("Flag"), BoolType() } }, { { TEXT("Origin"), VectorType() } });
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_Tunnel* Entry = nullptr;
			UK2Node_Tunnel* Exit = nullptr;
			UK2Node_Composite* Comp = G.Composite(TEXT("Tunnel"),
				{ { TEXT("execute"), PinType(UEdGraphSchema_K2::PC_Exec) }, { TEXT("In"), BoolType() } },
				{ { TEXT("then"), PinType(UEdGraphSchema_K2::PC_Exec) }, { TEXT("Out"), VectorType() } }, Entry, Exit);
			G.Set(Comp, TEXT("In"), TEXT("true"));
			UK2Node_CallFunction* Inner = G.OwnCall(TEXT("DslProbe"), Comp->BoundGraph);
			G.Exec(Event, TEXT("then"), Comp);
			G.Exec(Entry, TEXT("execute"), Inner);
			G.Data(Entry, TEXT("In"), Inner, TEXT("Flag"));
			G.Exec(Inner, TEXT("then"), Exit, TEXT("then"));
			G.Data(Inner, TEXT("Origin"), Exit, TEXT("Out"));
			UK2Node_CallFunction* After = G.Call(AActor::StaticClass(), TEXT("K2_SetActorLocation"));
			G.Exec(Comp, TEXT("then"), After);
			G.Data(Comp, TEXT("Out"), After, TEXT("NewLocation"));
			TestEqualSensitive(TEXT("full text"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  (bind _out (`Collapsed|Tunnel` :`In` true))\n"
				"  (`self.K2_SetActorLocation` _out))\n")));
			const FString Collapsed = ReadOk(TEXT("Tunnel"));
			for (const TCHAR* Expected : { TEXT("(params (In"), TEXT("(`self.DslProbe` In)"), TEXT("(exit `then` :`Out` ") })
			{
				TestTrue(FString::Printf(TEXT("the collapsed graph reads %s:\n%s"), Expected, *Collapsed), Collapsed.Contains(Expected));
			}
		});

		// A value from outside reaches the collapsed graph through its input, and its own read binds a value it shares.
		It(TEXT("binds a shared value inside a collapsed graph within that graph"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			AddBoundsFunction(G.Blueprint);
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Bounds = G.OwnCall(TEXT("DslBounds"));
			UK2Node_Tunnel* Entry = nullptr;
			UK2Node_Tunnel* Exit = nullptr;
			UK2Node_Composite* Comp = G.Composite(TEXT("Ticks"),
				{ { TEXT("execute"), PinType(UEdGraphSchema_K2::PC_Exec) }, { TEXT("In"), VectorType() } },
				{ { TEXT("then"), PinType(UEdGraphSchema_K2::PC_Exec) } }, Entry, Exit);
			UK2Node_CallFunction* Length = G.Call(UKismetMathLibrary::StaticClass(), TEXT("VSize"), Comp->BoundGraph);
			UK2Node_CallFunction* First = G.Call(AActor::StaticClass(), TEXT("SetActorTickInterval"), Comp->BoundGraph);
			UK2Node_CallFunction* Second = G.Call(AActor::StaticClass(), TEXT("SetActorTickInterval"), Comp->BoundGraph);
			G.Exec(Event, TEXT("then"), Bounds);
			G.Exec(Bounds, TEXT("then"), Comp);
			G.Data(Bounds, TEXT("Origin"), Comp, TEXT("In"));
			G.Exec(Entry, TEXT("execute"), First);
			G.Exec(First, TEXT("then"), Second);
			G.Exec(Second, TEXT("then"), Exit, TEXT("then"));
			G.Data(Entry, TEXT("In"), Length, TEXT("A"));
			G.Data(Length, TEXT("ReturnValue"), First, TEXT("TickInterval"));
			G.Data(Length, TEXT("ReturnValue"), Second, TEXT("TickInterval"));
			const FString Expected = TEXT(
				"(event `DslFoo`\n"
				"  (bind _origin (`self.DslBounds`))\n"
				"  (`Collapsed|Ticks` :`In` _origin))\n");
			TestEqualSensitive(TEXT("full text"), ReadOk(), Expected);
			const FString Collapsed = ReadOk(TEXT("Ticks"));
			TestTrue(FString::Printf(TEXT("the shared value binds once in the collapsed graph:\n%s"), *Collapsed),
				Collapsed.Contains(TEXT("(bind _returnvalue (`KismetMathLibrary.VSize` In))")));
			const TValueOrError<FGraphDslResult, FGraphDslError> Written = WriteDoc(G.Blueprint, Collapsed, TEXT("Ticks"));
			TestFalse(FString::Printf(TEXT("the read text writes back (%s)"), Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
			TestEqualSensitive(TEXT("the collapsed graph reads the same"), ReadOk(TEXT("Ticks")), Collapsed);
			TestEqualSensitive(TEXT("and its caller is untouched"), ReadOk(), Expected);
		});

		It(TEXT("dissolves a pure composite into an inline expression with no header"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_Tunnel* Entry = nullptr;
			UK2Node_Tunnel* Exit = nullptr;
			UK2Node_Composite* Comp = G.Composite(TEXT("Wrap Vector"),
				{ { TEXT("InVal"), FloatType() } }, { { TEXT("OutVec"), VectorType() } }, Entry, Exit);
			UK2Node_CallFunction* Make = G.Call(UKismetMathLibrary::StaticClass(), TEXT("MakeVector"), Comp->BoundGraph);
			G.Set(Make, TEXT("Y"), TEXT("1.0"));
			G.Set(Make, TEXT("Z"), TEXT("2.0"));
			G.Data(Entry, TEXT("InVal"), Make, TEXT("X"));
			G.Data(Make, TEXT("ReturnValue"), Exit, TEXT("OutVec"));
			UK2Node_CallFunction* Move = G.Call(AActor::StaticClass(), TEXT("K2_SetActorLocation"));
			UK2Node_CallFunction* Src = G.Call(UKismetMathLibrary::StaticClass(), TEXT("RandomFloat"));
			G.Data(Src, TEXT("ReturnValue"), Comp, TEXT("InVal"));
			G.Data(Comp, TEXT("OutVec"), Move, TEXT("NewLocation"));
			G.Exec(Event, TEXT("then"), Move);
			TestEqualSensitive(TEXT("full text"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  (`self.K2_SetActorLocation` (`KismetMathLibrary.MakeVector` (`KismetMathLibrary.RandomFloat`) 1.0 2.0)))\n")));
		});

		It(TEXT("reads a collapsed graph nested in a collapsed graph as an entry of its own"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_Tunnel* EntryO = nullptr;
			UK2Node_Tunnel* ExitO = nullptr;
			UK2Node_Composite* Outer = G.Composite(TEXT("Outer"),
				{ { TEXT("execute"), PinType(UEdGraphSchema_K2::PC_Exec) } }, { { TEXT("then"), PinType(UEdGraphSchema_K2::PC_Exec) } }, EntryO, ExitO);
			UK2Node_Composite* Inner = NewObject<UK2Node_Composite>(Outer->BoundGraph);
			Outer->BoundGraph->AddNode(Inner, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			Inner->CreateNewGuid();
			Inner->PostPlacedNewNode();
			FBlueprintEditorUtils::RenameGraph(Inner->BoundGraph, TEXT("Inner"));
			UK2Node_Tunnel* EntryI = Inner->GetEntryNode();
			UK2Node_Tunnel* ExitI = Inner->GetExitNode();
			EntryI->CreateUserDefinedPin(TEXT("execute"), PinType(UEdGraphSchema_K2::PC_Exec), EGPD_Output);
			ExitI->CreateUserDefinedPin(TEXT("then"), PinType(UEdGraphSchema_K2::PC_Exec), EGPD_Input);
			Inner->ReconstructNode();
			UK2Node_CallFunction* Deep = G.Call(UKismetSystemLibrary::StaticClass(), TEXT("PrintString"), Inner->BoundGraph);
			G.Set(Deep, TEXT("InString"), TEXT("deep"));
			G.Exec(Event, TEXT("then"), Outer);
			G.Exec(EntryO, TEXT("execute"), Inner);
			G.Exec(Inner, TEXT("then"), ExitO, TEXT("then"));
			G.Exec(EntryI, TEXT("execute"), Deep);
			G.Exec(Deep, TEXT("then"), ExitI, TEXT("then"));
			TestEqualSensitive(TEXT("full text"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  (`Collapsed|Outer`))\n")));
			TestTrue(TEXT("the outer graph calls the inner one"), ReadOk(TEXT("Outer")).Contains(TEXT("(`Collapsed|Inner`)")));
			TestTrue(TEXT("the inner graph holds the print"), ReadOk(TEXT("Inner")).Contains(TEXT("(`KismetSystemLibrary.PrintString` \"deep\")")));
		});

		It(TEXT("reads a collapsed node with more than one exec output as a call"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_Tunnel* Entry = nullptr;
			UK2Node_Tunnel* Exit = nullptr;
			UK2Node_Composite* Comp = G.Composite(TEXT("Bad"),
				{ { TEXT("execute"), PinType(UEdGraphSchema_K2::PC_Exec) } },
				{ { TEXT("OutA"), PinType(UEdGraphSchema_K2::PC_Exec) }, { TEXT("OutB"), PinType(UEdGraphSchema_K2::PC_Exec) } }, Entry, Exit);
			G.Exec(Event, TEXT("then"), Comp);
			TestEqualSensitive(TEXT("full text"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  (`Collapsed|Bad`))\n")));
		});

		It(TEXT("reads a collapsed graph whose inner flow never reaches its exit"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_Tunnel* Entry = nullptr;
			UK2Node_Tunnel* Exit = nullptr;
			UK2Node_Composite* Comp = G.Composite(TEXT("Dead End"),
				{ { TEXT("execute"), PinType(UEdGraphSchema_K2::PC_Exec) } }, { { TEXT("then"), PinType(UEdGraphSchema_K2::PC_Exec) } }, Entry, Exit);
			UK2Node_CallFunction* Inner = G.Call(UKismetSystemLibrary::StaticClass(), TEXT("PrintString"), Comp->BoundGraph);
			G.Exec(Event, TEXT("then"), Comp);
			G.Exec(Entry, TEXT("execute"), Inner);
			UK2Node_CallFunction* After = G.Print();
			G.Exec(Comp, TEXT("then"), After);
			TestEqualSensitive(TEXT("full text"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  (`Collapsed|Dead End`)\n"
				"  (`KismetSystemLibrary.PrintString` \"\"))\n")));
			const FString Collapsed = ReadOk(TEXT("Dead End"));
			TestFalse(FString::Printf(TEXT("the inner flow has no exit:\n%s"), *Collapsed), Collapsed.Contains(TEXT("(exit")));
		});

		It(TEXT("dissolves a math-expression node into its inline arithmetic"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			AddCustomEvent(G.Blueprint, TEXT("DslFoo"), { { TEXT("GameTime"), FloatType() } });
			UK2Node_CustomEvent* Event = SoleNode<UK2Node_CustomEvent>(*this, G.Blueprint);
			UK2Node_MathExpression* Expr = G.Spawn<UK2Node_MathExpression>();
			Expr->Expression = TEXT("GameTime + 5");
			Expr->ReconstructNode();
			UK2Node_CallFunction* Tick = G.Call(AActor::StaticClass(), TEXT("SetActorTickInterval"));
			G.Data(Event, TEXT("GameTime"), Expr, TEXT("GameTime"));
			G.Data(Expr, TEXT("ReturnValue"), Tick, TEXT("TickInterval"));
			G.Exec(Event, TEXT("then"), Tick);
			// The expression's own literal keeps the text the parser stored on the inner pin.
			TestEqualSensitive(TEXT("full text"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  (params (GameTime :type \"Float (double-precision)\"))\n"
				"  (`self.SetActorTickInterval` (+ GameTime 5.0)))\n")));
		});
	});

	Describe(TEXT("CommentBoxes"), [this]()
	{
		It(TEXT("orders tied stacked box headers by text, not creation order"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* A = G.Print(TEXT("a"));
			G.Exec(Event, TEXT("then"), A);
			G.Box(TEXT("zebra"), FIntPoint(0, 0), FIntPoint(100, 100), { A });
			G.Box(TEXT("alpha"), FIntPoint(200, 0), FIntPoint(300, 100), { A });
			TestEqualSensitive(TEXT("text-sorted header stack"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  ; alpha\n"
				"  ; zebra\n"
				"  (`KismetSystemLibrary.PrintString` \"a\"))\n")));
		});

		It(TEXT("emits headers with tags, multi-line labels, and nesting"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* A = G.Print(TEXT("a"));
			UK2Node_CallFunction* B = G.Print(TEXT("b"));
			G.Exec(Event, TEXT("then"), A);
			G.Exec(A, TEXT("then"), B);
			UEdGraphNode_Comment* Outer = G.Box(TEXT("Setup zone\nsecond line"), FIntPoint(0, 0), FIntPoint(100, 100), { A, B });
			Outer->CommentColor = FLinearColor(0.2f, 0.5f, 1.0f, 1.0f);
			Outer->FontSize = 48;
			G.Box(TEXT("Inner"), FIntPoint(0, 0), FIntPoint(10, 10), { B });
			TestEqualSensitive(TEXT("full text"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  ;[0.2 0.5 1 1 48] Setup zone\n"
				"  ; second line\n"
				"  (`KismetSystemLibrary.PrintString` \"a\")\n"
				"  ;; Inner\n"
				"  (`KismetSystemLibrary.PrintString` \"b\"))\n")));
		});

		It(TEXT("falls back to geometry when membership is unregistered"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"), 500);
			Event->NodePosX = 500;
			UK2Node_CallFunction* C = G.Print(TEXT("c"));
			C->NodePosX = 50;
			C->NodePosY = 50;
			G.Exec(Event, TEXT("then"), C);
			G.Box(TEXT("Geo"), FIntPoint(0, 0), FIntPoint(100, 100), {});
			TestEqualSensitive(TEXT("full text"), ReadOk(), FString(TEXT(
				"(event `DslFoo`\n"
				"  ; Geo\n"
				"  (`KismetSystemLibrary.PrintString` \"c\"))\n")));
		});
	});

	Describe(TEXT("Refusals"), [this]()
	{
		It(TEXT("fails honestly when an off-chain impure node's output is read inline"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			AddBoundsFunction(G.Blueprint);
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Move = G.Call(AActor::StaticClass(), TEXT("K2_SetActorLocation"));
			UK2Node_CallFunction* OffChain = G.OwnCall(TEXT("DslBounds"));
			G.Exec(Event, TEXT("then"), Move);
			G.Data(OffChain, TEXT("Origin"), Move, TEXT("NewLocation"));
			const FString Error = ReadErr(BlueprintDsl::ErrorCodes::StaleUnbound);
			TestTrue(FString::Printf(TEXT("names the unbound output (got: %s)"), *Error), Error.Contains(TEXT("\"Origin\""), ESearchCase::CaseSensitive));
		});

		It(TEXT("collects one failure per broken entry into one report"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			AddBoundsFunction(G.Blueprint);
			UK2Node_CustomEvent* EventA = G.Event(TEXT("DslFoo"));
			UK2Node_CustomEvent* EventB = G.Event(TEXT("DslBoo"), 300);
			UK2Node_CallFunction* OffChain = G.OwnCall(TEXT("DslBounds"));
			UK2Node_CallFunction* Move1 = G.Call(AActor::StaticClass(), TEXT("K2_SetActorLocation"));
			UK2Node_CallFunction* Move2 = G.Call(AActor::StaticClass(), TEXT("K2_SetActorLocation"));
			G.Exec(EventA, TEXT("then"), Move1);
			G.Exec(EventB, TEXT("then"), Move2);
			G.Data(OffChain, TEXT("Origin"), Move1, TEXT("NewLocation"));
			G.Data(OffChain, TEXT("BoxExtent"), Move2, TEXT("NewLocation"));
			const FString Error = ReadErr(BlueprintDsl::ErrorCodes::StaleUnbound);
			TestTrue(TEXT("first entry's failure reported"), Error.Contains(TEXT("\"Origin\""), ESearchCase::CaseSensitive));
			TestTrue(TEXT("second entry's failure reported too"), Error.Contains(TEXT("\"BoxExtent\""), ESearchCase::CaseSensitive));
			int32 KindLabels = 0;
			for (int32 Index = Error.Find(TEXT("Schema error:")); Index != INDEX_NONE;
				Index = Error.Find(TEXT("Schema error:"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Index + 1))
			{
				++KindLabels;
			}
			TestEqual(TEXT("one kind label"), KindLabels, 1);
		});

		It(TEXT("caps collected failures and counts the suppressed remainder"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			// Identical failures collapse into one report line, so every entry reads a different output.
			TArray<FPin> Outputs;
			for (int32 Index = 0; Index < 21; ++Index)
			{
				Outputs.Add({ FName(*FString::Printf(TEXT("Out%d"), Index)), VectorType() });
			}
			AddOwnFunction(G.Blueprint, TEXT("DslMany"), TEXT("Test"), {}, Outputs);
			for (int32 Index = 0; Index < 21; ++Index)
			{
				UK2Node_CustomEvent* Event = G.Event(*FString::Printf(TEXT("DslE%d"), Index), Index * 100);
				UK2Node_CallFunction* Move = G.Call(AActor::StaticClass(), TEXT("K2_SetActorLocation"));
				UK2Node_CallFunction* Off = G.OwnCall(TEXT("DslMany"));
				G.Exec(Event, TEXT("then"), Move);
				G.Data(Off, *Outputs[Index].Name.ToString(), Move, TEXT("NewLocation"));
			}
			const FString Error = ReadErr(BlueprintDsl::ErrorCodes::SuppressedFailures);
			TestTrue(TEXT("reports the suppressed count past the cap"),
				Error.Contains(TEXT("...and 1 more problem(s) beyond the first 20"), ESearchCase::CaseSensitive));
		});

		It(TEXT("refuses a scoped entry that shares nodes with a sibling"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			UK2Node_CustomEvent* Foo = G.Event(TEXT("DslFoo"));
			UK2Node_CustomEvent* Bar = G.Event(TEXT("DslBar"), 300);
			UK2Node_CallFunction* Vec = G.Call(UKismetMathLibrary::StaticClass(), TEXT("MakeVector"));
			UK2Node_CallFunction* FooMove = G.Call(AActor::StaticClass(), TEXT("K2_SetActorLocation"));
			UK2Node_CallFunction* BarMove = G.Call(AActor::StaticClass(), TEXT("K2_SetActorLocation"));
			G.Exec(Foo, TEXT("then"), FooMove);
			G.Exec(Bar, TEXT("then"), BarMove);
			G.Data(Vec, TEXT("ReturnValue"), FooMove, TEXT("NewLocation"));
			G.Data(Vec, TEXT("ReturnValue"), BarMove, TEXT("NewLocation"));
			const FString Error = ReadErr(BlueprintDsl::ErrorCodes::EntrySharesNodes, EntryScope(TEXT("DslFoo")));
			TestTrue(TEXT("names the entry"), Error.Contains(TEXT("\"DslFoo\""), ESearchCase::CaseSensitive));
		});

		// A call whose function was deleted afterwards reads as an unresolved bare reference.
		It(TEXT("fails on a call to a function that no longer exists"), [this]()
		{
			FGraphBuilder G(*this, Fixture());
			AddOwnFunction(G.Blueprint, TEXT("DslGone"), TEXT("Test"));
			UK2Node_CustomEvent* Event = G.Event(TEXT("DslFoo"));
			UK2Node_CallFunction* Gone = G.OwnCall(TEXT("DslGone"));
			G.Exec(Event, TEXT("then"), Gone);
			FBlueprintEditorUtils::RemoveGraph(&G.Blueprint, FindFunctionGraph(G.Blueprint,TEXT("DslGone")));
			const FString Error = ReadErr(BlueprintDsl::ErrorCodes::UnresolvedNodeType);
			TestTrue(TEXT("names the unresolved node"), Error.Contains(Gone->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString(), ESearchCase::CaseSensitive));
		});
	});
}
} // namespace BlueprintDslGraphShapesTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
