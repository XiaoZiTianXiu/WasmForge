// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslTestFixture.h"
#include "BlueprintDslToolset.h"

#include "K2Node_CustomEvent.h"
#include "K2Node_Knot.h"
#include "K2Node_VariableGet.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslMultiLinkTestScope
{

using namespace BlueprintDslTest;

namespace
{
	const TCHAR* MultiLinkEntry = TEXT("DslMultiLink");

	// The K2_DestroyActor call's target pin.
	UEdGraphPin* DestroyTarget(UEdGraph& Graph)
	{
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
			if (Call && Call->GetTargetFunction() && Call->GetTargetFunction()->GetFName() == TEXT("K2_DestroyActor"))
			{
				return GetDefault<UEdGraphSchema_K2>()->FindSelfPin(*Node, EGPD_Input);
			}
		}
		return nullptr;
	}

	// The names of the variables whose getters feed Pin, in link order.
	FString SourceVariables(const UEdGraphPin* Pin)
	{
		TArray<FString> Names;
		for (const UEdGraphPin* Linked : Pin ? Pin->LinkedTo : TArray<UEdGraphPin*>())
		{
			const UK2Node_VariableGet* Get = Cast<UK2Node_VariableGet>(Linked->GetOwningNode());
			Names.Add(Get ? Get->GetVarName().ToString() : FString(TEXT("?")));
		}
		return FString::Join(Names, TEXT(", "));
	}
}

BEGIN_DEFINE_SPEC(FBlueprintDslMultiLinkSpec, "GraphDsl.Blueprint.MultiLink", BlueprintDslTest::SpecFlags)
	FTempBlueprints Temp;
	TUniquePtr<UE::ToolsetRegistry::FToolCallExceptionHandler> Errors;

	// Writes Dsl to the entry and returns the tool error, empty on success.
	FString WriteDsl(UBlueprint& Blueprint, const FString& Dsl)
	{
		Errors->CaptureErrorsIn([&Blueprint, &Dsl]()
		{
			UBlueprintDslToolset::Write(Blueprint.GetPathName(), Dsl, EntryScope(MultiLinkEntry));
		});
		const FString Error = Errors->GetException();
		Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
		return Error;
	}

	FString ReadEntry(UBlueprint& Blueprint)
	{
		FGraphDslReadResult Result;
		Errors->CaptureErrorsIn([&Result, &Blueprint]()
		{
			Result = UBlueprintDslToolset::Read(Blueprint.GetPathName(), EntryScope(MultiLinkEntry));
		});
		return Result.Dsl;
	}

	// A Blueprint whose entry destroys DslFirst, with a DslSecond getter wired into the same target pin by hand.
	UBlueprint* MakeTwoTargets()
	{
		UBlueprint& Blueprint = *Temp.Make(TEXT("GraphDslMultiLink"), TEXT("TwoTargets"));
		AddObjectVariable(Blueprint, TEXT("DslFirst"), AActor::StaticClass(), false);
		AddObjectVariable(Blueprint, TEXT("DslSecond"), AActor::StaticClass(), false);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Error = WriteDsl(Blueprint, FString::Printf(
			TEXT("(event `%s`\n  (`self.K2_DestroyActor` (`self.DslFirst`)))\n"), MultiLinkEntry));
		if (!TestEqualSensitive(TEXT("the single-target entry writes"), Error, FString()))
		{
			return nullptr;
		}
		UEdGraph& Graph = *FBlueprintEditorUtils::FindEventGraph(&Blueprint);
		UEdGraphPin* Target = DestroyTarget(Graph);
		if (!TestNotNull(TEXT("the destroy call"), Target))
		{
			return nullptr;
		}
		FGraphNodeCreator<UK2Node_VariableGet> Creator(Graph);
		UK2Node_VariableGet* Second = Creator.CreateNode();
		Second->VariableReference.SetSelfMember(TEXT("DslSecond"));
		Creator.Finalize();
		UEdGraphPin* Value = Second->GetValuePin();
		if (!TestTrue(TEXT("the second getter wires into the target"), Value && GetDefault<UEdGraphSchema_K2>()->TryCreateConnection(Value, Target)))
		{
			return nullptr;
		}
		TestEqual(TEXT("the target has both links"), SourceVariables(Target), FString(TEXT("DslFirst, DslSecond")));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		return &Blueprint;
	}
END_DEFINE_SPEC(FBlueprintDslMultiLinkSpec)

void FBlueprintDslMultiLinkSpec::Define()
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

	// Every source of a multi-link input reads, and writing the read keeps every link.
	It(TEXT("RoundTripsEverySource"), [this]()
	{
		UBlueprint* Blueprint = MakeTwoTargets();
		if (!Blueprint)
		{
			return;
		}
		const FString Read = ReadEntry(*Blueprint);
		TestTrue(FString::Printf(TEXT("the read names both getters:\n%s"), *Read),
			Read.Contains(TEXT("`self.DslFirst`")) && Read.Contains(TEXT("`self.DslSecond`")));
		TestTrue(FString::Printf(TEXT("the read spells both sources in one links form:\n%s"), *Read),
			Read.Contains(TEXT("(links (`self.DslFirst`) (`self.DslSecond`))")));
		if (!TestEqualSensitive(TEXT("the read writes back"), WriteDsl(*Blueprint, Read), FString()))
		{
			return;
		}
		UEdGraph& Graph = *FBlueprintEditorUtils::FindEventGraph(Blueprint);
		TestEqual(TEXT("the target keeps both links"), SourceVariables(DestroyTarget(Graph)), FString(TEXT("DslFirst, DslSecond")));
		const TArray<FString> PathsBefore = NodePaths(*Blueprint);
		const FString ReadAgain = ReadEntry(*Blueprint);
		TestEqualSensitive(TEXT("the read is stable"), ReadAgain, Read);
		if (TestEqualSensitive(TEXT("the second write succeeds"), WriteDsl(*Blueprint, ReadAgain), FString()))
		{
			TestEqual(TEXT("the second write keeps every node"), NodePaths(*Blueprint), PathsBefore);
			TestEqual(TEXT("the second write keeps both links"), SourceVariables(DestroyTarget(Graph)), FString(TEXT("DslFirst, DslSecond")));
		}
	});

	// A links form wires a fresh target pin from text alone.
	It(TEXT("WritesSeveralSources"), [this]()
	{
		UBlueprint& Blueprint = *Temp.Make(TEXT("GraphDslMultiLink"), TEXT("Written"));
		AddObjectVariable(Blueprint, TEXT("DslFirst"), AActor::StaticClass(), false);
		AddObjectVariable(Blueprint, TEXT("DslSecond"), AActor::StaticClass(), false);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Doc = FString::Printf(
			TEXT("(event `%s`\n  (`self.K2_DestroyActor` (links (`self.DslFirst`) (`self.DslSecond`))))\n"), MultiLinkEntry);
		if (TestEqualSensitive(TEXT("the links form writes"), WriteDsl(Blueprint, Doc), FString()))
		{
			TestEqual(TEXT("the target has both links"),
				SourceVariables(DestroyTarget(*FBlueprintEditorUtils::FindEventGraph(&Blueprint))), FString(TEXT("DslFirst, DslSecond")));
			TestEqualSensitive(TEXT("the read spells the written text"), ReadEntry(Blueprint), Doc);
		}
	});

	// A pin that holds one link refuses several sources instead of keeping only the last.
	It(TEXT("SingleLinkPinRefusesSeveralSources"), [this]()
	{
		UBlueprint& Blueprint = *Temp.Make(TEXT("GraphDslMultiLink"), TEXT("Refused"));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		// The entry exists first, so the refused write's rollback has no entry of its own to remove.
		if (!TestEqualSensitive(TEXT("the empty entry writes"), WriteDsl(Blueprint, FString::Printf(TEXT("(event `%s`)\n"), MultiLinkEntry)), FString()))
		{
			return;
		}
		const FString Doc = FString::Printf(
			TEXT("(event `%s`\n  (`KismetSystemLibrary.PrintString` :`InString` (links (`KismetSystemLibrary.GetDisplayName` self) (`KismetSystemLibrary.GetObjectName` self))))\n"),
			MultiLinkEntry);
		const FString Error = WriteDsl(Blueprint, Doc);
		TestTrue(FString::Printf(TEXT("the write is refused for the pin's single link (got: %s)"), *Error),
			Error.Contains(TEXT("InString")) && Error.Contains(TEXT("one link")));
		TestEqual(TEXT("the refused write leaves no PrintString"), CountCallsTo(Blueprint, TEXT("PrintString")), 0);
	});

	// A pin links to a source once, so a source named twice is refused instead of wiring one link for two.
	It(TEXT("RepeatedSourceIsRefused"), [this]()
	{
		UBlueprint& Blueprint = *Temp.Make(TEXT("GraphDslMultiLink"), TEXT("Repeated"));
		AddObjectVariable(Blueprint, TEXT("DslFirst"), AActor::StaticClass(), false);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		if (!TestEqualSensitive(TEXT("the empty entry writes"), WriteDsl(Blueprint, FString::Printf(TEXT("(event `%s`)\n"), MultiLinkEntry)), FString()))
		{
			return;
		}
		const FString Error = WriteDsl(Blueprint, FString::Printf(
			TEXT("(event `%s`\n  (bind _victim (`self.DslFirst`))\n  (`self.K2_DestroyActor` (links _victim _victim)))\n"), MultiLinkEntry));
		TestTrue(FString::Printf(TEXT("the write is refused, naming the repeated source and asking for each source once (got: %s)"), *Error),
			Error.Contains(TEXT("_victim")) && Error.Contains(TEXT("each source once")));
		TestEqual(TEXT("the refused write leaves no K2_DestroyActor"), CountCallsTo(Blueprint, TEXT("K2_DestroyActor")), 0);
	});

	// Two reroutes from one source make one link when compiled, so they read as one source and write back.
	It(TEXT("ReroutesOfOneSourceRoundTrip"), [this]()
	{
		UBlueprint* Blueprint = MakeTwoTargets();
		if (!Blueprint)
		{
			return;
		}
		UEdGraph& Graph = *FBlueprintEditorUtils::FindEventGraph(Blueprint);
		UEdGraphPin* Target = DestroyTarget(Graph);
		UEdGraphPin* Second = Target && Target->LinkedTo.Num() == 2 ? Target->LinkedTo[1] : nullptr;
		if (!TestNotNull(TEXT("the second getter"), Second))
		{
			return;
		}
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
		Schema->BreakSinglePinLink(Second, Target);
		for (int32 Index = 0; Index < 2; ++Index)
		{
			FGraphNodeCreator<UK2Node_Knot> Creator(Graph);
			UK2Node_Knot* Knot = Creator.CreateNode();
			Creator.Finalize();
			if (!TestTrue(TEXT("the reroute carries the second getter into the target"),
				Schema->TryCreateConnection(Second, Knot->GetInputPin()) && Schema->TryCreateConnection(Knot->GetOutputPin(), Target)))
			{
				return;
			}
		}
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		const FString Read = ReadEntry(*Blueprint);
		TestTrue(FString::Printf(TEXT("the read names each source once:\n%s"), *Read),
			Read.Contains(TEXT("(links (`self.DslFirst`) (`self.DslSecond`))")));
		if (TestEqualSensitive(FString::Printf(TEXT("the read writes back:\n%s"), *Read), WriteDsl(*Blueprint, Read), FString()))
		{
			TestEqualSensitive(TEXT("and reads the same"), ReadEntry(*Blueprint), Read);
		}
	});

	// An array source in a links form keeps every other source, or the write says why it cannot.
	It(TEXT("ArraySourceKeepsOtherSources"), [this]()
	{
		UBlueprint& Blueprint = *Temp.Make(TEXT("GraphDslMultiLink"), TEXT("ArraySource"));
		AddObjectVariable(Blueprint, TEXT("DslFirst"), AActor::StaticClass(), false);
		AddObjectVariable(Blueprint, TEXT("DslMany"), AActor::StaticClass(), true);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Error = WriteDsl(Blueprint, FString::Printf(
			TEXT("(event `%s`\n  (`self.K2_DestroyActor` (links (`self.DslMany`) (`self.DslFirst`))))\n"), MultiLinkEntry));
		const FString Sources = SourceVariables(DestroyTarget(*FBlueprintEditorUtils::FindEventGraph(&Blueprint)));
		TestTrue(FString::Printf(TEXT("the target keeps both sources (%s), or the write is refused and names the pin (got: %s)"), *Sources, *Error),
			Sources.Equals(TEXT("DslMany, DslFirst")) || (Error.Contains(TEXT("links")) && CountCallsTo(Blueprint, TEXT("K2_DestroyActor")) == 0));
	});

	// Every source a multi-link read shows writes back, including a dead-end reroute.
	It(TEXT("DeadEndSourceRoundTrips"), [this]()
	{
		UBlueprint* Blueprint = MakeTwoTargets();
		if (!Blueprint)
		{
			return;
		}
		UEdGraph& Graph = *FBlueprintEditorUtils::FindEventGraph(Blueprint);
		FGraphNodeCreator<UK2Node_Knot> Creator(Graph);
		UK2Node_Knot* Knot = Creator.CreateNode();
		Creator.Finalize();
		UEdGraphPin* Target = DestroyTarget(Graph);
		if (!TestTrue(TEXT("the dead-end reroute wires into the target"), Target && GetDefault<UEdGraphSchema_K2>()->TryCreateConnection(Knot->GetOutputPin(), Target)))
		{
			return;
		}
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		const FString Read = ReadEntry(*Blueprint);
		TestEqualSensitive(FString::Printf(TEXT("the read writes back:\n%s"), *Read), WriteDsl(*Blueprint, Read), FString());
		TestEqualSensitive(TEXT("and reads the same"), ReadEntry(*Blueprint), Read);
		TestTrue(TEXT("both getters still feed the target"), SourceVariables(DestroyTarget(Graph)).StartsWith(TEXT("DslFirst, DslSecond")));
	});

	// A source wired after the others, as a cross-entry read is, keeps its place in the link order.
	It(TEXT("StaleSourceKeepsLinkOrder"), [this]()
	{
		UBlueprint& Blueprint = *Temp.Make(TEXT("GraphDslMultiLink"), TEXT("StaleOrder"));
		AddObjectVariable(Blueprint, TEXT("DslFirst"), AActor::StaticClass(), false);
		AddCustomEvent(Blueprint, TEXT("DslOnStop"), { { TEXT("Victim"), ObjectType(AActor::StaticClass()) } });
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		FGraphDslReadResult Seed;
		Errors->CaptureErrorsIn([&Seed, &Blueprint]()
		{
			Seed = UBlueprintDslToolset::Read(Blueprint.GetPathName(), FString());
		});
		const FString Doc = Seed.Dsl + FString::Printf(
			TEXT("\n(event `%s`\n  (`self.K2_DestroyActor` (links (stale `DslOnStop` Victim) (`self.DslFirst`))))\n"), MultiLinkEntry);
		Errors->CaptureErrorsIn([&Blueprint, &Doc]()
		{
			UBlueprintDslToolset::Write(Blueprint.GetPathName(), Doc, FString());
		});
		const UEdGraphPin* Target = DestroyTarget(*FBlueprintEditorUtils::FindEventGraph(&Blueprint));
		TArray<FString> Order;
		for (const UEdGraphPin* Linked : Target ? Target->LinkedTo : TArray<UEdGraphPin*>())
		{
			const UEdGraphNode* Owner = Linked->GetOwningNode();
			const UK2Node_VariableGet* Get = Cast<UK2Node_VariableGet>(Owner);
			Order.Add(Owner->IsA<UK2Node_CustomEvent>() ? FString(TEXT("Victim")) : Get ? Get->GetVarName().ToString() : FString(TEXT("?")));
		}
		TestEqual(TEXT("the links keep the text's order"), FString::Join(Order, TEXT(", ")), FString(TEXT("Victim, DslFirst")));
		FGraphDslReadResult Read;
		Errors->CaptureErrorsIn([&Read, &Blueprint]()
		{
			Read = UBlueprintDslToolset::Read(Blueprint.GetPathName(), FString());
		});
		TestTrue(FString::Printf(TEXT("the read keeps the order:\n%s"), *Read.Dsl), Read.Dsl.Contains(TEXT("(links (stale `DslOnStop` Victim) (`self.DslFirst`))")));
	});
}
} // namespace BlueprintDslMultiLinkTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
