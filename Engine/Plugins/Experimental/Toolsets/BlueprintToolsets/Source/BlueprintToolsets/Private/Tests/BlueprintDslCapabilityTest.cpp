// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslTestFixture.h"
#include "BlueprintDslToolset.h"

#include "GameFramework/Pawn.h"
#include "K2Node_AddComponent.h"
#include "K2Node_CommutativeAssociativeBinaryOperator.h"
#include "K2Node_CreateDelegate.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_VariableGet.h"
#include "Misc/ScopeExit.h"
#include "Settings/BlueprintEditorProjectSettings.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"

namespace BlueprintDslTest
{
	// Defined in BlueprintDslRoundTripMembersTest.cpp: an Add Component node anchored by TemplateName.
	void AddComponentNode(UBlueprint& Blueprint, const TCHAR* TemplateName);
}

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslCapabilityTestScope
{

using namespace BlueprintDslTest;

namespace
{
	const TCHAR* CapabilityEntry = TEXT("DslCapability");

	// The event graph's nodes of type TNode.
	template <typename TNode>
	TArray<TNode*> NodesOf(UBlueprint& Blueprint)
	{
		TArray<TNode*> Found;
		for (UEdGraphNode* Node : PageNodes(Blueprint))
		{
			if (TNode* Typed = Cast<TNode>(Node))
			{
				Found.Add(Typed);
			}
		}
		return Found;
	}

	// The calls to FunctionName on the event graph.
	TArray<UK2Node_CallFunction*> CallsTo(UBlueprint& Blueprint, const TCHAR* FunctionName)
	{
		TArray<UK2Node_CallFunction*> Calls = NodesOf<UK2Node_CallFunction>(Blueprint);
		Calls.RemoveAll([FunctionName](const UK2Node_CallFunction* Call)
		{
			return !Call->GetTargetFunction() || Call->GetTargetFunction()->GetFName() != FName(FunctionName);
		});
		return Calls;
	}

	// The PrintString call whose InString default is Text.
	UK2Node_CallFunction* PrintOf(UBlueprint& Blueprint, const TCHAR* Text)
	{
		for (UK2Node_CallFunction* Call : CallsTo(Blueprint, TEXT("PrintString")))
		{
			const UEdGraphPin* InString = Call->FindPin(TEXT("InString"), EGPD_Input);
			if (InString && InString->DefaultValue == Text)
			{
				return Call;
			}
		}
		return nullptr;
	}

	int32 ExecOutputCount(const UEdGraphNode& Node)
	{
		int32 Count = 0;
		for (const UEdGraphPin* Pin : Node.Pins)
		{
			Count += Pin && Pin->Direction == EGPD_Output && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec;
		}
		return Count;
	}

	bool HasExecPins(const UEdGraphNode& Node)
	{
		return Node.Pins.ContainsByPredicate([](const UEdGraphPin* Pin)
		{
			return Pin && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec;
		});
	}

	TArray<UEdGraphNode_Comment*> CommentBoxesOf(UBlueprint& Blueprint)
	{
		return NodesOf<UEdGraphNode_Comment>(Blueprint);
	}
}

/**
 * One case per per-node BlueprintToolset tool: each does through DSL Write or Edit what the tool did
 * and checks the graph state the tool's own test in BlueprintToolsetTest.cpp checks.
 */
BEGIN_DEFINE_SPEC(FBlueprintDslCapabilitySpec, "GraphDsl.Blueprint.Capability", BlueprintDslTest::SpecFlags)
	FTempBlueprints Temp;
	TUniquePtr<UE::ToolsetRegistry::FToolCallExceptionHandler> Errors;

	UBlueprint* Make(const TCHAR* Name) { return Temp.Make(TEXT("GraphDslCapability"), Name); }

	FString TakeError()
	{
		const FString Error = Errors->GetException();
		Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
		return Error;
	}

	// Writes Body as the capability entry's statements; false, with the tool error, when the write fails.
	bool WriteEntry(UBlueprint& Blueprint, const FString& Body, const TCHAR* Step)
	{
		return WriteDoc(Blueprint, FString::Printf(TEXT("(event `%s`\n  %s\n)\n"), CapabilityEntry, *Body), EntryScope(CapabilityEntry), Step);
	}

	bool WriteDoc(UBlueprint& Blueprint, const FString& Dsl, const FString& Scope, const TCHAR* Step)
	{
		Errors->CaptureErrorsIn([&Blueprint, &Dsl, &Scope]()
		{
			UBlueprintDslToolset::Write(Blueprint.GetPathName(), Dsl, Scope);
		});
		return TestEqualSensitive(FString::Printf(TEXT("%s writes"), Step), TakeError(), FString());
	}

	FGraphDslReadResult ReadScope(UBlueprint& Blueprint, const FString& Scope)
	{
		FGraphDslReadResult Result;
		Errors->CaptureErrorsIn([&Result, &Blueprint, &Scope]()
		{
			Result = UBlueprintDslToolset::Read(Blueprint.GetPathName(), Scope);
		});
		return Result;
	}

	// Reads Scope and applies one Edit replacing Old with New, as an agent edits a read.
	bool EditScope(UBlueprint& Blueprint, const FString& Scope, const FString& Old, const FString& New, const TCHAR* Step)
	{
		const FGraphDslReadResult Before = ReadScope(Blueprint, Scope);
		if (!TestTrue(FString::Printf(TEXT("%s: the read holds %s:\n%s"), Step, *Old, *Before.Dsl), Before.Dsl.Contains(Old, ESearchCase::CaseSensitive)))
		{
			return false;
		}
		FGraphDslTextReplacement Replacement;
		Replacement.OldString = Old;
		Replacement.NewString = New;
		Errors->CaptureErrorsIn([&Blueprint, &Replacement, &Before, &Scope]()
		{
			UBlueprintDslToolset::Edit(Blueprint.GetPathName(), { Replacement }, Before.Revision, Scope);
		});
		return TestEqualSensitive(FString::Printf(TEXT("%s edits"), Step), TakeError(), FString());
	}

	bool EditEntry(UBlueprint& Blueprint, const FString& Old, const FString& New, const TCHAR* Step)
	{
		return EditScope(Blueprint, EntryScope(CapabilityEntry), Old, New, Step);
	}

	FString ReadEntry(UBlueprint& Blueprint)
	{
		return ReadScope(Blueprint, EntryScope(CapabilityEntry)).Dsl;
	}
END_DEFINE_SPEC(FBlueprintDslCapabilitySpec)

void FBlueprintDslCapabilitySpec::Define()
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

	// CreateNode: a node a reference names, found from palette text, placed by a write and read back by its reference.
	It(TEXT("CreateNode"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("CreateNode"));
		const FString Found = UBlueprintDslToolset::FindNodeReferences(Blueprint.GetPathName(), TEXT("print string"));
		TestTrue(FString::Printf(TEXT("the palette text finds the reference:\n%s"), *Found), Found.Contains(TEXT("KismetSystemLibrary.PrintString")));
		if (WriteEntry(Blueprint, TEXT("(`KismetSystemLibrary.PrintString` \"a\")"), TEXT("the print")))
		{
			TestEqual(TEXT("one call to PrintString"), CallsTo(Blueprint, TEXT("PrintString")).Num(), 1);
			const FString Dsl = ReadEntry(Blueprint);
			TestTrue(FString::Printf(TEXT("the read names the reference:\n%s"), *Dsl), Dsl.Contains(TEXT("`KismetSystemLibrary.PrintString`")));
		}
	});

	// DeleteNode: a statement left out of an edit removes its node and nothing else.
	It(TEXT("DeleteNode"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("DeleteNode"));
		if (!WriteEntry(Blueprint, TEXT("(`KismetSystemLibrary.PrintString` \"a\")\n  (`KismetSystemLibrary.PrintString` \"b\")"), TEXT("two prints")))
		{
			return;
		}
		UK2Node_CallFunction* Removed = PrintOf(Blueprint, TEXT("b"));
		UK2Node_CallFunction* Kept = PrintOf(Blueprint, TEXT("a"));
		if (TestNotNull(TEXT("the second print"), Removed) && TestNotNull(TEXT("the first print"), Kept)
			&& WriteEntry(Blueprint, TEXT("(`KismetSystemLibrary.PrintString` \"a\")"), TEXT("the first print alone")))
		{
			const TArray<UEdGraphNode*> Nodes = PageNodes(Blueprint);
			TestFalse(TEXT("the dropped print's node is gone"), Nodes.Contains(Removed));
			TestTrue(TEXT("the other print keeps its node"), Nodes.Contains(Kept));
		}
	});

	// ConnectPins and DisconnectPins: replacing a literal argument with a call wires the call's output in; the reverse unwires it.
	It(TEXT("ConnectPins"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("ConnectPins"));
		if (!WriteEntry(Blueprint, TEXT("(`KismetSystemLibrary.PrintString` \"a\")"), TEXT("the print")))
		{
			return;
		}
		UK2Node_CallFunction* Print = PrintOf(Blueprint, TEXT("a"));
		if (TestNotNull(TEXT("the print"), Print)
			&& EditEntry(Blueprint, TEXT("\"a\""), TEXT("(`KismetStringLibrary.ToLower` \"A\")"), TEXT("wiring ToLower in")))
		{
			const TArray<UK2Node_CallFunction*> ToLower = CallsTo(Blueprint, TEXT("ToLower"));
			const UEdGraphPin* InString = Print->FindPin(TEXT("InString"), EGPD_Input);
			TestTrue(TEXT("the print keeps its node"), PageNodes(Blueprint).Contains(Print));
			TestTrue(TEXT("ToLower's output feeds the print's InString"), ToLower.Num() == 1 && InString && InString->LinkedTo.Num() == 1
				&& InString->LinkedTo[0] == ToLower[0]->GetReturnValuePin());
		}
	});

	It(TEXT("DisconnectPins"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("DisconnectPins"));
		if (!WriteEntry(Blueprint, TEXT("(`KismetSystemLibrary.PrintString` (`KismetStringLibrary.ToLower` \"A\"))"), TEXT("the wired print")))
		{
			return;
		}
		const TArray<UK2Node_CallFunction*> Prints = CallsTo(Blueprint, TEXT("PrintString"));
		if (TestEqual(TEXT("one print"), Prints.Num(), 1)
			&& EditEntry(Blueprint, TEXT("(`KismetStringLibrary.ToLower` \"A\")"), TEXT("\"a\""), TEXT("unwiring ToLower")))
		{
			const UEdGraphPin* InString = Prints[0]->FindPin(TEXT("InString"), EGPD_Input);
			TestTrue(TEXT("the print keeps its node"), PageNodes(Blueprint).Contains(Prints[0]));
			TestTrue(TEXT("the print's InString has no link"), InString && InString->LinkedTo.IsEmpty());
			TestEqual(TEXT("ToLower is gone with its link"), CallsTo(Blueprint, TEXT("ToLower")).Num(), 0);
		}
	});

	// SetPinValue: editing a literal argument sets that pin's default on the same node.
	It(TEXT("SetPinValue"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("SetPinValue"));
		if (!WriteEntry(Blueprint, TEXT("(`KismetSystemLibrary.PrintString` \"a\")"), TEXT("the print")))
		{
			return;
		}
		UK2Node_CallFunction* Print = PrintOf(Blueprint, TEXT("a"));
		if (TestNotNull(TEXT("the print"), Print) && EditEntry(Blueprint, TEXT("\"a\""), TEXT("\"Hi there!\""), TEXT("the new value")))
		{
			TestTrue(TEXT("the same node carries the new value"), PrintOf(Blueprint, TEXT("Hi there!")) == Print);
		}
	});

	// AddNodePin and RemoveNodePin: a section past the last adds an output pin; dropping it removes the pin.
	It(TEXT("AddNodePin"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("AddNodePin"));
		const FString Two = TEXT("(`|ExecutionSequence`\n    (:`then_0` (`KismetSystemLibrary.PrintString` \"a\"))\n    (:`then_1` (`KismetSystemLibrary.PrintString` \"b\")))");
		if (!WriteEntry(Blueprint, Two, TEXT("the two-output sequence")))
		{
			return;
		}
		const TArray<UK2Node_ExecutionSequence*> Sequences = NodesOf<UK2Node_ExecutionSequence>(Blueprint);
		if (!TestEqual(TEXT("one sequence"), Sequences.Num(), 1))
		{
			return;
		}
		UK2Node_ExecutionSequence* Sequence = Sequences[0];
		const int32 Before = ExecOutputCount(*Sequence);
		if (WriteEntry(Blueprint, Two.LeftChop(1) + TEXT("\n    (:`then_2` (`KismetSystemLibrary.PrintString` \"c\")))"), TEXT("a third section")))
		{
			TestTrue(TEXT("the sequence keeps its node"), PageNodes(Blueprint).Contains(Sequence));
			TestEqual(TEXT("one more output"), ExecOutputCount(*Sequence), Before + 1);
		}
	});

	It(TEXT("RemoveNodePin"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("RemoveNodePin"));
		const FString Three = TEXT("(`|ExecutionSequence`\n    (:`then_0` (`KismetSystemLibrary.PrintString` \"a\"))\n    (:`then_1` (`KismetSystemLibrary.PrintString` \"b\"))\n    (:`then_2` (`KismetSystemLibrary.PrintString` \"c\")))");
		if (!WriteEntry(Blueprint, Three, TEXT("the three-output sequence")))
		{
			return;
		}
		const TArray<UK2Node_ExecutionSequence*> Sequences = NodesOf<UK2Node_ExecutionSequence>(Blueprint);
		if (!TestEqual(TEXT("one sequence"), Sequences.Num(), 1))
		{
			return;
		}
		UK2Node_ExecutionSequence* Sequence = Sequences[0];
		const int32 Before = ExecOutputCount(*Sequence);
		const FString Two = TEXT("(`|ExecutionSequence`\n    (:`then_0` (`KismetSystemLibrary.PrintString` \"a\"))\n    (:`then_1` (`KismetSystemLibrary.PrintString` \"b\")))");
		if (WriteEntry(Blueprint, Two, TEXT("dropping the third section")))
		{
			TestTrue(TEXT("the sequence keeps its node"), PageNodes(Blueprint).Contains(Sequence));
			TestEqual(TEXT("one output fewer"), ExecOutputCount(*Sequence), Before - 1);
		}
	});

	// RetargetNodeClass: changing a cast's class keeps the node and moves it to the new class.
	It(TEXT("RetargetNodeClass"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("RetargetNodeClass"));
		AddObjectVariable(Blueprint, TEXT("DslTarget"), UObject::StaticClass(), false);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		if (!WriteEntry(Blueprint, TEXT("(bind _cast (cast `Actor` (`self.DslTarget`)))\n  (`Actor.K2_DestroyActor` _cast)"), TEXT("the actor cast")))
		{
			return;
		}
		const TArray<UK2Node_DynamicCast*> Casts = NodesOf<UK2Node_DynamicCast>(Blueprint);
		if (TestEqual(TEXT("one cast"), Casts.Num(), 1) && EditEntry(Blueprint, TEXT("(cast `Actor`"), TEXT("(cast `Pawn`"), TEXT("the pawn cast")))
		{
			TestTrue(TEXT("the cast keeps its node"), PageNodes(Blueprint).Contains(Casts[0]));
			TestTrue(TEXT("the cast targets Pawn"), Casts[0]->TargetType == APawn::StaticClass());
			const FString Dsl = ReadEntry(Blueprint);
			TestTrue(FString::Printf(TEXT("the read names Pawn:\n%s"), *Dsl), Dsl.Contains(TEXT("(cast `Pawn`")));
		}
	});

	// The comment-box ops: a header adds a box over its statements, editing its label sets the text, dropping it removes the box.
	It(TEXT("CommentBoxOps"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("CommentBoxOps"));
		if (!WriteEntry(Blueprint, TEXT("; A\n  (`KismetSystemLibrary.PrintString` \"a\")\n  (`KismetSystemLibrary.PrintString` \"b\")"), TEXT("the boxed prints")))
		{
			return;
		}
		TArray<UEdGraphNode_Comment*> Boxes = CommentBoxesOf(Blueprint);
		if (!TestEqual(TEXT("one box"), Boxes.Num(), 1))
		{
			return;
		}
		TestEqual(TEXT("the box carries its text"), Boxes[0]->NodeComment, FString(TEXT("A")));
		const FGraphDslReadResult Listed = ReadScope(Blueprint, GraphScope());
		TestTrue(FString::Printf(TEXT("the read lists the box:\n%s"), *Listed.Dsl), Listed.Dsl.Contains(TEXT("; A\n")));
		TSet<UObject*> Members;
		for (UObject* Member : Boxes[0]->GetNodesUnderComment())
		{
			Members.Add(Member);
		}
		TestTrue(TEXT("the box holds both prints"), Members.Contains(PrintOf(Blueprint, TEXT("a"))) && Members.Contains(PrintOf(Blueprint, TEXT("b"))));

		if (WriteEntry(Blueprint, TEXT("; Updated\n  (`KismetSystemLibrary.PrintString` \"a\")\n  (`KismetSystemLibrary.PrintString` \"b\")"), TEXT("the new text")))
		{
			Boxes = CommentBoxesOf(Blueprint);
			TestTrue(TEXT("one box with the new text"), Boxes.Num() == 1 && Boxes[0]->NodeComment == TEXT("Updated"));
		}
		if (WriteEntry(Blueprint, TEXT("(`KismetSystemLibrary.PrintString` \"a\")\n  (`KismetSystemLibrary.PrintString` \"b\")"), TEXT("dropping the box")))
		{
			TestEqual(TEXT("the box is gone"), CommentBoxesOf(Blueprint).Num(), 0);
			TestEqual(TEXT("its statements stay"), CallsTo(Blueprint, TEXT("PrintString")).Num(), 2);
		}
	});

	// The note ops: a trailing note sets a node's note, :!pinned pins it, and dropping the note clears it.
	It(TEXT("NoteOps"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("NoteOps"));
		if (!WriteEntry(Blueprint, TEXT("(`KismetSystemLibrary.PrintString` \"a\") ; My annotation"), TEXT("the noted print")))
		{
			return;
		}
		UK2Node_CallFunction* Print = PrintOf(Blueprint, TEXT("a"));
		if (!TestNotNull(TEXT("the print"), Print))
		{
			return;
		}
		TestEqual(TEXT("the note is set"), Print->NodeComment, FString(TEXT("My annotation")));
		TestFalse(TEXT("not pinned"), Print->bCommentBubblePinned);
		if (WriteEntry(Blueprint, TEXT("(`KismetSystemLibrary.PrintString` \"a\" :!pinned true) ; My annotation"), TEXT("pinning")))
		{
			TestTrue(TEXT("the note is pinned"), Print->bCommentBubblePinned);
		}
		if (WriteEntry(Blueprint, TEXT("(`KismetSystemLibrary.PrintString` \"a\")"), TEXT("clearing")))
		{
			TestTrue(TEXT("the print keeps its node"), PageNodes(Blueprint).Contains(Print));
			TestEqual(TEXT("the note is cleared"), Print->NodeComment, FString());
			TestFalse(TEXT("and unpinned"), Print->bCommentBubblePinned);
		}
	});

	// SetCreateEventFunction: the DELEGATES docs example binds a Create Event node, and editing :!event rebinds the same node.
	It(TEXT("SetCreateEventFunction"), [this]()
	{
		const FString Example = TEXT(
			"    (event `HandleDestroyed` :!signature `self.OnDestroyed`\n"
			"      (params (DestroyedActor :type \"Actor Object Reference\")))\n"
			"\n"
			"    (event `self.ReceiveBeginPlay`\n"
			"      (add `self.OnDestroyed` (`|CreateDelegate` :!event `HandleDestroyed`)))\n");
		TestTrue(TEXT("the DELEGATES docs carry the example"), UBlueprintDslToolset::Docs().Contains(Example, ESearchCase::CaseSensitive));

		UBlueprint& Blueprint = *Make(TEXT("SetCreateEventFunction"));
		const FString Second = TEXT(
			"(event `HandleDestroyedAgain` :!signature `self.OnDestroyed`\n"
			"  (params (DestroyedActor :type \"Actor Object Reference\")))\n");
		if (!WriteDoc(Blueprint, Example + TEXT("\n") + Second, GraphScope(), TEXT("the docs example")))
		{
			return;
		}
		const TArray<UK2Node_CreateDelegate*> CreateEvents = NodesOf<UK2Node_CreateDelegate>(Blueprint);
		if (!TestEqual(TEXT("one Create Event node"), CreateEvents.Num(), 1))
		{
			return;
		}
		UK2Node_CreateDelegate* CreateEvent = CreateEvents[0];
		TestEqual(TEXT("it binds the example's handler"), CreateEvent->GetFunctionName().ToString(), FString(TEXT("HandleDestroyed")));
		const UEdGraphPin* Delegate = CreateEvent->GetDelegateOutPin();
		TestTrue(TEXT("its output feeds the dispatcher's add"), Delegate && Delegate->LinkedTo.Num() == 1);
		if (EditScope(Blueprint, GraphScope(), TEXT(":!event `HandleDestroyed`)"), TEXT(":!event `HandleDestroyedAgain`)"), TEXT("rebinding")))
		{
			TestTrue(TEXT("the Create Event node is kept"), PageNodes(Blueprint).Contains(CreateEvent));
			TestEqual(TEXT("it binds the other handler"), CreateEvent->GetFunctionName().ToString(), FString(TEXT("HandleDestroyedAgain")));
		}
	});

	// R-8: a pure call shows its exec pins with :!pure false and hides them again without it.
	It(TEXT("PureImpureToggle"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("PureImpureToggle"));
		if (!WriteEntry(Blueprint, TEXT("(bind _roll (`KismetMathLibrary.RandomBool` :!pure false))\n  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_BoolToString` _roll))"), TEXT("the impure roll")))
		{
			return;
		}
		const TArray<UK2Node_CallFunction*> Rolls = CallsTo(Blueprint, TEXT("RandomBool"));
		if (!TestEqual(TEXT("one roll"), Rolls.Num(), 1))
		{
			return;
		}
		TestTrue(TEXT("the roll shows exec pins"), HasExecPins(*Rolls[0]));
		const FString Dsl = ReadEntry(Blueprint);
		TestTrue(FString::Printf(TEXT("the read spells the impure form:\n%s"), *Dsl), Dsl.Contains(TEXT("`KismetMathLibrary.RandomBool` :!pure false")));
		if (EditEntry(Blueprint, TEXT(" :!pure false"), FString(), TEXT("the pure roll")))
		{
			const TArray<UK2Node_CallFunction*> PureRolls = CallsTo(Blueprint, TEXT("RandomBool"));
			TestTrue(TEXT("the roll hides its exec pins"), PureRolls.Num() == 1 && !HasExecPins(*PureRolls[0]));
		}
	});

	// :!pure on a call whose function has no output names the call and says to drop it.
	It(TEXT("PureRefusedWithoutOutput"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("PureRefused"));
		Errors->CaptureErrorsIn([&Blueprint]()
		{
			UBlueprintDslToolset::Write(Blueprint.GetPathName(),
				FString::Printf(TEXT("(event `%s`\n  (`KismetSystemLibrary.PrintString` \"a\" :!pure true))\n"), CapabilityEntry), EntryScope(CapabilityEntry));
		});
		const FString Error = TakeError();
		TestTrue(FString::Printf(TEXT("the refusal names the call and the keyword (got: %s)"), *Error),
			Error.Contains(TEXT("KismetSystemLibrary.PrintString cannot take :!pure true")) && Error.Contains(TEXT("Drop :!pure")));
		TestEqual(TEXT("nothing is written"), CallsTo(Blueprint, TEXT("PrintString")).Num(), 0);
	});

	// An add-component node keeps its exec pins: its node refuses the editor's Show/Hide Exec pins toggle, so :!pure true is refused by name.
	It(TEXT("PureRefusedOnAddComponent"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("PureAddComponent"));
		// Even where the project lets impure calls turn pure, the add-component node can't change form.
		UBlueprintEditorProjectSettings* Settings = GetMutableDefault<UBlueprintEditorProjectSettings>();
		const bool bAllowedBefore = Settings->bAllowImpureToPureNodeConversion;
		Settings->bAllowImpureToPureNodeConversion = true;
		ON_SCOPE_EXIT { Settings->bAllowImpureToPureNodeConversion = bAllowedBefore; };
		AddComponentNode(Blueprint, TEXT("Fx_smoke"));
		Errors->CaptureErrorsIn([&Blueprint]()
		{
			UBlueprintDslToolset::Write(Blueprint.GetPathName(), FString::Printf(TEXT(
				"(event `%s`\n"
				"  (bind _mesh (`AddComponent|Fx_smoke` :!pure true))\n"
				"  (`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetDisplayName` _mesh)))\n"), CapabilityEntry), GraphScope());
		});
		const FString Error = TakeError();
		TestTrue(FString::Printf(TEXT("the refusal names the node and says it can't change form (got: %s)"), *Error),
			Error.Contains(TEXT("AddComponent|Fx_smoke cannot take :!pure true")) && Error.Contains(TEXT("can't change form")));
		const TArray<UK2Node_AddComponent*> Adds = NodesOf<UK2Node_AddComponent>(Blueprint);
		TestTrue(TEXT("the add-component node keeps its exec pins"), Adds.Num() == 1 && HasExecPins(*Adds[0]));
	});

	// A commutative operator compiles only in its pure form, so :!pure false on one is refused by name.
	It(TEXT("PureRefusedOnCommutativeOperator"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("PureCommutative"));
		Errors->CaptureErrorsIn([&Blueprint]()
		{
			UBlueprintDslToolset::Write(Blueprint.GetPathName(), FString::Printf(TEXT(
				"(event `%s`\n"
				"  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_BoolToString` (`KismetMathLibrary.BooleanAND` true false :!pure false))))\n"), CapabilityEntry), EntryScope(CapabilityEntry));
		});
		const FString Error = TakeError();
		TestTrue(FString::Printf(TEXT("the refusal names the operator and says it can't change form (got: %s)"), *Error),
			Error.Contains(TEXT("KismetMathLibrary.BooleanAND cannot take :!pure false")) && Error.Contains(TEXT("can't change form")));
		const TArray<UK2Node_CallFunction*> Ands = CallsTo(Blueprint, TEXT("BooleanAND"));
		if (Ands.Num() == 1)
		{
			// Shows what the refusal prevents: an impure operator fails its own compile validation.
			TestTrue(TEXT("the operator node is a commutative operator"), Ands[0]->IsA<UK2Node_CommutativeAssociativeBinaryOperator>());
			FKismetEditorUtilities::CompileBlueprint(&Blueprint);
			TestTrue(TEXT("the written Blueprint compiles"), Blueprint.Status != BS_Error);
		}
	});

	// A call written :!pure true has no exec pins for a continuation; the write names the contradiction instead of dropping :!pure.
	It(TEXT("PureRefusedWithContinuation"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("PureContinuation"));
		Errors->CaptureErrorsIn([&Blueprint]()
		{
			UBlueprintDslToolset::Write(Blueprint.GetPathName(), FString::Printf(TEXT(
				"(event `%s`\n"
				"  (`KismetMathLibrary.RandomBool` :!pure true\n"
				"    (:`then` (`KismetSystemLibrary.PrintString` \"a\"))))\n"), CapabilityEntry), EntryScope(CapabilityEntry));
		});
		const FString Error = TakeError();
		TestTrue(FString::Printf(TEXT("the refusal names the call, :!pure true and the continuation (got: %s)"), *Error),
			Error.Contains(TEXT("KismetMathLibrary.RandomBool with :!pure true cannot take (:`then` ...)")) && Error.Contains(TEXT("Drop :!pure true")));
		const TArray<UK2Node_CallFunction*> Rolls = CallsTo(Blueprint, TEXT("RandomBool"));
		TestTrue(TEXT("no impure roll is written"), Rolls.IsEmpty() || !HasExecPins(*Rolls[0]));
	});

	// R-8: a variable get turns validated with continuations and pure again without them.
	It(TEXT("ValidatedGetToggle"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("ValidatedGetToggle"));
		AddObjectVariable(Blueprint, TEXT("DslOwner"), AActor::StaticClass(), false);
		const FString Pure = TEXT("(`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetDisplayName` (`self.DslOwner`)))");
		if (!WriteEntry(Blueprint, Pure, TEXT("the pure get")))
		{
			return;
		}
		TArray<UK2Node_VariableGet*> Gets = NodesOf<UK2Node_VariableGet>(Blueprint);
		TestTrue(TEXT("the get is pure"), Gets.Num() == 1 && Gets[0]->IsNodePure());
		if (WriteEntry(Blueprint, TEXT("(bind _owner (`self.DslOwner`)\n    (:`then` (`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetDisplayName` _owner)))\n    (:`else`))"), TEXT("the validated get")))
		{
			Gets = NodesOf<UK2Node_VariableGet>(Blueprint);
			TestTrue(TEXT("the get is validated"), Gets.Num() == 1 && !Gets[0]->IsNodePure());
		}
		if (WriteEntry(Blueprint, Pure, TEXT("the pure get again")))
		{
			Gets = NodesOf<UK2Node_VariableGet>(Blueprint);
			TestTrue(TEXT("the get is pure again"), Gets.Num() == 1 && Gets[0]->IsNodePure());
		}
	});

	// R-8: :!enabledstate disables a call node and enables it again; omitting it on a matched node keeps its state.
	It(TEXT("EnableDisable"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("EnableDisable"));
		if (!WriteEntry(Blueprint, TEXT("(`KismetSystemLibrary.PrintString` \"a\")"), TEXT("the print")))
		{
			return;
		}
		UK2Node_CallFunction* Print = PrintOf(Blueprint, TEXT("a"));
		if (!TestNotNull(TEXT("the print"), Print))
		{
			return;
		}
		if (WriteEntry(Blueprint, TEXT("(`KismetSystemLibrary.PrintString` \"a\" :!enabledstate Disabled)"), TEXT("disabling")))
		{
			TestEqual(TEXT("the print is disabled"), Print->GetDesiredEnabledState(), ENodeEnabledState::Disabled);
		}
		if (WriteEntry(Blueprint, TEXT("(`KismetSystemLibrary.PrintString` \"a\" :!enabledstate Enabled)"), TEXT("enabling")))
		{
			TestTrue(TEXT("the print keeps its node"), PageNodes(Blueprint).Contains(Print));
			TestEqual(TEXT("the print is enabled"), Print->GetDesiredEnabledState(), ENodeEnabledState::Enabled);
		}
	});

	// R-8: a function's new parameter reaches the call nodes already placed for it, as a node refresh does.
	It(TEXT("RefreshNodes"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("RefreshNodes"));
		UEdGraph* Function = FBlueprintEditorUtils::CreateNewGraph(&Blueprint, TEXT("DslScore"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		FBlueprintEditorUtils::AddFunctionGraph<UClass>(&Blueprint, Function, /*bIsUserCreated*/ true, nullptr);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		if (!WriteEntry(Blueprint, TEXT("(`self.DslScore`)"), TEXT("the call")))
		{
			return;
		}
		const TArray<UK2Node_CallFunction*> Calls = CallsTo(Blueprint, TEXT("DslScore"));
		if (!TestEqual(TEXT("one call"), Calls.Num(), 1)
			|| !WriteDoc(Blueprint, TEXT("(fn `DslScore` (params (Points :type Integer)))\n"), TEXT("DslScore"), TEXT("the new parameter")))
		{
			return;
		}
		TestTrue(TEXT("the call keeps its node"), PageNodes(Blueprint).Contains(Calls[0]));
		TestNotNull(TEXT("the call shows the new parameter"), Calls[0]->FindPin(TEXT("Points"), EGPD_Input));
		const FString Dsl = ReadEntry(Blueprint);
		TestFalse(FString::Printf(TEXT("the read is not stale:\n%s"), *Dsl), Dsl.IsEmpty());
		if (WriteEntry(Blueprint, TEXT("(`self.DslScore` 5)"), TEXT("the call with an argument")))
		{
			const TArray<UK2Node_CallFunction*> After = CallsTo(Blueprint, TEXT("DslScore"));
			const UEdGraphPin* Points = After.Num() == 1 ? After[0]->FindPin(TEXT("Points"), EGPD_Input) : nullptr;
			TestTrue(TEXT("the argument reaches the new pin"), Points && Points->DefaultValue == TEXT("5"));
		}
	});

	// R-8: Schema reports a node type's pins without placing a node or dirtying the Blueprint.
	It(TEXT("PinLookupWithoutNode"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("PinLookup"));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		Blueprint.GetOutermost()->SetDirtyFlag(false);
		const int32 NodesBefore = PageNodes(Blueprint).Num();
		const FString Schema = UBlueprintDslToolset::Schema(Blueprint.GetPathName(), TEXT("KismetSystemLibrary.PrintString"));
		TestTrue(FString::Printf(TEXT("the schema lists InString:\n%s"), *Schema), Schema.Contains(TEXT("`InString`")));
		TestEqual(TEXT("no node placed"), PageNodes(Blueprint).Num(), NodesBefore);
		TestFalse(TEXT("the package stays clean"), Blueprint.GetOutermost()->IsDirty());
	});

	// R-8: a scoped read returns one entry's nodes and leaves the others out.
	It(TEXT("FilterExistingNodes"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("FilterNodes"));
		if (!WriteDoc(Blueprint, TEXT(
			"(event `DslKeepA` (`KismetSystemLibrary.PrintString` \"a\"))\n"
			"(event `DslKeepB` (`KismetStringLibrary.ToLower` \"b\"))\n"), GraphScope(), TEXT("two entries")))
		{
			return;
		}
		const FString One = ReadScope(Blueprint, EntryScope(TEXT("DslKeepA"))).Dsl;
		TestTrue(FString::Printf(TEXT("the scoped read holds its entry:\n%s"), *One), One.Contains(TEXT("`KismetSystemLibrary.PrintString` \"a\"")));
		TestFalse(TEXT("and not the other"), One.Contains(TEXT("ToLower")));
	});
}
} // namespace BlueprintDslCapabilityTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
