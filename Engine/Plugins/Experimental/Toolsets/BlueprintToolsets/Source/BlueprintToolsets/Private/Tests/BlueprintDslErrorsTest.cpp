// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslDomain.h"
#include "BlueprintDslErrorCodes.h"
#include "BlueprintDslOps.h"
#include "BlueprintDslTestFixture.h"

#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "GameFramework/Pawn.h"
#include "GraphDsl/GraphDslService.h"
#include "GraphDsl/GraphDslTestKit.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslErrorsTestScope
{

using namespace UE::GraphDsl;
using namespace UE::GraphDsl::BlueprintDsl;

// Model-facing refusals: which code a request is refused with, and what the message tells the model to do.
BEGIN_DEFINE_SPEC(FBlueprintDslErrorsSpec, "GraphDsl.Blueprint.Errors", BlueprintDslTest::SpecFlags)
	BlueprintDslTest::FTempBlueprints Temp;

	UBlueprint* Make(const TCHAR* Name)
	{
		return Temp.Make(TEXT("GraphDslErrors"), Name);
	}

	TValueOrError<FGraphDslResult, FGraphDslError> Read(UBlueprint& Blueprint, const FString& Scope)
	{
		return FGraphDslService::Get().Read(FBlueprintDslDomain::Get(), Blueprint.GetPathName(), Scope, /*bIncludePositions*/ false);
	}

	// Checks that Result is refused with ErrorCode and that its message contains every one of Pieces.
	void ExpectRefused(const TValueOrError<FGraphDslResult, FGraphDslError>& Result, FName ErrorCode, std::initializer_list<const TCHAR*> Pieces)
	{
		if (!TestTrue(TEXT("the request is refused"), Result.HasError()))
		{
			return;
		}
		const FString Message = Result.GetError().FormatForModel();
		TestTrue(FString::Printf(TEXT("the refusal is %s (got: %s)"), *ErrorCode.ToString(), *Message),
			TestKit::HasErrorCode(Message, ErrorCode));
		for (const TCHAR* Piece : Pieces)
		{
			TestTrue(FString::Printf(TEXT("the message says \"%s\" (got: %s)"), Piece, *Message),
				Message.Contains(Piece, ESearchCase::CaseSensitive));
		}
	}

	// The message of a refused Result, or empty after failing the test when it was not refused.
	FString RefusalOf(const TValueOrError<FGraphDslResult, FGraphDslError>& Result)
	{
		if (!TestTrue(TEXT("the request is refused"), Result.HasError()))
		{
			return FString();
		}
		return Result.GetError().FormatForModel();
	}

	void AddPawnVariable(UBlueprint& Blueprint)
	{
		FBlueprintEditorUtils::AddMemberVariable(&Blueprint, TEXT("MyPawn"),
			FEdGraphPinType(UEdGraphSchema_K2::PC_Object, NAME_None, APawn::StaticClass(), EPinContainerType::None, false, FEdGraphTerminalType()));
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
	}

	// Creates Producer and Consumer in the event graph and connects the named pins through the dialect's ops, which a
	// write's connect step calls; returns the refusal, failing the test when the connection is made.
	FString ConnectRefusal(UBlueprint& Blueprint, const TCHAR* Producer, const TCHAR* ProducerPin, const TCHAR* Consumer, const TCHAR* ConsumerPin)
	{
		FBlueprintDslOps Ops;
		UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(&Blueprint);
		const FBlueprintDslNodeResult Out = Graph ? Ops.CreateNode(Graph, Producer, FIntPoint::ZeroValue) : FBlueprintDslNodeResult();
		const FBlueprintDslNodeResult In = Graph ? Ops.CreateNode(Graph, Consumer, FIntPoint(400, 0)) : FBlueprintDslNodeResult();
		if (!TestTrue(FString::Printf(TEXT("%s is created (%s)"), Producer, *Out.Error), Out.bSuccess)
			|| !TestTrue(FString::Printf(TEXT("%s is created (%s)"), Consumer, *In.Error), In.bSuccess))
		{
			return FString();
		}
		const FBlueprintDslNodeInfo OutInfo = Ops.GetNodeInfo(Out.Node);
		const FBlueprintDslNodeInfo InInfo = Ops.GetNodeInfo(In.Node);
		const FBlueprintDslPinInfo* OutPin = OutInfo.OutputPins.FindByPredicate([ProducerPin](const FBlueprintDslPinInfo& Pin) { return Pin.Name == ProducerPin; });
		const FBlueprintDslPinInfo* InPin = InInfo.InputPins.FindByPredicate([ConsumerPin](const FBlueprintDslPinInfo& Pin) { return Pin.Name == ConsumerPin; });
		if (!TestTrue(TEXT("both pins exist"), OutPin != nullptr && InPin != nullptr))
		{
			return FString();
		}
		check(OutPin && InPin);
		const FBlueprintDslOpResult Wired = Ops.ConnectPins(OutPin->PinId, InPin->PinId);
		TestFalse(TEXT("the connection is refused"), Wired.bSuccess);
		return Wired.Error;
	}

	UEdGraph* AddMacroGraph(UBlueprint& Blueprint, const TCHAR* Name)
	{
		UEdGraph* Macro = FBlueprintEditorUtils::CreateNewGraph(&Blueprint, Name, UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		FBlueprintEditorUtils::AddMacroGraph(&Blueprint, Macro, /*bIsUserCreated*/ true, nullptr);
		return Macro;
	}

	UEdGraph* AddChildGraph(UBlueprint& Blueprint, const TCHAR* Name)
	{
		UEdGraph* EventGraph = FBlueprintEditorUtils::FindEventGraph(&Blueprint);
		if (!TestNotNull(TEXT("the Blueprint has an event graph"), EventGraph))
		{
			return nullptr;
		}
		check(EventGraph);
		UEdGraph* Child = FBlueprintEditorUtils::CreateNewGraph(EventGraph, Name, UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		EventGraph->SubGraphs.Add(Child);
		return Child;
	}
END_DEFINE_SPEC(FBlueprintDslErrorsSpec)

void FBlueprintDslErrorsSpec::Define()
{
	AfterEach([this]()
	{
		Temp.Release();
	});

	Describe(TEXT("Scopes"), [this]()
	{
		// A macro graph reads as its own entry; this one has no pins, so it has no flow to print, but the entry still shows.
		It(TEXT("reads a macro graph scope instead of refusing it"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("MacroScope"));
			AddMacroGraph(*Blueprint, TEXT("MyMacro"));
			const TValueOrError<FGraphDslResult, FGraphDslError> Result = Read(*Blueprint, TEXT("MyMacro"));
			if (!TestFalse(FString::Printf(TEXT("the macro graph scope reads (got: %s)"), Result.HasError() ? *Result.GetError().FormatForModel() : TEXT("")), Result.HasError()))
			{
				return;
			}
			const FString Dsl = Result.GetValue().Dsl;
			TestTrue(FString::Printf(TEXT("the read shows the macro's entry (got: %s)"), *Dsl), Dsl.Contains(TEXT("(macro `MyMacro`"), ESearchCase::CaseSensitive));
		});

		It(TEXT("refuses a child graph scope as an unsupported graph and names its parent"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("ChildScope"));
			AddChildGraph(*Blueprint, TEXT("ChildPage"));
			ExpectRefused(Read(*Blueprint, TEXT("ChildPage")), BlueprintDsl::ErrorCodes::UnsupportedGraph, { TEXT("\"ChildPage\""), TEXT("\"EventGraph\"") });
		});

		It(TEXT("refuses an fn entry naming a macro graph as an unsupported graph"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("MacroFn"));
			AddMacroGraph(*Blueprint, TEXT("MyMacro"));
			ExpectRefused(BlueprintDslTest::WriteDoc(*Blueprint, TEXT("(fn MyMacro\n\t(KismetSystemLibrary.PrintString \"a\"))\n")),
				BlueprintDsl::ErrorCodes::UnsupportedGraph, { TEXT("\"MyMacro\""), TEXT("macro graph"), TEXT("(macro `MyMacro` ...)") });
			ExpectRefused(BlueprintDslTest::WriteDoc(*Blueprint, TEXT("(fn MyMacro\n\t(KismetSystemLibrary.PrintString \"a\"))\n"), TEXT("MyMacro")),
				BlueprintDsl::ErrorCodes::UnsupportedGraph, { TEXT("\"MyMacro\""), TEXT("macro graph"), TEXT("(macro `MyMacro` ...)") });
		});

		It(TEXT("refuses an fn entry naming a child graph as an unsupported graph"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("ChildFn"));
			AddChildGraph(*Blueprint, TEXT("ChildPage"));
			ExpectRefused(BlueprintDslTest::WriteDoc(*Blueprint, TEXT("(fn ChildPage\n\t(KismetSystemLibrary.PrintString \"a\"))\n")),
				BlueprintDsl::ErrorCodes::UnsupportedGraph, { TEXT("\"ChildPage\""), TEXT("\"EventGraph\"") });
		});

		It(TEXT("still refuses a name no graph has as an unknown scope segment"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("NoSuchScope"));
			ExpectRefused(Read(*Blueprint, TEXT("NoSuchGraph")), BlueprintDsl::ErrorCodes::UnknownScopeSegment, { TEXT("\"NoSuchGraph\"") });
		});
	});

	Describe(TEXT("Refusals"), [this]()
	{
		It(TEXT("hints a cast when a connection needs an object downcast, without the pin lists"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("Downcast"));
			AddPawnVariable(*Blueprint);
			const FString Message = ConnectRefusal(*Blueprint, TEXT("self.GetOwner"), TEXT("ReturnValue"), TEXT("set self.MyPawn"), TEXT("MyPawn"));
			TestTrue(FString::Printf(TEXT("the message hints the cast form (got: %s)"), *Message), Message.Contains(TEXT("(cast `Pawn`"), ESearchCase::CaseSensitive));
			TestFalse(FString::Printf(TEXT("the message leaves out the pin lists (got: %s)"), *Message), Message.Contains(TEXT("Pins on"), ESearchCase::CaseSensitive));
		});

		It(TEXT("lists only the pins on the side of each node a connection uses"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("Mismatch"));
			AddPawnVariable(*Blueprint);
			const FString Message = ConnectRefusal(*Blueprint, TEXT("self.K2_GetActorLocation"), TEXT("ReturnValue"), TEXT("set self.MyPawn"), TEXT("MyPawn"));
			TestTrue(FString::Printf(TEXT("the producer's output pins are listed (got: %s)"), *Message), Message.Contains(TEXT("output[0] ReturnValue"), ESearchCase::CaseSensitive));
			TestFalse(FString::Printf(TEXT("the producer's input pins are not (got: %s)"), *Message), Message.Contains(TEXT("input[0] self"), ESearchCase::CaseSensitive));
			TestFalse(FString::Printf(TEXT("the consumer's output pins are not (got: %s)"), *Message), Message.Contains(TEXT("Output_Get"), ESearchCase::CaseSensitive));
		});

		It(TEXT("speaks Graph DSL, not library calls, when an entry names a callable function"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("CallableEntry"));
			const FString Message = RefusalOf(BlueprintDslTest::WriteDoc(*Blueprint, TEXT(
				"(event KismetSystemLibrary.PrintString\n"
				"\t(KismetSystemLibrary.PrintString \"a\"))\n")));
			TestFalse(FString::Printf(TEXT("the message names no library function (got: %s)"), *Message),
				Message.Contains(TEXT("CreateNodeFromReference")) || Message.Contains(TEXT("CreateEntryPoint")));
			TestTrue(FString::Printf(TEXT("the message shows the call form (got: %s)"), *Message),
				Message.Contains(TEXT("(KismetSystemLibrary.PrintString ...)"), ESearchCase::CaseSensitive));
		});

		It(TEXT("hints the nearest references for a misspelled owner"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("Misspelled"));
			const FString Message = RefusalOf(BlueprintDslTest::WriteDoc(*Blueprint, TEXT(
				"(event Misspelled\n"
				"\t(KismetSystemLibary.PrintString \"a\"))\n")));
			TestTrue(FString::Printf(TEXT("the hint names the reference meant (got: %s)"), *Message),
				Message.Contains(TEXT("`KismetSystemLibrary.PrintString`"), ESearchCase::CaseSensitive));
		});
	});
}

} // namespace BlueprintDslErrorsTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
