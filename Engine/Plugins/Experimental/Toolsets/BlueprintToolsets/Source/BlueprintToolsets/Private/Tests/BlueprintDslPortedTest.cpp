// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslTestFixture.h"
#include "BlueprintDslToolset.h"

#include "Components/PrimitiveComponent.h"
#include "K2Node_ComponentBoundEvent.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslPortedTestScope
{

using namespace BlueprintDslTest;

// Cases the Python Blueprint tool tests covered, run against the C++ toolset.
BEGIN_DEFINE_SPEC(FBlueprintDslPortedSpec, "GraphDsl.Blueprint.Ported", BlueprintDslTest::SpecFlags)
	FTempBlueprints Temp;
	TUniquePtr<UE::ToolsetRegistry::FToolCallExceptionHandler> Errors;

	UBlueprint* Make(const TCHAR* Name) { return Temp.Make(TEXT("GraphDslPorted"), Name); }

	// Takes a tool error out of the handler, so a case can expect one.
	FString TakeError()
	{
		const FString Message = Errors->GetException();
		Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
		return Message;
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

	void Write(UBlueprint& Blueprint, const FString& Dsl, const FString& Scope = FString())
	{
		Errors->CaptureErrorsIn([&Blueprint, &Dsl, &Scope]()
		{
			UBlueprintDslToolset::Write(Blueprint.GetPathName(), Dsl, Scope);
		});
	}

	bool ExpectNoError(const TCHAR* When)
	{
		const FString Error = TakeError();
		return TestTrue(FString::Printf(TEXT("%s succeeds (got: %s)"), When, *Error), Error.IsEmpty());
	}

	// Fails unless the pending tool error contains each of Parts; returns the error.
	FString ExpectError(const TCHAR* When, const TArray<FString>& Parts)
	{
		const FString Error = TakeError();
		TestFalse(FString::Printf(TEXT("%s is refused"), When), Error.IsEmpty());
		for (const FString& Part : Parts)
		{
			TestTrue(FString::Printf(TEXT("%s: the error names %s (got: %s)"), When, *Part, *Error), Error.Contains(Part, ESearchCase::CaseSensitive));
		}
		return Error;
	}

	// The member variable each getter and setter on the page reads or writes, as "get:Name" and "set:Name".
	TArray<FString> VariableAccesses(UBlueprint& Blueprint)
	{
		TArray<FString> Out;
		for (UEdGraphNode* Node : Nodes(Blueprint))
		{
			if (const UK2Node_VariableGet* Get = Cast<UK2Node_VariableGet>(Node))
			{
				Out.Add(TEXT("get:") + Get->GetVarName().ToString());
			}
			else if (const UK2Node_VariableSet* Set = Cast<UK2Node_VariableSet>(Node))
			{
				Out.Add(TEXT("set:") + Set->GetVarName().ToString());
			}
		}
		Out.Sort();
		return Out;
	}

	// The setter of VariableName, failing the case when there is not exactly one.
	UK2Node_VariableSet* SetterOf(UBlueprint& Blueprint, const TCHAR* VariableName)
	{
		TArray<UK2Node_VariableSet*> Found;
		for (UEdGraphNode* Node : Nodes(Blueprint))
		{
			UK2Node_VariableSet* Set = Cast<UK2Node_VariableSet>(Node);
			if (Set && Set->GetVarName() == FName(VariableName))
			{
				Found.Add(Set);
			}
		}
		TestEqual(FString::Printf(TEXT("one setter of %s"), VariableName), Found.Num(), 1);
		return Found.Num() == 1 ? Found[0] : nullptr;
	}

	// The variable whose getter feeds Set's value pin, or None.
	static FName FedFrom(const UK2Node_VariableSet* Set)
	{
		const UEdGraphPin* Value = Set ? Set->FindPin(Set->GetVarName(), EGPD_Input) : nullptr;
		const UK2Node_VariableGet* Get = Value && Value->LinkedTo.Num() == 1 ? Cast<UK2Node_VariableGet>(Value->LinkedTo[0]->GetOwningNode()) : nullptr;
		return Get ? Get->GetVarName() : NAME_None;
	}
END_DEFINE_SPEC(FBlueprintDslPortedSpec)

void FBlueprintDslPortedSpec::Define()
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

	// P-5 tools gap 7: a member variable whose name holds spaces.
	It(TEXT("SpacedVariableRoundTrips"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("SpacedVar"));
		AddVariable(Blueprint, TEXT("My Spaced Flag"), BoolType());
		Write(Blueprint, TEXT(
			"(event `DslSpaced`\n"
			"  (set `self.My Spaced Flag` (`self.My Spaced Flag`)))\n"));
		if (!ExpectNoError(TEXT("the write")))
		{
			return;
		}
		const FString Dsl = Read(Blueprint);
		TestTrue(FString::Printf(TEXT("the read names the spaced variable:\n%s"), *Dsl), Dsl.Contains(TEXT("`self.My Spaced Flag`")));
		Write(Blueprint, Dsl);
		ExpectNoError(TEXT("writing the read back"));
		TestEqual(TEXT("one getter and one setter of the spaced variable"), VariableAccesses(Blueprint),
			TArray<FString>{ TEXT("get:My Spaced Flag"), TEXT("set:My Spaced Flag") });
		TestEqualSensitive(TEXT("the read is stable"), Read(Blueprint), Dsl);
	});

	// P-5 tools gap 8: two variables whose names differ only by a space each keep their own accessors.
	It(TEXT("VariablesDifferingBySpaceStayApart"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("SpacedCollide"));
		AddVariable(Blueprint, TEXT("MyFlag"), BoolType());
		AddVariable(Blueprint, TEXT("My Flag"), BoolType());
		Write(Blueprint, TEXT(
			"(event `DslCollide`\n"
			"  (set `self.MyFlag` (`self.MyFlag`))\n"
			"  (set `self.My Flag` (`self.My Flag`)))\n"));
		if (!ExpectNoError(TEXT("the write")))
		{
			return;
		}
		const FString Dsl = Read(Blueprint);
		TestTrue(FString::Printf(TEXT("the read names the plain variable:\n%s"), *Dsl), Dsl.Contains(TEXT("`self.MyFlag`")));
		TestTrue(FString::Printf(TEXT("the read names the spaced variable:\n%s"), *Dsl), Dsl.Contains(TEXT("`self.My Flag`")));
		Write(Blueprint, Dsl);
		ExpectNoError(TEXT("writing the read back"));
		TestEqual(TEXT("the plain setter reads the plain variable"), FedFrom(SetterOf(Blueprint, TEXT("MyFlag"))), FName(TEXT("MyFlag")));
		TestEqual(TEXT("the spaced setter reads the spaced variable"), FedFrom(SetterOf(Blueprint, TEXT("My Flag"))), FName(TEXT("My Flag")));
	});

	// P-5 tools gap 9: a scoped write into a component-bound event keeps the event where the user put it.
	It(TEXT("ComponentBoundEventKeepsPosition"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("BoundEventPos"));
		AddMeshComponent(Blueprint, TEXT("DslMesh"));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		FObjectProperty* Component = FindFProperty<FObjectProperty>(Blueprint.SkeletonGeneratedClass, TEXT("DslMesh"));
		FMulticastDelegateProperty* Delegate = FindFProperty<FMulticastDelegateProperty>(UPrimitiveComponent::StaticClass(), TEXT("OnComponentHit"));
		UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(&Blueprint);
		if (!TestNotNull(TEXT("the component property"), Component) || !TestNotNull(TEXT("the hit delegate"), Delegate) || !TestNotNull(TEXT("the event graph"), Graph))
		{
			return;
		}
		check(Graph);
		UK2Node_ComponentBoundEvent* Bound = NewObject<UK2Node_ComponentBoundEvent>(Graph);
		Bound->InitializeComponentBoundEventParams(Component, Delegate);
		Graph->AddNode(Bound, /*bFromUI*/ false, /*bSelectNewNode*/ false);
		Bound->CreateNewGuid();
		Bound->PostPlacedNewNode();
		Bound->AllocateDefaultPins();
		Bound->NodePosX = 0;
		Bound->NodePosY = 1234;
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		const FString Scope = EntryScope(TEXT("self.DslMesh.OnComponentHit"));
		Read(Blueprint, Scope);
		ExpectNoError(TEXT("reading the bound event"));
		Write(Blueprint, TEXT(
			"(event `self.DslMesh.OnComponentHit` (params (HitComponent) (OtherActor) (OtherComp) (NormalImpulse) (Hit))\n"
			"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), Scope);
		if (!ExpectNoError(TEXT("the scoped write")))
		{
			return;
		}
		TestTrue(TEXT("the bound event is the same node"), Graph->Nodes.Contains(Bound));
		TestEqual(TEXT("the bound event keeps its position"), PosOf(Bound), FIntPoint(0, 1234));
		UEdGraphNode* Print = PrintOf(Blueprint, TEXT("x"));
		const UEdGraphPin* Then = Bound->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output);
		TestTrue(TEXT("the bound event runs the written print"), Print && Then && Then->LinkedTo.Contains(Print->FindPin(UEdGraphSchema_K2::PN_Execute, EGPD_Input)));
	});

	// P-5 tools gap 12: :!event on a node that is not a Create Event is refused, and the graph is left as it was.
	It(TEXT("EventMetaOnNonCreateEventRefused"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("EventMeta"));
		Write(Blueprint, TEXT(
			"(event `DslKeep`\n"
			"  (`KismetSystemLibrary.PrintString` \"kept\"))\n"));
		if (!ExpectNoError(TEXT("the setup write")))
		{
			return;
		}
		const TArray<FString> Before = NodePaths(Blueprint);
		Write(Blueprint, TEXT(
			"(event `DslKeep`\n"
			"  (`KismetSystemLibrary.PrintString` \"kept\"))\n"
			"\n"
			"(event `DslMeta`\n"
			"  (`KismetSystemLibrary.PrintString` \"x\" :!event `DslKeep`))\n"));
		ExpectError(TEXT("the write"), { TEXT(":!event") });
		TestEqual(TEXT("the graph is left as it was"), NodePaths(Blueprint), Before);
		TestNull(TEXT("no event was created"), EventOf(Blueprint, TEXT("DslMeta")));
	});

	// P-5 tools gap 13: a scoped write whose text holds a different entry is refused and changes nothing.
	It(TEXT("ScopedWriteNamingAnotherEntryRefused"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("ScopeMismatch"));
		Write(Blueprint, TEXT(
			"(event `DslFirst`\n"
			"  (`KismetSystemLibrary.PrintString` \"alpha\"))\n"
			"\n"
			"(event `DslSecond`\n"
			"  (`KismetSystemLibrary.PrintString` \"beta\"))\n"));
		if (!ExpectNoError(TEXT("the setup write")))
		{
			return;
		}
		const TArray<FString> Before = NodePaths(Blueprint);
		const FString Scope = EntryScope(TEXT("DslFirst"));
		Read(Blueprint, Scope);
		ExpectNoError(TEXT("reading the first entry"));
		Write(Blueprint, TEXT(
			"(event `DslSecond`\n"
			"  (`KismetSystemLibrary.PrintString` \"x\"))\n"), Scope);
		ExpectError(TEXT("the scoped write"), { TEXT("DslFirst"), TEXT("DslSecond") });
		TestEqual(TEXT("the graph is left as it was"), NodePaths(Blueprint), Before);
		TestNotNull(TEXT("the first entry's print is kept"), PrintOf(Blueprint, TEXT("alpha")));
		TestNotNull(TEXT("the second entry's print is kept"), PrintOf(Blueprint, TEXT("beta")));
		TestNull(TEXT("the refused text wrote nothing"), PrintOf(Blueprint, TEXT("x")));
	});

	// P-5 tools gap 14: reading an entry the graph does not have is refused with the name and what to do.
	It(TEXT("ReadUnknownEntryRefused"), [this]()
	{
		UBlueprint& Blueprint = *Make(TEXT("UnknownEntry"));
		Write(Blueprint, TEXT(
			"(event `DslFirst`\n"
			"  (`KismetSystemLibrary.PrintString` \"alpha\"))\n"));
		if (!ExpectNoError(TEXT("the setup write")))
		{
			return;
		}
		const FString Dsl = Read(Blueprint, EntryScope(TEXT("DslDoesNotExist")));
		ExpectError(TEXT("the read"), { TEXT("DslDoesNotExist") });
		TestFalse(FString::Printf(TEXT("the read returns no other entry (got: %s)"), *Dsl), Dsl.Contains(TEXT("DslFirst")));
	});
}

} // namespace BlueprintDslPortedTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
