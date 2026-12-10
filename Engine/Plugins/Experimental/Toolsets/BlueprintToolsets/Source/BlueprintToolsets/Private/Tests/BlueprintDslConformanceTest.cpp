// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslTestFixture.h"
#include "BlueprintDslOps.h"
#include "BlueprintDslToolset.h"

#include "BlueprintReferences/BlueprintReferenceGrammar.h"
#include "GraphDsl/GraphDslService.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_MakeArray.h"
#include "K2Node_MultiGate.h"
#include "K2Node_Select.h"
#include "K2Node_SwitchName.h"
#include "K2Node_SwitchString.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Kismet/KismetStringLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslConformanceTestScope
{

using namespace BlueprintDslTest;

namespace
{
	const TCHAR* ConformanceEntry = TEXT("DslConformance");

	FString Print(const TCHAR* Text)
	{
		return FString::Printf(TEXT("(`KismetSystemLibrary.PrintString` \"%s\")"), Text);
	}

	FString EntryDoc(const FString& Body)
	{
		return FString::Printf(TEXT("(event `%s`\n  %s)\n"), ConformanceEntry, *Body);
	}

	template <typename TNode>
	TArray<TNode*> NodesOfIn(const UEdGraph* Graph)
	{
		TArray<TNode*> Out;
		for (UEdGraphNode* Node : Graph ? Graph->Nodes : TArray<TObjectPtr<UEdGraphNode>>())
		{
			if (TNode* Typed = Cast<TNode>(Node))
			{
				Out.Add(Typed);
			}
		}
		return Out;
	}

	FString CaseNames(const TArray<FName>& Names)
	{
		TArray<FString> Out;
		for (const FName Name : Names)
		{
			Out.Add(Name.ToString());
		}
		return FString::Join(Out, TEXT(", "));
	}

	bool IsWired(const UEdGraphPin* Pin)
	{
		return Pin && !Pin->LinkedTo.IsEmpty();
	}
}

/** The round-trip gaps the Python DSL tracked under UE-383591, one case per ticket, run against the C++ DSL.
 *  The Python recipe read a graph and wrote the text back with force_rewrite; here the text is written back
 *  onto a cleared graph, or into a twin Blueprint for a function, so every node is created from the text. */
BEGIN_DEFINE_SPEC(FBlueprintDslConformanceSpec, "GraphDsl.Blueprint.Conformance", BlueprintDslTest::SpecFlags)
	FTempBlueprints Temp;
	TUniquePtr<UE::ToolsetRegistry::FToolCallExceptionHandler> Errors;

	UBlueprint* Make(const TCHAR* Name) { return Temp.Make(TEXT("GraphDslConformance"), Name); }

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

	FGraphDslReadResult Read(UBlueprint& Blueprint, const FString& Scope)
	{
		FGraphDslReadResult Result;
		Errors->CaptureErrorsIn([&Result, &Blueprint, &Scope]()
		{
			Result = UBlueprintDslToolset::Read(Blueprint.GetPathName(), Scope);
		});
		return Result;
	}

	FGraphDslWriteResult Write(UBlueprint& Blueprint, const FString& Dsl, const FString& Scope)
	{
		FGraphDslWriteResult Result;
		Errors->CaptureErrorsIn([&Result, &Blueprint, &Dsl, &Scope]()
		{
			Result = UBlueprintDslToolset::Write(Blueprint.GetPathName(), Dsl, Scope);
		});
		return Result;
	}

	// Fails unless the pending tool error contains each of Parts; returns the error.
	FString ExpectError(const FString& When, const TArray<FString>& Parts)
	{
		const FString Error = TakeError();
		TestFalse(FString::Printf(TEXT("%s is refused"), *When), Error.IsEmpty());
		for (const FString& Part : Parts)
		{
			TestTrue(FString::Printf(TEXT("%s: the error names %s (got: %s)"), *When, *Part, *Error), Error.Contains(Part, ESearchCase::CaseSensitive));
		}
		return Error;
	}

	/** Writes Dsl into Scope and reads Scope back into OutRead. The text the write reports as canonical must be
	 *  what the read returns: an engine-made change the text does not show would break that. */
	bool WriteThenRead(UBlueprint& Blueprint, const FString& Dsl, const FString& Scope, FString& OutRead, const FString& Step)
	{
		const FGraphDslWriteResult Written = Write(Blueprint, Dsl, Scope);
		if (!TestEqualSensitive(FString::Printf(TEXT("%s writes"), *Step), TakeError(), FString()))
		{
			return false;
		}
		OutRead = Read(Blueprint, Scope).Dsl;
		if (!TestEqualSensitive(FString::Printf(TEXT("%s reads back"), *Step), TakeError(), FString()))
		{
			return false;
		}
		return TestEqualSensitive(FString::Printf(TEXT("%s: the read is the text the write reported"), *Step),
			OutRead, Written.bDslOmitted ? Dsl : Written.Dsl);
	}

	/** The Python force_rewrite recipe over the event graph: reads Scope, clears the page, writes the text back so
	 *  every node is created from it, and expects the same text again. The page then holds only that text, so the
	 *  write goes to the whole graph, which creates an entry that an entry scope would have to find. Returns the text. */
	FString ExpectRewritesFromScratch(UBlueprint& Blueprint, const FString& Scope)
	{
		const FString First = Read(Blueprint, Scope).Dsl;
		if (!TestEqualSensitive(TEXT("the graph reads"), TakeError(), FString()))
		{
			return FString();
		}
		ClearPage(Blueprint);
		FString Second;
		if (WriteThenRead(Blueprint, First, GraphScope(), Second, TEXT("the rewrite from scratch")))
		{
			TestEqualSensitive(TEXT("the rewrite from scratch reads back the same"), Second, First);
		}
		return First;
	}

	/** Clears the event graph outside any write, as an editor user might. Nothing a write does is involved, so the read
	 *  session is dropped too: the next write is a rebuild from the text alone. */
	static void ClearPage(UBlueprint& Blueprint)
	{
		ClearEventGraphs(Blueprint);
		UE::GraphDsl::FGraphDslService::Get().GetSessionManager().InvalidateAsset(Blueprint.GetPathName());
	}

	// The one node of Class on the event graph, or null with an error.
	UEdGraphNode* SoleOf(UBlueprint& Blueprint, UClass* Class, const TCHAR* Step)
	{
		TArray<UEdGraphNode*> Found;
		for (UEdGraphNode* Node : EventGraphOf(Blueprint).Nodes)
		{
			if (Node && Node->IsA(Class))
			{
				Found.Add(Node);
			}
		}
		return TestEqual(FString::Printf(TEXT("%s: one %s"), Step, *Class->GetName()), Found.Num(), 1) ? Found[0] : nullptr;
	}

	// The calls to FunctionName on the event graph.
	TArray<UK2Node_CallFunction*> CallsTo(UBlueprint& Blueprint, const TCHAR* FunctionName)
	{
		TArray<UK2Node_CallFunction*> Out;
		for (UK2Node_CallFunction* Call : NodesOfIn<UK2Node_CallFunction>(&EventGraphOf(Blueprint)))
		{
			if (Call->FunctionReference.GetMemberName() == FName(FunctionName))
			{
				Out.Add(Call);
			}
		}
		return Out;
	}

	// Fails for each result node of the function whose exec input or one of whose outputs is left unfed.
	void ExpectResultsFed(UBlueprint& Blueprint, const TCHAR* FunctionName, int32 ExpectedResults, const TCHAR* Step)
	{
		const TArray<UK2Node_FunctionResult*> Results = NodesOfIn<UK2Node_FunctionResult>(FindFunctionGraph(Blueprint, FunctionName));
		TestEqual(FString::Printf(TEXT("%s: result nodes"), Step), Results.Num(), ExpectedResults);
		for (const UK2Node_FunctionResult* Result : Results)
		{
			for (const UEdGraphPin* Pin : Result->Pins)
			{
				if (!Pin || Pin->Direction != EGPD_Input || Pin->bHidden)
				{
					continue;
				}
				const bool bExec = Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec;
				TestTrue(FString::Printf(TEXT("%s: %s.%s is fed (default '%s')"), Step, *Result->GetName(), *Pin->PinName.ToString(), *Pin->DefaultValue),
					IsWired(Pin) || (!bExec && !Pin->DefaultValue.IsEmpty()));
			}
		}
	}
END_DEFINE_SPEC(FBlueprintDslConformanceSpec)

void FBlueprintDslConformanceSpec::Define()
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

	// Gap 10: a value return in a function that has no outputs is refused, never dropped without a word.
	It(TEXT("397176"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("NoResult"));
		AddOwnFunction(Blueprint, TEXT("DslPick"), TEXT("Test"));
		const UEdGraph* Function = FindFunctionGraph(Blueprint, TEXT("DslPick"));
		const int32 NodesBefore = Function ? Function->Nodes.Num() : 0;
		for (const TCHAR* Value : { TEXT("5"), TEXT("(select `bool` (`KismetMathLibrary.RandomBool`) :`false` 1 :`true` 2)") })
		{
			const FString When = FString::Printf(TEXT("a return of %s from a function with no outputs"), Value);
			Write(Blueprint, FString::Printf(TEXT("(fn `DslPick`\n  (return %s))\n"), Value), TEXT("DslPick"));
			ExpectError(When, { TEXT("return") });
			TestEqual(FString::Printf(TEXT("%s leaves the function as it was"), *When), Function ? Function->Nodes.Num() : -1, NodesBefore);
		}
		TestEqual(TEXT("no result node appears"), NodesOfIn<UK2Node_FunctionResult>(Function).Num(), 0);
	});

	// Gap 11: every return a write makes has its exec input and its value fed, after a branch and on the fall-through.
	It(TEXT("397177"), [this]()
	{
		const TPair<const TCHAR*, FString> Cases[] = {
			{ TEXT("a guarded return before the fall-through return"), TEXT(
				"(fn `DslPick`\n"
				"  (returns (Out :type Integer))\n"
				"  (if (`KismetMathLibrary.RandomBool`)\n"
				"    (return 1))\n"
				"  (return 2))\n") },
			{ TEXT("a return in each arm"), TEXT(
				"(fn `DslPick`\n"
				"  (returns (Out :type Integer))\n"
				"  (if (`KismetMathLibrary.RandomBool`)\n"
				"    (return 1)\n"
				"    (else\n"
				"      (return 2))))\n") },
			{ TEXT("one return after an if with no else"), TEXT(
				"(fn `DslPick`\n"
				"  (returns (Out :type Integer))\n"
				"  (if (`KismetMathLibrary.RandomBool`)\n"
				"    (`KismetSystemLibrary.PrintString` \"then\"))\n"
				"  (return 3))\n") },
		};
		const int32 Results[] = { 2, 2, 1 };
		int32 Index = 0;
		for (const TPair<const TCHAR*, FString>& Case : Cases)
		{
			const int32 Expected = Results[Index++];
			UBlueprint& Blueprint = *Make(*FString::Printf(TEXT("Returns%d"), Index));
			AddOwnFunction(Blueprint, TEXT("DslPick"), TEXT("Test"), {}, { { TEXT("Out"), IntType() } });
			FString Dsl;
			if (!WriteThenRead(Blueprint, Case.Value, TEXT("DslPick"), Dsl, Case.Key))
			{
				continue;
			}
			ExpectResultsFed(Blueprint, TEXT("DslPick"), Expected, Case.Key);
			UBlueprint& Twin = *Make(*FString::Printf(TEXT("ReturnsTwin%d"), Index));
			AddOwnFunction(Twin, TEXT("DslPick"), TEXT("Test"), {}, { { TEXT("Out"), IntType() } });
			FString Again;
			const FString Step = FString::Printf(TEXT("%s, rewritten into a twin"), Case.Key);
			if (WriteThenRead(Twin, Dsl, TEXT("DslPick"), Again, Step))
			{
				TestEqualSensitive(FString::Printf(TEXT("%s reads back the same"), *Step), Again, Dsl);
				ExpectResultsFed(Twin, TEXT("DslPick"), Expected, *Step);
			}
			FKismetEditorUtilities::CompileBlueprint(&Twin);
			TestEqual(FString::Printf(TEXT("%s compiles"), *Step), static_cast<int32>(Twin.Status), static_cast<int32>(BS_UpToDate));
		}
	});

	/** Gap 12: an unresolved node's diagnostic names it as it is. The marker is one '|' before the node's title, so
	 *  only that pipe comes off; a title that itself starts with '|' keeps its own. */
	It(TEXT("397178"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("Piped"));
		AddOwnFunction(Blueprint, TEXT("DslGone"), TEXT("Test"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		AddCustomEvent(Blueprint, ConformanceEntry, {});
		UK2Node_CustomEvent* Event = NodesOfIn<UK2Node_CustomEvent>(&Graph).Num() == 1 ? NodesOfIn<UK2Node_CustomEvent>(&Graph)[0] : nullptr;
		UK2Node_CallFunction* Call = NewObject<UK2Node_CallFunction>(&Graph);
		Call->FunctionReference.SetSelfMember(TEXT("DslGone"));
		Graph.AddNode(Call, /*bFromUI*/ false, /*bSelectNewNode*/ false);
		Call->CreateNewGuid();
		Call->PostPlacedNewNode();
		Call->AllocateDefaultPins();
		if (!TestNotNull(TEXT("the event"), Event))
		{
			return;
		}
		check(Event);
		Event->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output)->MakeLinkTo(Call->FindPin(UEdGraphSchema_K2::PN_Execute, EGPD_Input));
		FBlueprintEditorUtils::RemoveGraph(&Blueprint, FindFunctionGraph(Blueprint, TEXT("DslGone")));
		// What a palette id doubling its leading pipe would leave: a member whose own name starts with '|'.
		Call->FunctionReference.SetSelfMember(TEXT("|DslGone"));
		const FString TypeId = UE::GraphDsl::BlueprintDsl::FBlueprintDslOps().GetNodeInfo(Call).TypeId;
		if (!TestTrue(FString::Printf(TEXT("the marker doubles the pipe (got %s)"), *TypeId), TypeId.StartsWith(TEXT("||"), ESearchCase::CaseSensitive)))
		{
			return;
		}
		Read(Blueprint, GraphScope());
		const FString Error = ExpectError(TEXT("reading the unresolved node"), { FString::Printf(TEXT("\"%s\""), *TypeId.Mid(1)) });
		TestFalse(TEXT("the diagnostic does not drop the title's own pipe"), Error.Contains(FString::Printf(TEXT("\"%s\""), *TypeId.Mid(2)), ESearchCase::CaseSensitive));
	});

	// Gap 9: a written select is a fully built node: bool options read False/True, an enum index grows its entries.
	It(TEXT("397179"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("Select"));
		AddReasonVariable(Blueprint);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Scope = EntryScope(ConformanceEntry);
		FString Dsl;
		if (!WriteThenRead(Blueprint, EntryDoc(TEXT("(`KismetSystemLibrary.PrintString` (select `bool` (`KismetMathLibrary.RandomBool`) :`false` \"no\" :`true` \"yes\"))")),
			Scope, Dsl, TEXT("the bool select")))
		{
			return;
		}
		auto ExpectBoolOptions = [this, &Blueprint](const TCHAR* Step)
		{
			UK2Node_Select* Select = Cast<UK2Node_Select>(SoleOf(Blueprint, UK2Node_Select::StaticClass(), Step));
			TArray<UEdGraphPin*> Options;
			if (Select)
			{
				Select->GetOptionPins(Options);
			}
			if (TestEqual(FString::Printf(TEXT("%s: two options"), Step), Options.Num(), 2))
			{
				TestEqual(FString::Printf(TEXT("%s: the first option reads False"), Step), Options[0]->PinFriendlyName.ToString(), FString(TEXT("False")));
				TestEqual(FString::Printf(TEXT("%s: the second option reads True"), Step), Options[1]->PinFriendlyName.ToString(), FString(TEXT("True")));
				TestEqual(FString::Printf(TEXT("%s: the true option holds yes"), Step), Options[1]->DefaultValue, FString(TEXT("yes")));
			}
		};
		ExpectBoolOptions(TEXT("written"));
		ExpectRewritesFromScratch(Blueprint, Scope);
		ExpectBoolOptions(TEXT("rewritten"));

		ClearPage(Blueprint);
		if (!WriteThenRead(Blueprint, EntryDoc(TEXT("(`KismetSystemLibrary.PrintString` (select `/Script/Engine.EEndPlayReason` (`self.DslReason`) :`Destroyed` \"gone\" :`Quit` \"quit\"))")),
			Scope, Dsl, TEXT("the enum select")))
		{
			return;
		}
		ExpectRewritesFromScratch(Blueprint, Scope);
		UK2Node_Select* Select = Cast<UK2Node_Select>(SoleOf(Blueprint, UK2Node_Select::StaticClass(), TEXT("the enum select rewritten")));
		TArray<UEdGraphPin*> Options;
		if (Select)
		{
			Select->GetOptionPins(Options);
		}
		TestEqual(TEXT("one option per enum entry"), Options.Num(), StaticEnum<EEndPlayReason::Type>()->NumEnums() - 1);
	});

	// Gap 1: a split struct output reads and writes back from scratch, though a created node has the unsplit pin.
	It(TEXT("397180"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("Split"));
		UEdGraph& Graph = EventGraphOf(Blueprint);
		AddCustomEvent(Blueprint, ConformanceEntry, {});
		UK2Node_CustomEvent* Event = NodesOfIn<UK2Node_CustomEvent>(&Graph).Num() == 1 ? NodesOfIn<UK2Node_CustomEvent>(&Graph)[0] : nullptr;
		auto Spawn = [&Graph](UClass* Owner, FName Function)
		{
			UK2Node_CallFunction* Node = NewObject<UK2Node_CallFunction>(&Graph);
			Node->FunctionReference.SetExternalMember(Function, Owner);
			Graph.AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			Node->CreateNewGuid();
			Node->PostPlacedNewNode();
			Node->AllocateDefaultPins();
			return Node;
		};
		UK2Node_CallFunction* Scale = Spawn(AActor::StaticClass(), GET_FUNCTION_NAME_CHECKED(AActor, GetActorScale3D));
		UK2Node_CallFunction* PrintX = Spawn(UKismetSystemLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, PrintString));
		UK2Node_CallFunction* PrintZ = Spawn(UKismetSystemLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, PrintString));
		UK2Node_CallFunction* ToStringX = Spawn(UKismetStringLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetStringLibrary, Conv_DoubleToString));
		UK2Node_CallFunction* ToStringZ = Spawn(UKismetStringLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetStringLibrary, Conv_DoubleToString));
		if (!TestNotNull(TEXT("the event"), Event))
		{
			return;
		}
		check(Event);
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
		Schema->SplitPin(Scale->GetReturnValuePin(), /*bNotify*/ false);
		const UEdGraphPin* ScaleX = Scale->FindPin(TEXT("ReturnValue_X"), EGPD_Output);
		const UEdGraphPin* ScaleZ = Scale->FindPin(TEXT("ReturnValue_Z"), EGPD_Output);
		if (!TestNotNull(TEXT("the split X pin"), ScaleX) || !TestNotNull(TEXT("the split Z pin"), ScaleZ))
		{
			return;
		}
		TestTrue(TEXT("X feeds the first print"), Schema->TryCreateConnection(Scale->FindPin(TEXT("ReturnValue_X"), EGPD_Output), ToStringX->FindPin(TEXT("InDouble"), EGPD_Input))
			&& Schema->TryCreateConnection(ToStringX->GetReturnValuePin(), PrintX->FindPin(TEXT("InString"), EGPD_Input)));
		TestTrue(TEXT("Z feeds the second print"), Schema->TryCreateConnection(Scale->FindPin(TEXT("ReturnValue_Z"), EGPD_Output), ToStringZ->FindPin(TEXT("InDouble"), EGPD_Input))
			&& Schema->TryCreateConnection(ToStringZ->GetReturnValuePin(), PrintZ->FindPin(TEXT("InString"), EGPD_Input)));
		TestTrue(TEXT("the prints run in order"), Schema->TryCreateConnection(Event->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output), PrintX->GetExecPin())
			&& Schema->TryCreateConnection(PrintX->GetThenPin(), PrintZ->GetExecPin()));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Scope = EntryScope(ConformanceEntry);
		const FString Split = Read(Blueprint, Scope).Dsl;
		if (!TestEqualSensitive(TEXT("the split output reads"), TakeError(), FString()))
		{
			return;
		}
		TestTrue(FString::Printf(TEXT("the read breaks the scale:\n%s"), *Split), Split.Contains(TEXT("`self.GetActorScale3D`")) && Split.Contains(TEXT("_returnvalue_z")));
		/** A created node has the unsplit pin, so the text writes a Break of it, which reads back in the shorter form a
		 *  Break node takes; from there the text is stable. */
		ClearPage(Blueprint);
		FString Rewritten;
		if (!WriteThenRead(Blueprint, Split, GraphScope(), Rewritten, TEXT("the split read rewritten from scratch")))
		{
			return;
		}
		AddInfo(FString::Printf(TEXT("The split read:\n%s\nreads back after a rewrite from scratch as:\n%s"), *Split, *Rewritten));
		ExpectRewritesFromScratch(Blueprint, Scope);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		TestEqual(TEXT("the rewritten Blueprint compiles"), static_cast<int32>(Blueprint.Status), static_cast<int32>(BS_UpToDate));
		TestEqual(TEXT("both prints are kept"), CallsTo(Blueprint, TEXT("PrintString")).Num(), 2);
	});

	// Gap 8: a Make Array with five elements writes from scratch with five element pins.
	It(TEXT("397181"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("Grown"));
		const FString Scope = EntryScope(ConformanceEntry);
		FString Dsl;
		if (!WriteThenRead(Blueprint, EntryDoc(TEXT("(`KismetSystemLibrary.PrintString` (`KismetStringLibrary.JoinStringArray` (`|MakeArray` \"a\" \"b\" \"c\" \"d\" \"e\")))")),
			Scope, Dsl, TEXT("the five-element array")))
		{
			return;
		}
		ExpectRewritesFromScratch(Blueprint, Scope);
		const UK2Node_MakeArray* Array = Cast<UK2Node_MakeArray>(SoleOf(Blueprint, UK2Node_MakeArray::StaticClass(), TEXT("rewritten")));
		int32 Elements = 0;
		FString Values;
		for (const UEdGraphPin* Pin : Array ? Array->Pins : TArray<UEdGraphPin*>())
		{
			if (Pin && Pin->Direction == EGPD_Input && !Pin->bHidden)
			{
				++Elements;
				Values += Pin->DefaultValue;
			}
		}
		TestEqual(TEXT("five element pins"), Elements, 5);
		TestEqual(TEXT("each element holds its value"), Values, FString(TEXT("abcde")));
	});

	// Gap 6: string and name switches write, with one case pin per case keyword.
	It(TEXT("397182"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("Switches"));
		const FString Scope = EntryScope(ConformanceEntry);
		const FString StringSwitch = FString::Printf(TEXT(
			"(switch `string` (`KismetSystemLibrary.GetDisplayName` self)\n"
			"    (:`Alpha` %s)\n"
			"    (:`Beta` %s)\n"
			"    (:`Default` %s))"), *Print(TEXT("a")), *Print(TEXT("b")), *Print(TEXT("other")));
		FString Dsl;
		if (WriteThenRead(Blueprint, EntryDoc(StringSwitch), Scope, Dsl, TEXT("the string switch")))
		{
			ExpectRewritesFromScratch(Blueprint, Scope);
			const UK2Node_SwitchString* Switch = Cast<UK2Node_SwitchString>(SoleOf(Blueprint, UK2Node_SwitchString::StaticClass(), TEXT("the string switch")));
			TestEqual(TEXT("the string switch has its cases"), Switch ? CaseNames(Switch->PinNames) : FString(), FString(TEXT("Alpha, Beta")));
			TestTrue(TEXT("the Beta case runs its print"), Switch && IsWired(Switch->FindPin(TEXT("Beta"), EGPD_Output)));
		}
		ClearPage(Blueprint);
		const FString NameSwitch = FString::Printf(TEXT(
			"(switch `name` (`KismetStringLibrary.Conv_StringToName` (`KismetSystemLibrary.GetDisplayName` self))\n"
			"    (:`Alpha` %s)\n"
			"    (:`Beta` %s))"), *Print(TEXT("a")), *Print(TEXT("b")));
		if (WriteThenRead(Blueprint, EntryDoc(NameSwitch), Scope, Dsl, TEXT("the name switch")))
		{
			ExpectRewritesFromScratch(Blueprint, Scope);
			const UK2Node_SwitchName* Switch = Cast<UK2Node_SwitchName>(SoleOf(Blueprint, UK2Node_SwitchName::StaticClass(), TEXT("the name switch")));
			TestEqual(TEXT("the name switch has its cases"), Switch ? CaseNames(Switch->PinNames) : FString(), FString(TEXT("Alpha, Beta")));
		}
	});

	// Gap 4: a MultiGate reads, and its text writes it from scratch.
	It(TEXT("397183"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("MultiGate"));
		const FString Scope = EntryScope(ConformanceEntry);
		FString Dsl;
		if (!WriteThenRead(Blueprint, EntryDoc(FString::Printf(TEXT("(`|MultiGate` :`Loop` true\n    (:`Out 0` %s)\n    (:`Out 1` %s))"), *Print(TEXT("first")), *Print(TEXT("second")))),
			Scope, Dsl, TEXT("the MultiGate")))
		{
			return;
		}
		ExpectRewritesFromScratch(Blueprint, Scope);
		const UK2Node_MultiGate* Gate = Cast<UK2Node_MultiGate>(SoleOf(Blueprint, UK2Node_MultiGate::StaticClass(), TEXT("rewritten")));
		TArray<UEdGraphPin*> Outs;
		for (UEdGraphPin* Pin : Gate ? Gate->Pins : TArray<UEdGraphPin*>())
		{
			if (Pin && Pin->Direction == EGPD_Output && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec && Pin->PinName.ToString().StartsWith(TEXT("Out ")))
			{
				Outs.Add(Pin);
			}
		}
		TestEqual(TEXT("two gate outputs"), Outs.Num(), 2);
		TestTrue(TEXT("each output runs its print"), Outs.Num() == 2 && IsWired(Outs[0]) && IsWired(Outs[1]));
	});

	/** Gap 13: the pure IsValid and the IsValid macro are two references, so a boolean context gets the pure call, and
	 *  the macro, which has no value, is refused where a value is read instead of leaving fragments. */
	It(TEXT("397184"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("IsValid"));
		AddVariable(Blueprint, TEXT("DslTarget"), ObjectType(AActor::StaticClass()));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Scope = EntryScope(ConformanceEntry);
		FString Dsl;
		if (WriteThenRead(Blueprint, EntryDoc(FString::Printf(TEXT("(if (or (not (`KismetSystemLibrary.IsValid` (`self.DslTarget`))) (`KismetMathLibrary.RandomBool`))\n    %s)"), *Print(TEXT("missing")))),
			Scope, Dsl, TEXT("the pure IsValid in a boolean")))
		{
			ExpectRewritesFromScratch(Blueprint, Scope);
			TestEqual(TEXT("one pure IsValid call"), CallsTo(Blueprint, TEXT("IsValid")).Num(), 1);
			TestEqual(TEXT("no IsValid macro"), NodesOfIn<UK2Node_MacroInstance>(&EventGraphOf(Blueprint)).Num(), 0);
		}
		ClearPage(Blueprint);
		const FString Macro = FString(UE::BlueprintGraph::StandardMacrosLibraryPath) + UE::BlueprintReferences::MemberSeparator + TEXT("IsValid");
		Write(Blueprint, EntryDoc(FString::Printf(TEXT("(if (`%s` (`self.DslTarget`))\n    %s)"), *Macro, *Print(TEXT("valid")))), Scope);
		ExpectError(TEXT("the IsValid macro as a condition"), {});
		TestEqual(TEXT("the refused write leaves the page empty"), EventGraphOf(Blueprint).Nodes.Num(), 0);
	});

	// UE-397185 has no entry in the gaps document; see the landing notes.

	// Gap 14: null writes and reads back as an object reference: a cleared setter and a comparison against none.
	It(TEXT("397186"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("Null"));
		AddVariable(Blueprint, TEXT("DslTarget"), ObjectType(AActor::StaticClass()));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Scope = EntryScope(ConformanceEntry);
		FString Dsl;
		if (!WriteThenRead(Blueprint, EntryDoc(FString::Printf(TEXT("(set `self.DslTarget` null)\n  (if (== (`self.DslTarget`) null)\n    %s)"), *Print(TEXT("none")))),
			Scope, Dsl, TEXT("null on a setter and in a comparison")))
		{
			return;
		}
		TestTrue(FString::Printf(TEXT("the read spells null twice:\n%s"), *Dsl), Dsl.Contains(TEXT("(set `self.DslTarget` null)")) && Dsl.Contains(TEXT(" null)")));
		ExpectRewritesFromScratch(Blueprint, Scope);
		const UK2Node_VariableSet* Set = Cast<UK2Node_VariableSet>(SoleOf(Blueprint, UK2Node_VariableSet::StaticClass(), TEXT("rewritten")));
		const UEdGraphPin* Value = Set ? Set->FindPin(TEXT("DslTarget"), EGPD_Input) : nullptr;
		TestTrue(TEXT("the setter's value is unwired and empty"), Value && !IsWired(Value) && Value->DefaultObject == nullptr && Value->DefaultValue.IsEmpty());
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		TestEqual(TEXT("the Blueprint compiles"), static_cast<int32>(Blueprint.Status), static_cast<int32>(BS_UpToDate));
	});

	// Gap 16: a statement's outputs are bound by their pin names, so the text says which output each name captured.
	It(TEXT("397187"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("Outputs"));
		AddOwnFunction(Blueprint, TEXT("DslTwo"), TEXT("Test"), {}, { { TEXT("Count"), IntType() }, { TEXT("Found"), BoolType() } });
		const FString Scope = EntryScope(ConformanceEntry);
		FString Dsl;
		if (!WriteThenRead(Blueprint, EntryDoc(TEXT(
			"(bind _two (`self.DslTwo`))\n"
			"  (if (.Found _two)\n"
			"    (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_IntToString` (.Count _two))))")),
			Scope, Dsl, TEXT("reads of both outputs")))
		{
			return;
		}
		TestTrue(FString::Printf(TEXT("the read binds each output by its pin's name:\n%s"), *Dsl), Dsl.Contains(TEXT("(bind (_count _found) (`self.DslTwo`))")));
		ExpectRewritesFromScratch(Blueprint, Scope);
		const TArray<UK2Node_CallFunction*> Calls = CallsTo(Blueprint, TEXT("DslTwo"));
		const UK2Node_CallFunction* Call = Calls.Num() == 1 ? Calls[0] : nullptr;
		TestTrue(TEXT("Found is wired"), Call && IsWired(Call->FindPin(TEXT("Found"), EGPD_Output)));
		TestTrue(TEXT("Count is wired"), Call && IsWired(Call->FindPin(TEXT("Count"), EGPD_Output)));
	});

	// Gap 15: an output removed by hand and declared again through the text leaves another Blueprint's caller compiling.
	It(TEXT("397188"), [this]()
	{
		// The checked messages are the compiler's English text.
		BlueprintDslTest::FScopedEnglishMessages English;
		UBlueprint& Callee = *Make(TEXT("Callee"));
		AddOwnFunction(Callee, TEXT("DslPick"), TEXT("Test"), {}, { { TEXT("Out"), IntType() } });
		FString Dsl;
		if (!WriteThenRead(Callee, TEXT("(fn `DslPick`\n  (returns (Out :type Integer))\n  (return 1))\n"), TEXT("DslPick"), Dsl, TEXT("the callee")))
		{
			return;
		}
		UBlueprint& Caller = *Make(TEXT("Caller"));
		AddObjectVariable(Caller, TEXT("DslPeer"), Callee.GeneratedClass, false);
		FKismetEditorUtilities::CompileBlueprint(&Caller);
		const FString ClassRef = UE::BlueprintReferences::GetTypeReference(*Callee.GeneratedClass.Get());
		if (!WriteThenRead(Caller, EntryDoc(FString::Printf(TEXT("(`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_IntToString` (`%s.DslPick` (`self.DslPeer`))))"), *ClassRef)),
			EntryScope(ConformanceEntry), Dsl, TEXT("the caller")))
		{
			return;
		}
		auto CallerOut = [this, &Caller](const TCHAR* Step) -> const UEdGraphPin*
		{
			const TArray<UK2Node_CallFunction*> Calls = CallsTo(Caller, TEXT("DslPick"));
			TestEqual(FString::Printf(TEXT("%s: one call to DslPick"), Step), Calls.Num(), 1);
			return Calls.Num() == 1 ? Calls[0]->FindPin(TEXT("Out"), EGPD_Output) : nullptr;
		};
		/** A cancelled tool call took the output away: the result node loses its pin and the callee recompiles, which
		 *  recompiles the caller against the orphaned pin. That error is the broken state the case starts from. */
		AddExpectedErrorPlain(TEXT("In use pin  Out  no longer exists on node  DslPick"), EAutomationExpectedErrorFlags::Contains, 0);
		for (UK2Node_FunctionResult* Result : NodesOfIn<UK2Node_FunctionResult>(FindFunctionGraph(Callee, TEXT("DslPick"))))
		{
			Result->RemoveUserDefinedPinByName(TEXT("Out"));
		}
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(&Callee);
		FKismetEditorUtilities::CompileBlueprint(&Callee);
		auto Describe = [](const UEdGraphPin* Pin)
		{
			return Pin ? FString::Printf(TEXT("links %d, orphaned %d"), Pin->LinkedTo.Num(), Pin->bOrphanedPin ? 1 : 0) : FString(TEXT("no pin"));
		};
		AddInfo(FString::Printf(TEXT("After the output was removed, the caller's Out: %s"), *Describe(CallerOut(TEXT("removed")))));
		if (!WriteThenRead(Callee, TEXT("(fn `DslPick`\n  (returns (Out :type Integer))\n  (return 1))\n"), TEXT("DslPick"), Dsl, TEXT("declaring the output again")))
		{
			return;
		}
		AddInfo(FString::Printf(TEXT("After the output was declared again, the caller's Out: %s; the callee reads:\n%s"), *Describe(CallerOut(TEXT("declared"))), *Dsl));
		FKismetEditorUtilities::CompileBlueprint(&Callee);
		FKismetEditorUtilities::CompileBlueprint(&Caller);
		const UEdGraphPin* Out = CallerOut(TEXT("after the output returns"));
		TestTrue(TEXT("the caller's output is wired and not orphaned"), Out && IsWired(Out) && !Out->bOrphanedPin);
		TestEqual(TEXT("the caller compiles"), static_cast<int32>(Caller.Status), static_cast<int32>(BS_UpToDate));
	});

	// Gap 5: members of one name on different owners are told apart by their owner and write back to their own nodes.
	It(TEXT("397189"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("SameName"));
		AddOwnFunction(Blueprint, TEXT("PrintString"), TEXT("Test"));
		const FString Scope = EntryScope(ConformanceEntry);
		FString Dsl;
		if (!WriteThenRead(Blueprint, EntryDoc(FString::Printf(TEXT("(`self.PrintString`)\n  %s"), *Print(TEXT("library")))), Scope, Dsl, TEXT("two members named PrintString")))
		{
			return;
		}
		TestTrue(FString::Printf(TEXT("the read names both owners:\n%s"), *Dsl), Dsl.Contains(TEXT("(`self.PrintString`)")) && Dsl.Contains(TEXT("(`KismetSystemLibrary.PrintString` \"library\")")));
		ExpectRewritesFromScratch(Blueprint, Scope);
		int32 Own = 0;
		int32 Library = 0;
		for (const UK2Node_CallFunction* Call : CallsTo(Blueprint, TEXT("PrintString")))
		{
			const UFunction* Target = Call->GetTargetFunction();
			Own += Target && Target->GetOuter() == Blueprint.SkeletonGeneratedClass ? 1 : 0;
			Library += Target && Target->GetOuter() == UKismetSystemLibrary::StaticClass() ? 1 : 0;
		}
		TestEqual(TEXT("one call to the Blueprint's own PrintString"), Own, 1);
		TestEqual(TEXT("one call to the library's PrintString"), Library, 1);
	});

	/** Gap 7: a getter whose variable is gone reads as written (D-14) and the edit path claims it, so writing the read back
	 *  and writing another entry both keep it. Only a rewrite from scratch has to create it, and that is refused naming
	 *  the variable rather than failing somewhere else. */
	It(TEXT("397190"), [this]()
	{
		// The checked messages are the compiler's English text.
		BlueprintDslTest::FScopedEnglishMessages English;
		UBlueprint& Blueprint = *Make(TEXT("Dangling"));
		AddVariable(Blueprint, TEXT("DslScore"), IntType());
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Scope = EntryScope(ConformanceEntry);
		FString Dsl;
		if (!WriteThenRead(Blueprint, EntryDoc(TEXT("(`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_IntToString` (`self.DslScore`)))")), Scope, Dsl, TEXT("the getter")))
		{
			return;
		}
		auto OtherDoc = [](const TCHAR* Text)
		{
			return FString::Printf(TEXT("(event `DslOther`\n  %s)\n"), *Print(Text));
		};
		Write(Blueprint, OtherDoc(TEXT("before")), GraphScope());
		TestEqualSensitive(TEXT("another entry writes"), TakeError(), FString());
		UK2Node_VariableGet* Get = Cast<UK2Node_VariableGet>(SoleOf(Blueprint, UK2Node_VariableGet::StaticClass(), TEXT("written")));
		if (!Get)
		{
			return;
		}
		// The variable was replaced, leaving the getter pointing at a name and GUID no member, component or local has.
		AddExpectedErrorPlain(TEXT("The property associated with  Dsl Score  could not be found"), EAutomationExpectedErrorFlags::Contains, -1);
		const int32 VariableIndex = FBlueprintEditorUtils::FindNewVariableIndex(&Blueprint, TEXT("DslScore"));
		if (!TestNotEqual(TEXT("the variable exists"), VariableIndex, static_cast<int32>(INDEX_NONE)))
		{
			return;
		}
		Blueprint.Modify();
		Blueprint.NewVariables[VariableIndex].VarName = TEXT("DslScoreNew");
		Blueprint.NewVariables[VariableIndex].VarGuid = FGuid::NewGuid();
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(&Blueprint);
		if (!TestNull(TEXT("the getter's variable is gone"), Get->GetPropertyForVariable()))
		{
			return;
		}
		const FString Dangling = Read(Blueprint, Scope).Dsl;
		if (!TestEqualSensitive(TEXT("the dangling getter reads"), TakeError(), FString()))
		{
			return;
		}
		TestTrue(FString::Printf(TEXT("the read names the variable:\n%s"), *Dangling), Dangling.Contains(TEXT("(`self.DslScore`)")));
		Write(Blueprint, Dangling, Scope);
		TestEqualSensitive(TEXT("writing the read back succeeds"), TakeError(), FString());
		TestTrue(TEXT("writing the read back keeps the getter"), EventGraphOf(Blueprint).Nodes.Contains(Get));
		Write(Blueprint, OtherDoc(TEXT("after")), EntryScope(TEXT("DslOther")));
		TestEqualSensitive(TEXT("a write to the other entry succeeds"), TakeError(), FString());
		TestTrue(TEXT("a write to the other entry keeps the getter"), EventGraphOf(Blueprint).Nodes.Contains(Get));
		TestNotNull(TEXT("the other entry took the write"), PrintOf(Blueprint, TEXT("after")));
		ClearPage(Blueprint);
		Write(Blueprint, Dangling, GraphScope());
		ExpectError(TEXT("rewriting the dangling read from scratch"), { TEXT("DslScore") });
	});

	// Gap 3: a connection the engine converts is written with its conversion, so the first read is the written text.
	It(TEXT("397191"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("Autocast"));
		AddVariable(Blueprint, TEXT("DslScore"), IntType());
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Scope = EntryScope(ConformanceEntry);
		FString Dsl;
		if (!WriteThenRead(Blueprint, EntryDoc(TEXT("(`KismetSystemLibrary.PrintString` (`self.DslScore`))")), Scope, Dsl, TEXT("an integer into a string pin")))
		{
			return;
		}
		const FString Read = ExpectRewritesFromScratch(Blueprint, Scope);
		AddInfo(FString::Printf(TEXT("The integer into a string pin reads as:\n%s"), *Read));
	});
}

} // namespace BlueprintDslConformanceTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
