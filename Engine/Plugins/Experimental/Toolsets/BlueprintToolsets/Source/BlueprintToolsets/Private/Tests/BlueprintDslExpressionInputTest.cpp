// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslGraphExpression.h"

#include "BlueprintDslErrorCodes.h"
#include "BlueprintEditorLibrary/BlueprintReferences.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "GameFramework/Actor.h"
#include "GraphDsl/DslFormatter.h"
#include "GraphDsl/DslParser.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_Knot.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"

namespace BlueprintDslExpressionInputTestScope
{
	using namespace UE::GraphDsl;
	using namespace UE::GraphDsl::BlueprintDsl;

	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	// A pure node with one bool input stands in for an Animation Blueprint transition result: it has no execution pins.
	constexpr const TCHAR* ExpressionInputReference = TEXT("KismetMathLibrary.Not_PreBool");
	constexpr const TCHAR* InputPin = TEXT("A");

	bool ParseOne(const TCHAR* Text, FDslForm& OutForm)
	{
		TValueOrError<TArray<FDslForm>, FDslParseError> Parsed = FDslParser::Parse(Text);
		if (Parsed.HasError() || Parsed.GetValue().Num() != 1)
		{
			return false;
		}
		OutForm = Parsed.GetValue()[0];
		return true;
	}

	FString Spell(const FBlueprintDslExpressionBody& Expression)
	{
		TArray<FDslForm> Forms = Expression.Binds;
		Forms.Add(Expression.Final);
		return FDslFormatter::Format(Forms);
	}

	FName CodeOf(const FGraphDslError& Error)
	{
		return Error.Items.IsEmpty() ? FName() : Error.Items[0].ErrorCode;
	}

	bool IsSymbol(const FDslForm& Form, const TCHAR* Name)
	{
		return Form.Kind == EDslFormKind::Symbol && Form.StringValue == Name;
	}

	FBlueprintDslExpressionInput MakeInput(UEdGraphNode* Node, const TCHAR* Pin, const FDslForm& Expression = FDslForm())
	{
		FBlueprintDslExpressionInput Input;
		Input.Node = Node;
		Input.PinName = Pin;
		Input.Expression = Expression;
		return Input;
	}

	struct FExpressionInputFixture
	{
		UBlueprint* Blueprint = nullptr;
		UEdGraph* Graph = nullptr;
		UEdGraphNode* InputNode = nullptr;
		// The nodes a new Actor Blueprint's event graph starts with, and the input node.
		TSet<UEdGraphNode*> Initial;

		explicit FExpressionInputFixture(FAutomationTestBase& Test)
		{
			Blueprint = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), GetTransientPackage(),
				MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), FName(TEXT("BP_ExpressionInput"))),
				BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass(), NAME_None);
			if (!Test.TestNotNull(TEXT("the Blueprint"), Blueprint))
			{
				return;
			}
			check(Blueprint);
			FEdGraphPinType RealType;
			RealType.PinCategory = UEdGraphSchema_K2::PC_Real;
			RealType.PinSubCategory = UEdGraphSchema_K2::PC_Double;
			Test.TestTrue(TEXT("the Speed variable is added"), FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("Speed"), RealType));
			FEdGraphPinType BoolType;
			BoolType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
			Test.TestTrue(TEXT("the bFlag variable is added"), FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("bFlag"), BoolType));
			FKismetEditorUtilities::CompileBlueprint(Blueprint);
			Graph = Blueprint->UbergraphPages.IsEmpty() ? nullptr : Blueprint->UbergraphPages[0].Get();
			if (Test.TestNotNull(TEXT("the event graph"), Graph) && Graph)
			{
				FString Error;
				InputNode = UE::BlueprintReferences::CreateNodeFromReference(*Graph, ExpressionInputReference, FVector2D(0.0, 0.0), Error);
				Test.TestNotNull(*FString::Printf(TEXT("the input node (%s)"), *Error), InputNode);
				Initial.Append(Graph->Nodes);
			}
		}

		~FExpressionInputFixture()
		{
			if (Blueprint)
			{
				Blueprint->ClearFlags(RF_Standalone);
			}
		}

		bool IsValid() const { return Blueprint && Graph && InputNode; }

		bool Lower(const FBlueprintDslExpressionBody& Expression, FGraphDslError& Error, TArray<FString>* Warnings = nullptr)
		{
			TArray<FString> Local;
			return LowerExpressionInput(*Graph, *InputNode, InputPin, Expression, Warnings ? *Warnings : Local, Error);
		}

		bool Raise(FBlueprintDslExpressionBody& Expression, FGraphDslError& Error)
		{
			return RaiseExpressionInput(*Graph, *InputNode, InputPin, Expression, Error);
		}

		const UEdGraphPin* Pin() const { return InputNode->FindPin(InputPin, EGPD_Input); }

		// The pin that feeds the input pin, or null when nothing does.
		const UEdGraphPin* Source() const { return Pin()->LinkedTo.IsEmpty() ? nullptr : Pin()->LinkedTo[0]; }

		// Nodes the writes made and kept.
		int32 Added() const { return Graph->Nodes.Num() - Initial.Num(); }
	};
}

BEGIN_DEFINE_SPEC(FBlueprintDslExpressionInputSpec, "GraphDsl.Blueprint.ExpressionInput", BlueprintDslExpressionInputTestScope::TestFlags)
	TUniquePtr<BlueprintDslExpressionInputTestScope::FExpressionInputFixture> Fixture;
	UE::GraphDsl::FGraphDslError Error;

	bool Ready() const { return Fixture.IsValid() && Fixture->IsValid(); }

	// Parses text that the case relies on, and fails the case when it does not parse.
	UE::GraphDsl::FDslForm Parse(const TCHAR* Text);

	// An expression body whose final form is Text.
	UE::GraphDsl::BlueprintDsl::FBlueprintDslExpressionBody Body(const TCHAR* Text);

	// Writes Text to the fixture's input pin, and fails the case when the write is refused.
	bool LowerOk(const TCHAR* Text);

	// Makes a node in the fixture's event graph, and fails the case when it cannot.
	UEdGraphNode* Make(const TCHAR* Reference, double X, double Y);

	// A node in another graph of the same Blueprint.
	UEdGraphNode* MakeForeign();

	// Wires one output pin to one input pin, and fails the case when the schema refuses.
	bool Connect(UEdGraphNode* From, const TCHAR* FromPin, UEdGraphNode* To, const TCHAR* ToPin);

	// Raises Inputs, which all claim to be spelled beforehand, and checks that the call was refused with Code and that no input holds a result.
	void ExpectRaiseRefused(const TCHAR* What, TArray<UE::GraphDsl::BlueprintDsl::FBlueprintDslExpressionInput>& Inputs, FName Code);
END_DEFINE_SPEC(FBlueprintDslExpressionInputSpec)

UE::GraphDsl::FDslForm FBlueprintDslExpressionInputSpec::Parse(const TCHAR* Text)
{
	UE::GraphDsl::FDslForm Form;
	TestTrue(*FString::Printf(TEXT("the text parses: %s"), Text), BlueprintDslExpressionInputTestScope::ParseOne(Text, Form));
	return Form;
}

UE::GraphDsl::BlueprintDsl::FBlueprintDslExpressionBody FBlueprintDslExpressionInputSpec::Body(const TCHAR* Text)
{
	UE::GraphDsl::BlueprintDsl::FBlueprintDslExpressionBody Result;
	Result.Final = Parse(Text);
	return Result;
}

bool FBlueprintDslExpressionInputSpec::LowerOk(const TCHAR* Text)
{
	Error = UE::GraphDsl::FGraphDslError();
	const bool bLowered = Fixture->Lower(Body(Text), Error);
	TestTrue(*FString::Printf(TEXT("the write of %s succeeds (%s)"), Text, *Error.FormatForModel()), bLowered);
	return bLowered;
}

UEdGraphNode* FBlueprintDslExpressionInputSpec::Make(const TCHAR* Reference, double X, double Y)
{
	FString CreateError;
	UEdGraphNode* Node = UE::BlueprintReferences::CreateNodeFromReference(*Fixture->Graph, Reference, FVector2D(X, Y), CreateError);
	TestNotNull(*FString::Printf(TEXT("the node %s (%s)"), Reference, *CreateError), Node);
	return Node;
}

UEdGraphNode* FBlueprintDslExpressionInputSpec::MakeForeign()
{
	UEdGraph* OtherGraph = FBlueprintEditorUtils::CreateNewGraph(Fixture->Blueprint, TEXT("OtherPage"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
	if (!TestNotNull(TEXT("the other graph"), OtherGraph))
	{
		return nullptr;
	}
	FBlueprintEditorUtils::AddUbergraphPage(Fixture->Blueprint, OtherGraph);
	FString CreateError;
	UEdGraphNode* Node = UE::BlueprintReferences::CreateNodeFromReference(*OtherGraph, BlueprintDslExpressionInputTestScope::ExpressionInputReference, FVector2D(0.0, 0.0), CreateError);
	TestNotNull(*FString::Printf(TEXT("the node of the other graph (%s)"), *CreateError), Node);
	return Node;
}

bool FBlueprintDslExpressionInputSpec::Connect(UEdGraphNode* From, const TCHAR* FromPin, UEdGraphNode* To, const TCHAR* ToPin)
{
	UEdGraphPin* Output = From ? From->FindPin(FromPin, EGPD_Output) : nullptr;
	UEdGraphPin* Input = To ? To->FindPin(ToPin, EGPD_Input) : nullptr;
	if (!TestTrue(*FString::Printf(TEXT("the pins %s and %s exist"), FromPin, ToPin), Output != nullptr && Input != nullptr))
	{
		return false;
	}
	return TestTrue(TEXT("the wire is made"), Fixture->Graph->GetSchema()->TryCreateConnection(Output, Input));
}

void FBlueprintDslExpressionInputSpec::ExpectRaiseRefused(const TCHAR* What, TArray<UE::GraphDsl::BlueprintDsl::FBlueprintDslExpressionInput>& Inputs, FName Code)
{
	using namespace BlueprintDslExpressionInputTestScope;

	for (UE::GraphDsl::BlueprintDsl::FBlueprintDslExpressionInput& Input : Inputs)
	{
		Input.bSpelled = true;
	}
	Error = UE::GraphDsl::FGraphDslError();
	TArray<UE::GraphDsl::FDslForm> Binds;
	TestFalse(*FString::Printf(TEXT("%s is refused"), What), UE::GraphDsl::BlueprintDsl::RaiseExpressionInputs(*Fixture->Graph, Inputs, Binds, Error));
	TestEqual(*FString::Printf(TEXT("%s is refused with its own code"), What), CodeOf(Error), Code);
	for (int32 Index = 0; Index < Inputs.Num(); ++Index)
	{
		TestFalse(*FString::Printf(TEXT("%s leaves input %d with no result"), What, Index), Inputs[Index].bSpelled);
	}
	TestTrue(*FString::Printf(TEXT("%s gives no binds"), What), Binds.IsEmpty());
}

void FBlueprintDslExpressionInputSpec::Define()
{
	using namespace BlueprintDslExpressionInputTestScope;

	BeforeEach([this]()
	{
		Fixture = MakeUnique<FExpressionInputFixture>(*this);
		Error = FGraphDslError();
	});

	AfterEach([this]()
	{
		Fixture.Reset();
	});

	Describe("lowering", [this]()
	{
		It("wires an expression that compiles", [this]()
		{
			if (!Ready()) { return; }
			if (LowerOk(TEXT("(and (> (`self.Speed`) 5.0) (`self.bFlag`))")))
			{
				TestFalse(TEXT("the input pin is wired"), Fixture->Pin()->LinkedTo.IsEmpty());
				// The compiler drops a pure node that no executed node reads, so an event runs a branch that reads the input node.
				FGraphNodeCreator<UK2Node_CustomEvent> EventCreator(*Fixture->Graph);
				UK2Node_CustomEvent* Event = EventCreator.CreateNode();
				Event->CustomFunctionName = TEXT("ReadInput");
				EventCreator.Finalize();
				FGraphNodeCreator<UK2Node_IfThenElse> BranchCreator(*Fixture->Graph);
				UK2Node_IfThenElse* Branch = BranchCreator.CreateNode();
				BranchCreator.Finalize();
				if (Connect(Event, TEXT("then"), Branch, TEXT("execute")) && Connect(Fixture->InputNode, TEXT("ReturnValue"), Branch, TEXT("Condition")))
				{
					FKismetEditorUtilities::CompileBlueprint(Fixture->Blueprint);
					TestTrue(TEXT("the Blueprint compiles"), Fixture->Blueprint->Status != BS_Error);
				}
			}
		});

		It("reads back the same text after a second write", [this]()
		{
			if (!Ready()) { return; }
			if (!LowerOk(TEXT("(and (> (`self.Speed`) 5.0) (`self.bFlag`))")))
			{
				return;
			}
			FBlueprintDslExpressionBody Raised;
			if (!TestTrue(*FString::Printf(TEXT("the read succeeds (%s)"), *Error.FormatForModel()), Fixture->Raise(Raised, Error)))
			{
				return;
			}
			const int32 NodesBefore = Fixture->Added();
			if (!TestTrue(*FString::Printf(TEXT("the canonical text writes again (%s)"), *Error.FormatForModel()), Fixture->Lower(Raised, Error)))
			{
				return;
			}
			FBlueprintDslExpressionBody Again;
			if (TestTrue(TEXT("and reads again"), Fixture->Raise(Again, Error)))
			{
				TestEqual(TEXT("the text is stable under a second write"), Spell(Again), Spell(Raised));
			}
			TestEqual(TEXT("a rewrite leaves the same number of nodes"), Fixture->Added(), NodesBefore);
		});

		It("places the new nodes to the left of the input node", [this]()
		{
			if (!Ready()) { return; }
			if (!LowerOk(TEXT("(and (> (`self.Speed`) 5.0) (`self.bFlag`))")))
			{
				return;
			}
			TestTrue(TEXT("the write made nodes"), Fixture->Added() > 0);
			for (UEdGraphNode* Node : Fixture->Graph->Nodes)
			{
				if (!Fixture->Initial.Contains(Node))
				{
					TestTrue(*FString::Printf(TEXT("%s is left of the input node"), *Node->GetName()), Node->NodePosX < Fixture->InputNode->NodePosX);
				}
			}
		});

		It("keeps a parked node that the input never read", [this]()
		{
			if (!Ready()) { return; }
			if (!LowerOk(TEXT("(and (> (`self.Speed`) 5.0) (`self.bFlag`))")))
			{
				return;
			}
			UEdGraphNode* Parked = Make(ExpressionInputReference, 0.0, 400.0);
			if (!TestNotNull(TEXT("the parked node"), Parked) || !LowerOk(TEXT("(`self.bFlag`)")))
			{
				return;
			}
			TestTrue(TEXT("the parked node is kept"), Fixture->Graph->Nodes.Contains(Parked));
			// The parked node and the one variable read; the comparison and the and node are gone.
			TestEqual(TEXT("the old expression's nodes are deleted"), Fixture->Added(), 2);
		});

		It("replaces a wired expression with a literal", [this]()
		{
			if (!Ready()) { return; }
			if (!LowerOk(TEXT("(and (`self.bFlag`) (`self.bFlag`))")) || !TestFalse(TEXT("the pin is wired first"), Fixture->Pin()->LinkedTo.IsEmpty()))
			{
				return;
			}
			if (LowerOk(TEXT("true")))
			{
				TestTrue(TEXT("the input pin holds no link"), Fixture->Pin()->LinkedTo.IsEmpty());
				TestEqual(TEXT("and holds the literal"), Fixture->Pin()->DefaultValue, FString(TEXT("true")));
				TestEqual(TEXT("no node is left"), Fixture->Added(), 0);
			}
		});

		It("binds a shared sub-expression once", [this]()
		{
			if (!Ready()) { return; }
			FBlueprintDslExpressionBody Shared;
			FDslForm Bind = Parse(TEXT("(bind greater (> (`self.Speed`) 1.0))"));
			Shared.Binds.Add(Bind);
			Shared.Final = Parse(TEXT("(and greater (not greater))"));
			if (!TestTrue(*FString::Printf(TEXT("a bind writes (%s)"), *Error.FormatForModel()), Fixture->Lower(Shared, Error)))
			{
				return;
			}
			FBlueprintDslExpressionBody Raised;
			if (TestTrue(*FString::Printf(TEXT("and reads (%s)"), *Error.FormatForModel()), Fixture->Raise(Raised, Error)))
			{
				TestEqual(TEXT("the shared comparison is one bind"), Raised.Binds.Num(), 1);
			}
		});

		It("resolves self, so a call on this object writes", [this]()
		{
			if (!Ready()) { return; }
			LowerOk(TEXT("(`KismetSystemLibrary.IsValid` self)"));
		});

		It("only clears an input that has no expression", [this]()
		{
			if (!Ready()) { return; }
			if (!LowerOk(TEXT("(and (`self.bFlag`) (`self.bFlag`))")) || !TestFalse(TEXT("the pin is fed first"), Fixture->Pin()->LinkedTo.IsEmpty()))
			{
				return;
			}
			const int32 NodesWhileFed = Fixture->Graph->Nodes.Num();
			TArray<FBlueprintDslExpressionInput> Clear;
			Clear.Add(FBlueprintDslExpressionInput{ Fixture->InputNode, InputPin, FDslForm(), false });
			TArray<FString> Warnings;
			if (TestTrue(*FString::Printf(TEXT("a clear writes (%s)"), *Error.FormatForModel()), LowerExpressionInputs(*Fixture->Graph, Clear, TArray<FDslForm>(), Warnings, Error)))
			{
				TestTrue(TEXT("the pin is no longer fed"), Fixture->Pin()->LinkedTo.IsEmpty());
				TestTrue(TEXT("and the nodes that fed it are gone"), Fixture->Graph->Nodes.Num() < NodesWhileFed);
			}
		});

		It("leaves an input that is not in the call untouched", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Other = Make(ExpressionInputReference, 600.0, 300.0);
			if (!TestNotNull(TEXT("the other node"), Other))
			{
				return;
			}
			TArray<FBlueprintDslExpressionInput> Both;
			Both.Add(MakeInput(Fixture->InputNode, InputPin, Parse(TEXT("(`self.bFlag`)"))));
			Both.Add(MakeInput(Other, InputPin, Parse(TEXT("(`self.bFlag`)"))));
			TArray<FString> Warnings;
			if (!TestTrue(*FString::Printf(TEXT("both inputs write (%s)"), *Error.FormatForModel()), LowerExpressionInputs(*Fixture->Graph, Both, TArray<FDslForm>(), Warnings, Error)))
			{
				return;
			}
			const UEdGraphPin* SourceBefore = Fixture->Source();
			const int32 NodesBefore = Fixture->Graph->Nodes.Num();
			if (!TestNotNull(TEXT("the input node is fed"), SourceBefore))
			{
				return;
			}

			TArray<FBlueprintDslExpressionInput> OnlyOther;
			OnlyOther.Add(MakeInput(Other, InputPin, Parse(TEXT("true"))));
			TestTrue(*FString::Printf(TEXT("the second input writes alone (%s)"), *Error.FormatForModel()), LowerExpressionInputs(*Fixture->Graph, OnlyOther, TArray<FDslForm>(), Warnings, Error));
			TestTrue(TEXT("the input that was left out keeps its source"), Fixture->Source() == SourceBefore);
			TestTrue(TEXT("and keeps its node"), Fixture->Graph->Nodes.Contains(SourceBefore->GetOwningNode()));
			TestTrue(TEXT("the input that was written holds the literal"), Other->FindPin(InputPin, EGPD_Input)->LinkedTo.IsEmpty() && Other->FindPin(InputPin, EGPD_Input)->DefaultValue == TEXT("true"));
			TestEqual(TEXT("only the replaced expression's node went"), Fixture->Graph->Nodes.Num(), NodesBefore - 1);
		});

		It("leaves the other wired inputs of the node alone", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* And = Make(TEXT("KismetMathLibrary.BooleanAND"), 600.0, 0.0);
			UEdGraphNode* Flag = Make(TEXT("self.bFlag"), 300.0, 0.0);
			if (And == nullptr || Flag == nullptr)
			{
				AddError(TEXT("the nodes are not made"));
				return;
			}
			if (!Connect(Flag, TEXT("bFlag"), And, TEXT("B")))
			{
				return;
			}
			TArray<FString> Warnings;
			TestTrue(*FString::Printf(TEXT("an input with another wired input writes (%s)"), *Error.FormatForModel()),
				LowerExpressionInput(*Fixture->Graph, *And, TEXT("A"), Body(TEXT("true")), Warnings, Error));
			TestFalse(TEXT("the other input is still wired"), And->FindPin(TEXT("B"), EGPD_Input)->LinkedTo.IsEmpty());
			FBlueprintDslExpressionBody Read;
			TestTrue(*FString::Printf(TEXT("and the written input reads (%s)"), *Error.FormatForModel()), RaiseExpressionInput(*Fixture->Graph, *And, TEXT("A"), Read, Error));
		});

		It("writes two inputs together and reads them with one shared bind", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Other = Make(ExpressionInputReference, 600.0, 300.0);
			if (!TestNotNull(TEXT("the other node"), Other))
			{
				return;
			}
			TArray<FBlueprintDslExpressionInput> ExpressionInputs;
			ExpressionInputs.Add(MakeInput(Other, InputPin, Parse(TEXT("cmp"))));
			ExpressionInputs.Add(MakeInput(Fixture->InputNode, InputPin, Parse(TEXT("(not cmp)"))));
			TArray<FString> Warnings;
			if (!TestTrue(*FString::Printf(TEXT("two inputs write together (%s)"), *Error.FormatForModel()),
				LowerExpressionInputs(*Fixture->Graph, ExpressionInputs, { Parse(TEXT("(bind cmp (> (`self.Speed`) 1.0))")) }, Warnings, Error)))
			{
				return;
			}
			TArray<FBlueprintDslExpressionInput> Raised;
			Raised.Add(MakeInput(Other, InputPin));
			Raised.Add(MakeInput(Fixture->InputNode, InputPin));
			TArray<FDslForm> Binds;
			if (TestTrue(*FString::Printf(TEXT("and read together (%s)"), *Error.FormatForModel()), RaiseExpressionInputs(*Fixture->Graph, Raised, Binds, Error)))
			{
				TestEqual(TEXT("the shared comparison is bound once"), Binds.Num(), 1);
				TestTrue(TEXT("the first input reports its own result"), Raised[0].bSpelled && Raised[0].Error.Items.IsEmpty());
				TestTrue(TEXT("and the second input reports its own result"), Raised[1].bSpelled && Raised[1].Error.Items.IsEmpty());
			}
		});
	});

	Describe("lowering refusals", [this]()
	{
		It("refuses an unknown variable and puts the old expression back", [this]()
		{
			if (!Ready() || !LowerOk(TEXT("(`self.bFlag`)")))
			{
				return;
			}
			const int32 NodesBefore = Fixture->Graph->Nodes.Num();
			const UEdGraphPin* SourceBefore = Fixture->Source();
			if (!TestNotNull(TEXT("the pin is fed first"), SourceBefore))
			{
				return;
			}
			Error = FGraphDslError();
			TestFalse(TEXT("an unknown variable is refused"), Fixture->Lower(Body(TEXT("(and (`self.NoSuchVariable`) (`self.bFlag`))")), Error));
			const FName Code = CodeOf(Error);
			TestTrue(*FString::Printf(TEXT("with a node-creation code (got %s)"), *Code.ToString()),
				Code == FName(BlueprintDsl::ErrorCodes::NodeCreateFailed) || Code == FName(BlueprintDsl::ErrorCodes::UnresolvedNodeType));
			TestEqual(TEXT("the graph keeps its nodes"), Fixture->Graph->Nodes.Num(), NodesBefore);
			TestTrue(TEXT("and the old expression is wired in again"), Fixture->Source() == SourceBefore);
		});

		It("refuses a statement before the expression", [this]()
		{
			if (!Ready() || !LowerOk(TEXT("true")))
			{
				return;
			}
			const int32 NodesBefore = Fixture->Graph->Nodes.Num();
			FBlueprintDslExpressionBody Statement;
			Statement.Binds.Add(Parse(TEXT("(set `self.bFlag` true)")));
			Statement.Final = Parse(TEXT("false"));
			Error = FGraphDslError();
			TestFalse(TEXT("only binds may come before the expression"), Fixture->Lower(Statement, Error));
			TestEqual(TEXT("the refusal has the bad-bind code"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::ExpressionInputBadBind));
			TestEqual(TEXT("the graph keeps its nodes"), Fixture->Graph->Nodes.Num(), NodesBefore);
			TestEqual(TEXT("and the input keeps its default"), Fixture->Pin()->DefaultValue, FString(TEXT("true")));
		});

		It("refuses a read of an execution chain", [this]()
		{
			if (!Ready() || !LowerOk(TEXT("true")))
			{
				return;
			}
			Error = FGraphDslError();
			TestFalse(TEXT("a stale read is refused"), Fixture->Lower(Body(TEXT("(stale x1)")), Error));
			TestEqual(TEXT("the refusal has the bad-bind code"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::ExpressionInputBadBind));
		});

		It("refuses a timeline that is already in the graph", [this]()
		{
			if (!Ready() || !LowerOk(TEXT("true")))
			{
				return;
			}
			Error = FGraphDslError();
			TestFalse(TEXT("a timeline is refused"), Fixture->Lower(Body(TEXT("(`Timeline|Foo`)")), Error));
			TestEqual(TEXT("with the impure code"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::ExpressionInputImpure));
			TestEqual(TEXT("and the input keeps its default"), Fixture->Pin()->DefaultValue, FString(TEXT("true")));
		});

		It("refuses an impure bind and keeps the old default", [this]()
		{
			if (!Ready() || !LowerOk(TEXT("true")))
			{
				return;
			}
			const int32 NodesBefore = Fixture->Graph->Nodes.Num();
			FBlueprintDslExpressionBody Impure;
			Impure.Binds.Add(Parse(TEXT("(bind printed (`KismetSystemLibrary.PrintString` \"hi\"))")));
			Impure.Final = Parse(TEXT("false"));
			Error = FGraphDslError();
			TestFalse(TEXT("an impure bind is refused"), Fixture->Lower(Impure, Error));
			TestEqual(TEXT("the refusal names the node that has execution pins"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::ExecNodeAsValue));
			TestEqual(TEXT("the graph keeps its nodes"), Fixture->Graph->Nodes.Num(), NodesBefore);
			TestEqual(TEXT("and the input keeps its default"), Fixture->Pin()->DefaultValue, FString(TEXT("true")));
		});

		It("restores the old wiring when an impure bind is refused", [this]()
		{
			if (!Ready() || !LowerOk(TEXT("(and (`self.bFlag`) (`self.bFlag`))")))
			{
				return;
			}
			const UEdGraphPin* SourceBefore = Fixture->Source();
			const int32 NodesBefore = Fixture->Graph->Nodes.Num();
			if (!TestNotNull(TEXT("the pin is fed first"), SourceBefore))
			{
				return;
			}
			FBlueprintDslExpressionBody Impure;
			Impure.Binds.Add(Parse(TEXT("(bind printed (`KismetSystemLibrary.PrintString` \"hi\"))")));
			Impure.Final = Parse(TEXT("false"));
			Error = FGraphDslError();
			TestFalse(TEXT("an impure bind is refused"), Fixture->Lower(Impure, Error));
			TestEqual(TEXT("the refusal names the node that has execution pins"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::ExecNodeAsValue));
			TestEqual(TEXT("the graph keeps its nodes"), Fixture->Graph->Nodes.Num(), NodesBefore);
			TestTrue(TEXT("and the old expression feeds the pin again"), Fixture->Source() == SourceBefore);
		});

		It("refuses an input that names no node", [this]()
		{
			if (!Ready()) { return; }
			const int32 NodesBefore = Fixture->Graph->Nodes.Num();
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(nullptr, InputPin, Parse(TEXT("true"))));
			TArray<FString> Warnings;
			TestFalse(TEXT("a null node is refused"), LowerExpressionInputs(*Fixture->Graph, Inputs, TArray<FDslForm>(), Warnings, Error));
			TestEqual(TEXT("with the not-in-graph code"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::ExpressionInputNotInGraph));
			TestEqual(TEXT("and the graph keeps its nodes"), Fixture->Graph->Nodes.Num(), NodesBefore);
		});

		It("refuses a node of another graph", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Foreign = MakeForeign();
			if (!TestNotNull(TEXT("the foreign node"), Foreign))
			{
				return;
			}
			TArray<FString> Warnings;
			TestFalse(TEXT("a node of another graph is refused"), LowerExpressionInput(*Fixture->Graph, *Foreign, InputPin, Body(TEXT("true")), Warnings, Error));
			TestEqual(TEXT("with the not-in-graph code"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::ExpressionInputNotInGraph));
			TestTrue(TEXT("and the foreign pin is not fed"), Foreign->FindPin(InputPin, EGPD_Input)->LinkedTo.IsEmpty());
		});

		It("refuses a node with execution pins", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Branch = Make(TEXT("|IfThenElse"), 300.0, 0.0);
			if (!TestNotNull(TEXT("the branch node"), Branch))
			{
				return;
			}
			TArray<FString> Warnings;
			TestFalse(TEXT("a node with execution pins cannot hold an expression input"), LowerExpressionInput(*Fixture->Graph, *Branch, TEXT("Condition"), Body(TEXT("true")), Warnings, Error));
			TestEqual(TEXT("with the has-exec-pins code"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::ExpressionInputHasExecPins));
		});

		It("refuses an unknown input pin and names the pins", [this]()
		{
			if (!Ready()) { return; }
			TArray<FString> Warnings;
			TestFalse(TEXT("an unknown input pin is refused"), LowerExpressionInput(*Fixture->Graph, *Fixture->InputNode, TEXT("Nope"), Body(TEXT("true")), Warnings, Error));
			TestEqual(TEXT("with the pin-missing code"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::ExpressionInputPinMissing));
			TestTrue(TEXT("and the message lists the pin the node has"), !Error.Items.IsEmpty() && Error.Items[0].Message.Contains(TEXT("inputs are: A.")));
		});
	});

	Describe("raising", [this]()
	{
		It("leaves the node count and the wiring unchanged", [this]()
		{
			if (!Ready() || !LowerOk(TEXT("(and (> (`self.Speed`) 5.0) (`self.bFlag`))")))
			{
				return;
			}
			const int32 NodesBefore = Fixture->Graph->Nodes.Num();
			const UEdGraphPin* SourceBefore = Fixture->Source();
			FBlueprintDslExpressionBody Raised;
			TestTrue(*FString::Printf(TEXT("the read succeeds (%s)"), *Error.FormatForModel()), Fixture->Raise(Raised, Error));
			TestEqual(TEXT("the graph has the same number of nodes"), Fixture->Graph->Nodes.Num(), NodesBefore);
			TestTrue(TEXT("and the pin has the same source"), Fixture->Source() == SourceBefore);
		});

		It("reports an unspellable input on its own and still spells the others", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Shared = Make(ExpressionInputReference, 600.0, 300.0);
			UEdGraphNode* Bad = Make(ExpressionInputReference, 600.0, 600.0);
			// An impure node whose result feeds a pin has no spelling, because nothing binds it.
			UEdGraphNode* Impure = Make(TEXT("GameplayStatics.SaveGameToSlot"), 300.0, 600.0);
			if (!TestTrue(TEXT("the nodes are made"), Shared != nullptr && Bad != nullptr && Impure != nullptr))
			{
				return;
			}
			TArray<FBlueprintDslExpressionInput> Written;
			Written.Add(MakeInput(Shared, InputPin, Parse(TEXT("cmp"))));
			Written.Add(MakeInput(Fixture->InputNode, InputPin, Parse(TEXT("(not cmp)"))));
			TArray<FString> Warnings;
			if (!TestTrue(*FString::Printf(TEXT("the spellable inputs write (%s)"), *Error.FormatForModel()),
				LowerExpressionInputs(*Fixture->Graph, Written, { Parse(TEXT("(bind cmp (> (`self.Speed`) 1.0))")) }, Warnings, Error))
				|| !Connect(Impure, TEXT("ReturnValue"), Bad, InputPin))
			{
				return;
			}

			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(Bad, InputPin));
			Inputs.Add(MakeInput(Shared, InputPin));
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin));
			Error = FGraphDslError();
			TArray<FDslForm> Binds;
			TestFalse(TEXT("the call fails when one input cannot be spelled"), RaiseExpressionInputs(*Fixture->Graph, Inputs, Binds, Error));
			TestEqual(TEXT("the call error is the first failure"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::StaleUnbound));

			TestFalse(TEXT("the unspellable input is not spelled"), Inputs[0].bSpelled);
			TestEqual(TEXT("and carries its own error"), CodeOf(Inputs[0].Error), FName(BlueprintDsl::ErrorCodes::StaleUnbound));
			TestTrue(TEXT("the first spellable input is spelled with no error"), Inputs[1].bSpelled && Inputs[1].Error.Items.IsEmpty());
			TestTrue(TEXT("the second spellable input is spelled with no error"), Inputs[2].bSpelled && Inputs[2].Error.Items.IsEmpty());
			TestTrue(TEXT("and the input that reads the shared bind reads it as a name"), Inputs[1].Expression.Kind == EDslFormKind::Symbol);
			TestEqual(TEXT("the binds hold what the spellable inputs share"), Binds.Num(), 1);
		});

		It("refuses an input that names no node", [this]()
		{
			if (!Ready()) { return; }
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(nullptr, InputPin));
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin));
			ExpectRaiseRefused(TEXT("a null node"), Inputs, BlueprintDsl::ErrorCodes::ExpressionInputNotInGraph);
		});

		It("refuses a node of another graph", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Foreign = MakeForeign();
			if (!TestNotNull(TEXT("the foreign node"), Foreign))
			{
				return;
			}
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(Foreign, InputPin));
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin));
			ExpectRaiseRefused(TEXT("a node of another graph"), Inputs, BlueprintDsl::ErrorCodes::ExpressionInputNotInGraph);
		});

		It("refuses a node with execution pins", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Branch = Make(TEXT("|IfThenElse"), 300.0, 0.0);
			if (!TestNotNull(TEXT("the branch node"), Branch))
			{
				return;
			}
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(Branch, TEXT("Condition")));
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin));
			ExpectRaiseRefused(TEXT("a node with execution pins"), Inputs, BlueprintDsl::ErrorCodes::ExpressionInputHasExecPins);
		});

		It("refuses an unknown input pin", [this]()
		{
			if (!Ready()) { return; }
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(Fixture->InputNode, TEXT("Nope")));
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin));
			ExpectRaiseRefused(TEXT("an unknown pin"), Inputs, BlueprintDsl::ErrorCodes::ExpressionInputPinMissing);
		});
	});

	Describe("parameters", [this]()
	{
		It("reads an output as its name and does not bind it", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Flag = Make(TEXT("self.bFlag"), 300.0, 0.0);
			UEdGraphNode* Other = Make(ExpressionInputReference, 600.0, 300.0);
			if (!TestTrue(TEXT("the nodes are made"), Flag != nullptr && Other != nullptr)
				|| !Connect(Flag, TEXT("bFlag"), Fixture->InputNode, InputPin) || !Connect(Flag, TEXT("bFlag"), Other, InputPin))
			{
				return;
			}
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin));
			Inputs.Add(MakeInput(Other, InputPin));
			TArray<FBlueprintDslExpressionParameter> Parameters;
			Parameters.Add(FBlueprintDslExpressionParameter{ Flag, TEXT("bFlag"), TEXT("flag") });
			TArray<FDslForm> Binds;
			if (TestTrue(*FString::Printf(TEXT("the read succeeds (%s)"), *Error.FormatForModel()), RaiseExpressionInputs(*Fixture->Graph, Inputs, Binds, Error, Parameters)))
			{
				TestTrue(TEXT("the first input reads as the name"), IsSymbol(Inputs[0].Expression, TEXT("flag")));
				TestTrue(TEXT("the second input reads as the name"), IsSymbol(Inputs[1].Expression, TEXT("flag")));
				TestTrue(TEXT("and the name is not bound"), Binds.IsEmpty());
			}
		});

		It("wires a name to its output pin", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Flag = Make(TEXT("self.bFlag"), 300.0, 0.0);
			if (!TestNotNull(TEXT("the flag node"), Flag))
			{
				return;
			}
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin, Parse(TEXT("flag"))));
			TArray<FBlueprintDslExpressionParameter> Parameters;
			Parameters.Add(FBlueprintDslExpressionParameter{ Flag, TEXT("bFlag"), TEXT("flag") });
			TArray<FString> Warnings;
			if (TestTrue(*FString::Printf(TEXT("the write succeeds (%s)"), *Error.FormatForModel()),
				LowerExpressionInputs(*Fixture->Graph, Inputs, TArray<FDslForm>(), Warnings, Error, Parameters)))
			{
				TestTrue(TEXT("the input pin is fed by the output pin"), Fixture->Source() == Flag->FindPin(TEXT("bFlag"), EGPD_Output));
				TestTrue(TEXT("and the node of the output is kept"), Fixture->Graph->Nodes.Contains(Flag));
			}
		});

		It("reads and writes a name through the one-pin helpers", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Flag = Make(TEXT("self.bFlag"), 300.0, 0.0);
			if (!TestNotNull(TEXT("the flag node"), Flag))
			{
				return;
			}
			TArray<FBlueprintDslExpressionParameter> Parameters;
			Parameters.Add(FBlueprintDslExpressionParameter{ Flag, TEXT("bFlag"), TEXT("flag") });
			TArray<FString> Warnings;
			if (!TestTrue(*FString::Printf(TEXT("the write succeeds (%s)"), *Error.FormatForModel()),
				LowerExpressionInput(*Fixture->Graph, *Fixture->InputNode, InputPin, Body(TEXT("flag")), Warnings, Error, Parameters)))
			{
				return;
			}
			TestTrue(TEXT("the input pin is fed by the output pin"), Fixture->Source() == Flag->FindPin(TEXT("bFlag"), EGPD_Output));
			FBlueprintDslExpressionBody Read;
			if (TestTrue(*FString::Printf(TEXT("the read succeeds (%s)"), *Error.FormatForModel()),
				RaiseExpressionInput(*Fixture->Graph, *Fixture->InputNode, InputPin, Read, Error, Parameters)))
			{
				TestTrue(TEXT("and reads the name"), IsSymbol(Read.Final, TEXT("flag")));
			}
		});

		It("takes back a link to an existing node when a later input fails", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Flag = Make(TEXT("self.bFlag"), 300.0, 0.0);
			UEdGraphNode* Other = Make(ExpressionInputReference, 600.0, 300.0);
			if (!TestTrue(TEXT("the nodes are made"), Flag != nullptr && Other != nullptr))
			{
				return;
			}
			const int32 NodesBefore = Fixture->Graph->Nodes.Num();
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin, Parse(TEXT("flag"))));
			Inputs.Add(MakeInput(Other, InputPin, Parse(TEXT("(`NoSuchLibrary.NoSuchFunction` 1)"))));
			TArray<FBlueprintDslExpressionParameter> Parameters;
			Parameters.Add(FBlueprintDslExpressionParameter{ Flag, TEXT("bFlag"), TEXT("flag") });
			TArray<FString> Warnings;
			Error = FGraphDslError();
			TestFalse(TEXT("the write is refused"), LowerExpressionInputs(*Fixture->Graph, Inputs, TArray<FDslForm>(), Warnings, Error, Parameters));
			TestTrue(TEXT("the first input is not left fed by the existing node"), Fixture->Pin()->LinkedTo.IsEmpty());
			TestEqual(TEXT("the graph keeps its nodes"), Fixture->Graph->Nodes.Num(), NodesBefore);
		});

		It("refuses the write and rolls back when an earlier claim takes the pin of a later input away", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Other = Make(ExpressionInputReference, 600.0, 300.0);
			if (!TestNotNull(TEXT("the node is made"), Other))
			{
				return;
			}
			const int32 NodesBefore = Fixture->Graph->Nodes.Num();
			int32 Restored = 0;
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin, Parse(TEXT("true"))));
			Inputs.Add(MakeInput(Other, InputPin, Parse(TEXT("true"))));
			Inputs[0].ClaimPin = [Other, &Restored]()
			{
				// Takes the pin of the other input away, as a node that rebuilds its pins can.
				Other->RemovePin(Other->FindPin(InputPin, EGPD_Input));
				return TFunction<void()>([&Restored]() { ++Restored; });
			};
			TArray<FString> Warnings;
			Error = FGraphDslError();
			TestFalse(TEXT("the write is refused"), LowerExpressionInputs(*Fixture->Graph, Inputs, TArray<FDslForm>(), Warnings, Error));
			TestEqual(TEXT("with the pin-missing code"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::ExpressionInputPinMissing));
			TestEqual(TEXT("and the claim was put back once"), Restored, 1);
			TestTrue(TEXT("a warning says the pin could not be put back"), Warnings.ContainsByPredicate([](const FString& Warning)
			{
				return Warning.Contains(TEXT("were not put back"));
			}));
			TestTrue(TEXT("the first input is not left fed"), Fixture->Pin()->LinkedTo.IsEmpty());
			TestEqual(TEXT("the graph keeps its nodes"), Fixture->Graph->Nodes.Num(), NodesBefore);
		});

		It("keeps a node it wrote an input on when another input of the call fed it", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Feeder = Make(ExpressionInputReference, 300.0, 0.0);
			if (!TestNotNull(TEXT("the feeding node"), Feeder) || !Connect(Feeder, TEXT("ReturnValue"), Fixture->InputNode, InputPin))
			{
				return;
			}
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin, Parse(TEXT("true"))));
			Inputs.Add(MakeInput(Feeder, InputPin, Parse(TEXT("true"))));
			TArray<FString> Warnings;
			if (TestTrue(*FString::Printf(TEXT("both inputs write (%s)"), *Error.FormatForModel()),
				LowerExpressionInputs(*Fixture->Graph, Inputs, TArray<FDslForm>(), Warnings, Error)))
			{
				TestTrue(TEXT("the node that fed the first input is kept"), Fixture->Graph->Nodes.Contains(Feeder));
				TestTrue(TEXT("the first input holds the literal"), Fixture->Pin()->LinkedTo.IsEmpty() && Fixture->Pin()->DefaultValue == TEXT("true"));
				TestEqual(TEXT("and so does the second"), Feeder->FindPin(InputPin, EGPD_Input)->DefaultValue, FString(TEXT("true")));
			}
		});

		It("refuses two inputs that name the same pin", [this]()
		{
			if (!Ready()) { return; }
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin, Parse(TEXT("true"))));
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin, Parse(TEXT("false"))));
			const FString DefaultBefore = Fixture->Pin()->DefaultValue;
			TArray<FString> Warnings;
			Error = FGraphDslError();
			TestFalse(TEXT("the write is refused"), LowerExpressionInputs(*Fixture->Graph, Inputs, TArray<FDslForm>(), Warnings, Error));
			TestEqual(TEXT("with the duplicate code"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::ExpressionInputDuplicate));
			TestTrue(TEXT("and the input keeps its default"), Fixture->Pin()->LinkedTo.IsEmpty() && Fixture->Pin()->DefaultValue == DefaultBefore);
		});

		It("refuses two parameters of one name", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Flag = Make(TEXT("self.bFlag"), 300.0, 0.0);
			if (!TestNotNull(TEXT("the node is made"), Flag))
			{
				return;
			}
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin, Parse(TEXT("flag"))));
			TArray<FBlueprintDslExpressionParameter> Parameters;
			Parameters.Add(FBlueprintDslExpressionParameter{ Flag, TEXT("bFlag"), TEXT("flag") });
			Parameters.Add(FBlueprintDslExpressionParameter{ Flag, TEXT("bFlag"), TEXT("flag") });
			TArray<FString> Warnings;
			Error = FGraphDslError();
			TestFalse(TEXT("the write is refused"), LowerExpressionInputs(*Fixture->Graph, Inputs, TArray<FDslForm>(), Warnings, Error, Parameters));
			TestEqual(TEXT("with the duplicate code"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::ExpressionInputDuplicate));
			TestTrue(TEXT("and the input is not fed"), Fixture->Pin()->LinkedTo.IsEmpty());
		});

		It("refuses a parameter name that the text reads as something else", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Flag = Make(TEXT("self.bFlag"), 300.0, 0.0);
			if (!TestNotNull(TEXT("the node is made"), Flag))
			{
				return;
			}
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin, Parse(TEXT("true"))));
			for (const TCHAR* Name : { TEXT("_"), TEXT(""), TEXT("self"), TEXT("null"), TEXT("true"), TEXT("false"), TEXT(":key") })
			{
				TArray<FBlueprintDslExpressionParameter> Parameters;
				Parameters.Add(FBlueprintDslExpressionParameter{ Flag, TEXT("bFlag"), Name });
				TArray<FString> Warnings;
				Error = FGraphDslError();
				TestFalse(TEXT("a lower is refused"), LowerExpressionInputs(*Fixture->Graph, Inputs, TArray<FDslForm>(), Warnings, Error, Parameters));
				TestEqual(TEXT("with the parameter code"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::ExpressionInputBadParameter));
				TArray<FDslForm> Binds;
				Error = FGraphDslError();
				TestFalse(TEXT("a raise is refused"), RaiseExpressionInputs(*Fixture->Graph, Inputs, Binds, Error, Parameters));
				TestEqual(TEXT("with the parameter code"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::ExpressionInputBadParameter));
			}
		});

		It("refuses a parameter that names no node", [this]()
		{
			if (!Ready()) { return; }
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin, Parse(TEXT("true"))));
			TArray<FBlueprintDslExpressionParameter> Parameters;
			Parameters.Add(FBlueprintDslExpressionParameter{ nullptr, TEXT("x"), TEXT("p") });
			TArray<FString> Warnings;
			Error = FGraphDslError();
			TestFalse(TEXT("a lower is refused"), LowerExpressionInputs(*Fixture->Graph, Inputs, TArray<FDslForm>(), Warnings, Error, Parameters));
			TestFalse(TEXT("with a reason"), Error.Items.IsEmpty());
			TArray<FDslForm> Binds;
			Error = FGraphDslError();
			TestFalse(TEXT("a raise is refused"), RaiseExpressionInputs(*Fixture->Graph, Inputs, Binds, Error, Parameters));
			TestFalse(TEXT("with a reason as well"), Error.Items.IsEmpty());
		});

		It("refuses a parameter node of another graph when it raises", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Foreign = MakeForeign();
			if (!TestNotNull(TEXT("the foreign node"), Foreign))
			{
				return;
			}
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin));
			TArray<FBlueprintDslExpressionParameter> Parameters;
			Parameters.Add(FBlueprintDslExpressionParameter{ Foreign, TEXT("ReturnValue"), TEXT("far") });
			TArray<FDslForm> Binds;
			Error = FGraphDslError();
			TestFalse(TEXT("a raise is refused"), RaiseExpressionInputs(*Fixture->Graph, Inputs, Binds, Error, Parameters));
			TestEqual(TEXT("with the not-in-graph code"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::ExpressionInputNotInGraph));
		});

		It("refuses a parameter on a reroute", [this]()
		{
			if (!Ready()) { return; }
			FGraphNodeCreator<UK2Node_Knot> Creator(*Fixture->Graph);
			UK2Node_Knot* Knot = Creator.CreateNode();
			Creator.Finalize();
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin, Parse(TEXT("true"))));
			TArray<FBlueprintDslExpressionParameter> Parameters;
			Parameters.Add(FBlueprintDslExpressionParameter{ Knot, TEXT("OutputPin"), TEXT("r") });
			TArray<FString> Warnings;
			Error = FGraphDslError();
			TestFalse(TEXT("a lower is refused"), LowerExpressionInputs(*Fixture->Graph, Inputs, TArray<FDslForm>(), Warnings, Error, Parameters));
			TestEqual(TEXT("with the parameter code"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::ExpressionInputBadParameter));
		});

		It("lets the caller take a pin before the write and restore it when the write is refused", [this]()
		{
			if (!Ready()) { return; }
			int32 Claimed = 0;
			int32 Restored = 0;
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin, Parse(TEXT("false"))));
			Inputs[0].ClaimPin = [&Claimed, &Restored]()
			{
				++Claimed;
				return TFunction<void()>([&Restored]() { ++Restored; });
			};
			TArray<FDslForm> Impure;
			Impure.Add(Parse(TEXT("(bind printed (`KismetSystemLibrary.PrintString` \"hi\"))")));
			TArray<FString> Warnings;
			Error = FGraphDslError();
			TestFalse(TEXT("an impure bind is refused"), LowerExpressionInputs(*Fixture->Graph, Inputs, Impure, Warnings, Error));
			TestEqual(TEXT("the pin was claimed once"), Claimed, 1);
			TestEqual(TEXT("and restored once"), Restored, 1);
			Claimed = 0;
			Restored = 0;
			Error = FGraphDslError();
			TestTrue(TEXT("a plain write succeeds"), LowerExpressionInputs(*Fixture->Graph, Inputs, TArray<FDslForm>(), Warnings, Error));
			TestEqual(TEXT("the pin was claimed once"), Claimed, 1);
			TestEqual(TEXT("and not restored"), Restored, 0);
		});

		It("refuses a parameter node of another graph", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Foreign = MakeForeign();
			if (!TestNotNull(TEXT("the node of the other graph"), Foreign))
			{
				return;
			}
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin, Parse(TEXT("foreign"))));
			TArray<FBlueprintDslExpressionParameter> Parameters;
			Parameters.Add(FBlueprintDslExpressionParameter{ Foreign, TEXT("ReturnValue"), TEXT("foreign") });
			TArray<FString> Warnings;
			Error = FGraphDslError();
			TestFalse(TEXT("the write is refused"), LowerExpressionInputs(*Fixture->Graph, Inputs, TArray<FDslForm>(), Warnings, Error, Parameters));
			TestEqual(TEXT("with the not-in-graph code"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::ExpressionInputNotInGraph));
			TestTrue(TEXT("and the input is not fed"), Fixture->Pin()->LinkedTo.IsEmpty());
		});

		It("refuses a parameter that names a missing output pin when it lowers", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Flag = Make(TEXT("self.bFlag"), 300.0, 0.0);
			if (!TestNotNull(TEXT("the flag node"), Flag))
			{
				return;
			}
			const int32 NodesBefore = Fixture->Graph->Nodes.Num();
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin, Parse(TEXT("flag"))));
			TArray<FBlueprintDslExpressionParameter> Parameters;
			Parameters.Add(FBlueprintDslExpressionParameter{ Flag, TEXT("NoSuchOutput"), TEXT("flag") });
			TArray<FString> Warnings;
			Error = FGraphDslError();
			TestFalse(TEXT("the write is refused"), LowerExpressionInputs(*Fixture->Graph, Inputs, TArray<FDslForm>(), Warnings, Error, Parameters));
			TestEqual(TEXT("with the pin-missing code"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::ExpressionInputPinMissing));
			TestEqual(TEXT("the graph keeps its nodes"), Fixture->Graph->Nodes.Num(), NodesBefore);
			TestTrue(TEXT("and the input is not fed"), Fixture->Pin()->LinkedTo.IsEmpty());
		});

		It("refuses a parameter that names a missing output pin when it raises", [this]()
		{
			if (!Ready()) { return; }
			UEdGraphNode* Flag = Make(TEXT("self.bFlag"), 300.0, 0.0);
			if (!TestNotNull(TEXT("the flag node"), Flag))
			{
				return;
			}
			TArray<FBlueprintDslExpressionInput> Inputs;
			Inputs.Add(MakeInput(Fixture->InputNode, InputPin));
			TArray<FBlueprintDslExpressionParameter> Parameters;
			Parameters.Add(FBlueprintDslExpressionParameter{ Flag, TEXT("NoSuchOutput"), TEXT("flag") });
			TArray<FDslForm> Binds;
			Error = FGraphDslError();
			TestFalse(TEXT("the read is refused"), RaiseExpressionInputs(*Fixture->Graph, Inputs, Binds, Error, Parameters));
			TestEqual(TEXT("with the pin-missing code"), CodeOf(Error), FName(BlueprintDsl::ErrorCodes::ExpressionInputPinMissing));
		});
	});

	Describe("IsExpressionForm", [this]()
	{
		It("accepts a call", [this]()
		{
			TestTrue(TEXT("a call"), IsExpressionForm(Parse(TEXT("(`KismetMathLibrary.Not_PreBool` true)"))));
			TestTrue(TEXT("an operator"), IsExpressionForm(Parse(TEXT("(and a b)"))));
		});

		It("rejects what a pin takes as its default value", [this]()
		{
			TestFalse(TEXT("a tuple"), IsExpressionForm(Parse(TEXT("(1 2 3)"))));
			TestFalse(TEXT("a struct value"), IsExpressionForm(Parse(TEXT("(struct :X 1)"))));
		});

		It("rejects a bind symbol, a literal and an array", [this]()
		{
			TestFalse(TEXT("a bind symbol"), IsExpressionForm(Parse(TEXT("greater"))));
			TestFalse(TEXT("a literal"), IsExpressionForm(Parse(TEXT("true"))));
			TestFalse(TEXT("an array"), IsExpressionForm(Parse(TEXT("[1 2 3]"))));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
