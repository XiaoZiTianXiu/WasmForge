// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslDocs.h"
#include "BlueprintDslDomain.h"
#include "BlueprintDslErrorCodes.h"
#include "BlueprintDslSupport.h"
#include "BlueprintDslTestFixture.h"
#include "BlueprintDslToolset.h"
#include "BlueprintReferences/BlueprintReferenceGrammar.h"

#include "Components/ChildActorComponent.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Level.h"
#include "Engine/LevelScriptBlueprint.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GraphDsl/DslNames.h"
#include "GraphDsl/GraphDslService.h"
#include "GraphDsl/GraphDslTestKit.h"
#include "K2Node_BreakStruct.h"
#include "K2Node_CallFunction.h"
#include "K2Node_Composite.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_Event.h"
#include "K2Node_Literal.h"
#include "K2Node_Tunnel.h"
#include "K2Node_VariableGet.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/StructureEditorUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "StructUtils/UserDefinedStruct.h"
#include "Tests/TestAssetSandbox.h"
#include "UserDefinedStructure/UserDefinedStructEditorData.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UObject/Package.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslReadFixesTestScope
{

using namespace UE::GraphDsl;
using namespace BlueprintDslTest;

namespace
{
	// A user-defined struct with an Integer Health member and a String Label member, stored under GUID-suffixed property names.
	UUserDefinedStruct* MakeStatsStruct(const FString& Folder, const FString& Name)
	{
		UPackage* Package = CreatePackage(*FString::Printf(TEXT("%s/%s"), *Folder, *Name));
		UUserDefinedStruct* Struct = FStructureEditorUtils::CreateUserDefinedStruct(Package, FName(Name), RF_Public | RF_Standalone | RF_Transactional);
		if (!Struct)
		{
			return nullptr;
		}
		const FGuid Seeded = FStructureEditorUtils::GetVarDesc(Struct)[0].VarGuid;
		FStructureEditorUtils::AddVariable(Struct, IntType());
		FStructureEditorUtils::AddVariable(Struct, StringType());
		FStructureEditorUtils::RemoveVariable(Struct, Seeded);
		FStructureEditorUtils::RenameVariable(Struct, FStructureEditorUtils::GetVarDesc(Struct)[0].VarGuid, TEXT("Health"));
		FStructureEditorUtils::RenameVariable(Struct, FStructureEditorUtils::GetVarDesc(Struct)[1].VarGuid, TEXT("Label"));
		return Struct;
	}

	// Every node of Graph with its GUID, so a case can tell a kept node from a replaced one.
	TMap<UEdGraphNode*, FGuid> GuidsOf(const UEdGraph& Graph)
	{
		TMap<UEdGraphNode*, FGuid> Out;
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			if (Node)
			{
				Out.Add(Node, Node->NodeGuid);
			}
		}
		return Out;
	}

	// Every link once, from its output side, by node GUID and pin name.
	TArray<FString> LinksOf(const UEdGraph& Graph)
	{
		TArray<FString> Out;
		for (const UEdGraphNode* Node : Graph.Nodes)
		{
			if (!Node)
			{
				continue;
			}
			for (const UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin && Pin->Direction == EGPD_Output)
				{
					for (const UEdGraphPin* Linked : Pin->LinkedTo)
					{
						Out.Add(FString::Printf(TEXT("%s.%s -> %s.%s"), *Node->NodeGuid.ToString(), *Pin->PinName.ToString(),
							*Linked->GetOwningNode()->NodeGuid.ToString(), *Linked->PinName.ToString()));
					}
				}
			}
		}
		Out.Sort();
		return Out;
	}

	template <typename TNode>
	TNode* AddNode(UEdGraph& Graph)
	{
		FGraphNodeCreator<TNode> Creator(Graph);
		TNode* Node = Creator.CreateNode(/*bSelectNewNode*/ false);
		Creator.Finalize();
		return Node;
	}

	UK2Node_CallFunction* AddCall(UEdGraph& Graph, FName FunctionName)
	{
		FGraphNodeCreator<UK2Node_CallFunction> Creator(Graph);
		UK2Node_CallFunction* Call = Creator.CreateNode(/*bSelectNewNode*/ false);
		Call->SetFromFunction(UKismetSystemLibrary::StaticClass()->FindFunctionByName(FunctionName));
		Creator.Finalize();
		return Call;
	}
}

// Reads that write back, read-side hints, and Level Blueprints.
BEGIN_DEFINE_SPEC(FBlueprintDslReadFixesSpec, "GraphDsl.Blueprint.ReadFixes", BlueprintDslTest::SpecFlags)
	FTempBlueprints Temp;
	TUniquePtr<FLevelScriptFixture> LevelScript;
	TUniquePtr<UE::ToolsetRegistry::FToolCallExceptionHandler> Errors;

	UBlueprint& Make(const TCHAR* Name)
	{
		return *Temp.Make(TEXT("GraphDslReadFixes"), Name);
	}

	TValueOrError<FGraphDslResult, FGraphDslError> ReadDoc(UBlueprint& Blueprint, const FString& Scope = FString())
	{
		return FGraphDslService::Get().Read(BlueprintDsl::FBlueprintDslDomain::Get(), Blueprint.GetPathName(), Scope, /*bIncludePositions*/ false);
	}

	// The read's text, failing the case when the read fails.
	FString ReadText(UBlueprint& Blueprint, const FString& Scope = FString())
	{
		const TValueOrError<FGraphDslResult, FGraphDslError> Result = ReadDoc(Blueprint, Scope);
		TestFalse(FString::Printf(TEXT("the read of '%s' succeeds (got: %s)"), *Scope,
			Result.HasError() ? *Result.GetError().FormatForModel() : TEXT("")), Result.HasError());
		return Result.HasError() ? FString() : Result.GetValue().Dsl;
	}

	// Writes Doc, failing the case when the write fails.
	bool WriteOk(UBlueprint& Blueprint, const FString& Doc, const FString& Scope, const TCHAR* What)
	{
		const TValueOrError<FGraphDslResult, FGraphDslError> Result = WriteDoc(Blueprint, Doc, Scope);
		return TestFalse(FString::Printf(TEXT("%s succeeds (got: %s)"), What,
			Result.HasError() ? *Result.GetError().FormatForModel() : TEXT("")), Result.HasError());
	}

	// The write's refusal; empty, and the case failed, when the write succeeds.
	FString WriteRefusal(UBlueprint& Blueprint, const FString& Doc, const FString& Scope, const TCHAR* What)
	{
		const TValueOrError<FGraphDslResult, FGraphDslError> Result = WriteDoc(Blueprint, Doc, Scope);
		TestTrue(FString::Printf(TEXT("%s is refused"), What), Result.HasError());
		return Result.HasError() ? Result.GetError().FormatForModel() : FString();
	}

	void ExpectContains(const TCHAR* What, const FString& Text, const FString& Part)
	{
		TestTrue(FString::Printf(TEXT("%s holds \"%s\" (got: %s)"), What, *Part, *Text), Text.Contains(Part, ESearchCase::CaseSensitive));
	}

	/** Writes the text a read returns back over the graph it came from, and fails for an empty read, for each node
	 *  the write replaced, each link it changed and any change to the text. */
	void ExpectNoOpWrite(UBlueprint& Blueprint, const UEdGraph& Graph, const FString& Scope, const TCHAR* What)
	{
		const FString Before = ReadText(Blueprint, Scope);
		const TMap<UEdGraphNode*, FGuid> Nodes = GuidsOf(Graph);
		const TArray<FString> Links = LinksOf(Graph);
		if (!TestFalse(FString::Printf(TEXT("%s: the read of '%s' shows something to write back"), What, *Scope), Before.IsEmpty())
			|| !WriteOk(Blueprint, Before, Scope, What))
		{
			return;
		}
		TestEqual(FString::Printf(TEXT("%s keeps the node count"), What), Graph.Nodes.Num(), Nodes.Num());
		for (const TPair<UEdGraphNode*, FGuid>& Pair : Nodes)
		{
			TestTrue(FString::Printf(TEXT("%s keeps %s"), What, *Pair.Key->GetName()),
				Graph.Nodes.Contains(Pair.Key) && Pair.Key->NodeGuid == Pair.Value);
		}
		TestEqual(FString::Printf(TEXT("%s keeps every link"), What), FString::Join(LinksOf(Graph), TEXT("\n")), FString::Join(Links, TEXT("\n")));
		TestEqual(FString::Printf(TEXT("%s reads back the same text"), What), ReadText(Blueprint, Scope), Before);
	}

	// Runs Call as a tool call and returns the error it raised, empty when it raised none.
	FString ToolError(TFunctionRef<void()> Call)
	{
		Errors->CaptureErrorsIn([&Call]() { Call(); });
		const FString Message = Errors->GetException();
		Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
		return Message;
	}
END_DEFINE_SPEC(FBlueprintDslReadFixesSpec)

void FBlueprintDslReadFixesSpec::Define()
{
	BeforeEach([this]()
	{
		Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
	});

	AfterEach([this]()
	{
		Errors.Reset();
		LevelScript.Reset();
		Temp.Release();
	});

	// D-14: a getter whose variable was deleted reads as written and writes back unchanged.
	It(TEXT("DanglingGetterWritesBack"), [this]()
	{
		// The checked messages are the compiler's English text.
		BlueprintDslTest::FScopedEnglishMessages English;
		UBlueprint& Blueprint = Make(TEXT("Dangling"));
		AddVariable(Blueprint, TEXT("DslDoomed"), IntType());
		const FString Scope = EntryScope(TEXT("DslDangle"));
		if (!WriteOk(Blueprint, TEXT(
			"(event `DslDangle`\n"
			"  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_IntToString` (`self.DslDoomed`))))\n"), Scope, TEXT("the seed")))
		{
			return;
		}
		// Removed without the editor's cleanup, as a member deleted in a parent leaves its getters.
		Blueprint.NewVariables.RemoveAll([](const FBPVariableDescription& Variable) { return Variable.VarName == TEXT("DslDoomed"); });
		AddExpectedErrorPlain(TEXT("could not be found in"), EAutomationExpectedErrorFlags::Contains, -1);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		UK2Node_VariableGet* Getter = SoleNode<UK2Node_VariableGet>(*this, Blueprint);
		if (!Getter)
		{
			return;
		}
		const FString Read = ReadText(Blueprint, Scope);
		ExpectContains(TEXT("the read"), Read, TEXT("DslDoomed"));
		ExpectNoOpWrite(Blueprint, *FBlueprintEditorUtils::FindEventGraph(&Blueprint), Scope, TEXT("writing the dangling read back"));
		TestTrue(TEXT("the dangling getter is the same node"), FBlueprintEditorUtils::FindEventGraph(&Blueprint)->Nodes.Contains(Getter));
	});

	// D-15: the engine's conversion node shows in the first read, and writing that read back changes nothing.
	It(TEXT("AutocastSettlesOnFirstWrite"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("Autocast"));
		AddVariable(Blueprint, TEXT("DslCount"), IntType());
		const FString Scope = EntryScope(TEXT("DslAutocast"));
		if (!WriteOk(Blueprint, TEXT(
			"(event `DslAutocast`\n"
			"  (`KismetSystemLibrary.PrintString` (`self.DslCount`)))\n"), Scope, TEXT("the seed")))
		{
			return;
		}
		ExpectContains(TEXT("the first read"), ReadText(Blueprint, Scope), TEXT("Conv_IntToString"));
		ExpectNoOpWrite(Blueprint, *FBlueprintEditorUtils::FindEventGraph(&Blueprint), Scope, TEXT("writing the autocast read back"));
	});

	// D-22: the CL A follow-ups.
	It(TEXT("ClAPromisedRefusals"), [this]()
	{
		// An invalid Boolean :default is refused rather than stored.
		{
			UBlueprint& Blueprint = Make(TEXT("BoolDefault"));
			AddOwnFunction(Blueprint, TEXT("DslFlags"), TEXT("Test"));
			const FString Refusal = WriteRefusal(Blueprint, TEXT(
				"(fn `DslFlags`\n"
				"  (locals (Flag :type Boolean :default maybe)))\n"), TEXT("DslFlags"), TEXT("a Boolean local defaulting to maybe"));
			ExpectContains(TEXT("the Boolean refusal"), Refusal, TEXT("Flag"));
			ExpectContains(TEXT("the Boolean refusal"), Refusal, TEXT("maybe"));
		}

		FTestAssetSandbox Sandbox(TEXT("BlueprintDslReadsTest"));
		FlushAsyncLoading();
		UUserDefinedStruct* Stats = MakeStatsStruct(Sandbox.Folder(), FTestAssetSandbox::UniqueName(TEXT("DslReadStats")));
		if (!TestNotNull(TEXT("the user-defined struct"), Stats))
		{
			return;
		}
		check(Stats);
		const FString StatsRef = FString::Printf(TEXT("`%s`"), *Stats->GetOutermost()->GetName());

		// A struct member is not a member of the Blueprint: neither its raw name nor its authored name reads through a member chain.
		{
			UBlueprint& Blueprint = Make(TEXT("StructMember"));
			AddVariable(Blueprint, TEXT("DslStats"), StructType(Stats));
			const FString RawName = FStructureEditorUtils::GetVarDesc(Stats)[1].VarName.ToString();
			for (const FString& Member : { RawName, FString(TEXT("Label")) })
			{
				const FString Refusal = WriteRefusal(Blueprint, FString::Printf(TEXT(
					"(event `DslMemberChain`\n"
					"  (`KismetSystemLibrary.PrintString` (`self.DslStats.%s`)))\n"), *Member), EntryScope(TEXT("DslMemberChain")),
					*FString::Printf(TEXT("the member chain self.DslStats.%s"), *Member));
				ExpectContains(TEXT("the member-chain refusal"), Refusal, TEXT("(.Label (break"));
			}
		}

		// Text compared with a string literal compares text, and reads back as written.
		{
			UBlueprint& Blueprint = Make(TEXT("TextCompare"));
			const FString Scope = EntryScope(TEXT("DslTextCompare"));
			if (WriteOk(Blueprint, TEXT(
				"(event `DslTextCompare`\n"
				"  (bind _label (`KismetTextLibrary.Conv_StringToText` \"a\"))\n"
				"  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_BoolToString` (== _label \"b\"))))\n"), Scope, TEXT("the text compare")))
			{
				const FString Read = ReadText(Blueprint, Scope);
				TestFalse(FString::Printf(TEXT("the compare does not convert the text to a string (got: %s)"), *Read),
					Read.Contains(TEXT("Conv_TextToString"), ESearchCase::CaseSensitive));
				ExpectNoOpWrite(Blueprint, *FBlueprintEditorUtils::FindEventGraph(&Blueprint), Scope, TEXT("writing the text compare back"));
			}
		}

		// Transform and LinearColor local defaults read at full precision.
		{
			UBlueprint& Blueprint = Make(TEXT("PreciseLocals"));
			AddOwnFunction(Blueprint, TEXT("DslPrecise"), TEXT("Test"));
			UEdGraph* Function = FindFunctionGraph(Blueprint, TEXT("DslPrecise"));
			FBlueprintEditorUtils::AddLocalVariable(&Blueprint, Function, TEXT("Xform"), StructType(TBaseStructure<FTransform>::Get()),
				TEXT("(Rotation=(X=0.000000,Y=0.000000,Z=0.000000,W=1.000000),Translation=(X=1.234567891,Y=0.000000,Z=0.000000),Scale3D=(X=1.000000,Y=1.000000,Z=1.000000))"));
			FBlueprintEditorUtils::AddLocalVariable(&Blueprint, Function, TEXT("Tint"), StructType(TBaseStructure<FLinearColor>::Get()),
				TEXT("(R=0.1234567,G=0.500000,B=0.250000,A=1.000000)"));
			FKismetEditorUtilities::CompileBlueprint(&Blueprint);
			const FString Read = ReadText(Blueprint, TEXT("DslPrecise"));
			ExpectContains(TEXT("the Transform default"), Read, TEXT("1.234567891"));
			ExpectContains(TEXT("the LinearColor default"), Read, TEXT("0.1234567 "));
			if (Function)
			{
				ExpectNoOpWrite(Blueprint, *Function, TEXT("DslPrecise"), TEXT("writing the precise locals back"));
			}
		}

		// A hidden user-defined struct member shows again when text selects it by its authored name.
		{
			UBlueprint& Blueprint = Make(TEXT("HiddenMember"));
			AddVariable(Blueprint, TEXT("DslStats"), StructType(Stats));
			const FString Scope = EntryScope(TEXT("DslHidden"));
			const FString Doc = FString::Printf(TEXT(
				"(event `DslHidden`\n"
				"  (`KismetSystemLibrary.PrintString` (.Label (break %s (`self.DslStats`)))))\n"), *StatsRef);
			if (WriteOk(Blueprint, Doc, Scope, TEXT("the break seed")))
			{
				UK2Node_BreakStruct* Break = SoleNode<UK2Node_BreakStruct>(*this, Blueprint);
				if (Break)
				{
					// Hidden as the editor hides a member: its pin unlinked first.
					for (FOptionalPinFromProperty& Record : Break->ShowPinForProperties)
					{
						for (UEdGraphPin* Pin : Break->Pins)
						{
							if (Pin->Direction == EGPD_Output && Pin->PinName == Record.PropertyName)
							{
								Pin->BreakAllPinLinks();
							}
						}
						Record.bShowPin = false;
					}
					Break->ReconstructNode();
					WriteOk(Blueprint, Doc, Scope, TEXT("selecting the hidden member by its authored name"));
					ExpectContains(TEXT("the read"), ReadText(Blueprint, Scope), TEXT("(`KismetSystemLibrary.PrintString` _label)"));
				}
			}
		}
		Temp.Release();
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	});

	// D-25: an object value that needs a downcast gets a hint, not a pin dump.
	It(TEXT("DowncastHintsCast"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("Downcast"));
		AddObjectVariable(Blueprint, TEXT("DslAny"), UObject::StaticClass(), false);
		AddObjectVariable(Blueprint, TEXT("DslOther"), UObject::StaticClass(), false);
		AddObjectVariable(Blueprint, TEXT("DslActor"), AActor::StaticClass(), false);
		const FString Refusal = WriteRefusal(Blueprint, TEXT(
			"(event `DslDowncast`\n"
			"  (set `self.DslActor` (`KismetMathLibrary.SelectObject` (`self.DslAny`) (`self.DslOther`) true)))\n"),
			EntryScope(TEXT("DslDowncast")), TEXT("an Object wired into an Actor pin"));
		ExpectContains(TEXT("the refusal"), Refusal, TEXT("(cast `Actor`"));
		ExpectContains(TEXT("the refusal"), Refusal, TEXT("(select"));
		TestFalse(FString::Printf(TEXT("the refusal lists no pins (got: %s)"), *Refusal), Refusal.Contains(TEXT("Pins on"), ESearchCase::CaseSensitive));
	});

	// D-26: a Get<Property> call that is no function names the property reference instead.
	It(TEXT("NativePropertyGetterHint"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("PropertyGetter"));
		AddObjectVariable(Blueprint, TEXT("DslChild"), UChildActorComponent::StaticClass(), false);
		const FString Scope = EntryScope(TEXT("DslChildGet"));
		const FString Refusal = WriteRefusal(Blueprint, TEXT(
			"(event `DslChildGet`\n"
			"  (`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetDisplayName` (`ChildActorComponent.GetChildActor` (`self.DslChild`)))))\n"),
			Scope, TEXT("a call to the unexposed GetChildActor"));
		ExpectContains(TEXT("the refusal"), Refusal, TEXT("`ChildActorComponent.ChildActor`"));
		WriteOk(Blueprint, TEXT(
			"(event `DslChildGet`\n"
			"  (`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetDisplayName` (`ChildActorComponent.ChildActor` (`self.DslChild`)))))\n"),
			Scope, TEXT("the hinted property read"));
		ExpectContains(TEXT("the docs"), BlueprintDsl::UsageDocs(), TEXT("binds once per entry"));
	});

	// S1-12: a map whose Level Blueprint the editor has not created yet says so.
	It(TEXT("LevelBlueprintNotCreatedSaysSo"), [this]()
	{
		const FString PackageName = MakeUniqueObjectName(nullptr, UPackage::StaticClass(), FName(TEXT("/Temp/GraphDslNoLevelScript"))).ToString();
		UPackage* Package = CreatePackage(*PackageName);
		UWorld* World = UWorld::CreateWorld(EWorldType::Editor, /*bInformEngineOfWorld*/ false, FName(FPackageName::GetShortName(PackageName)), Package);
		ON_SCOPE_EXIT
		{
			Package->SetDirtyFlag(false);
			Package->SetFlags(RF_Transient);
			World->DestroyWorld(/*bInformEngineOfWorld*/ false);
		};
		if (!TestNull(TEXT("the new map has no Level Blueprint"), World->PersistentLevel->GetLevelScriptBlueprint(/*bDontCreate*/ true)))
		{
			return;
		}
		const TValueOrError<FGraphDslResult, FGraphDslError> Result =
			FGraphDslService::Get().Read(BlueprintDsl::FBlueprintDslDomain::Get(), World->GetPathName(), FString(), /*bIncludePositions*/ false);
		if (!TestTrue(TEXT("the read is refused"), Result.HasError()))
		{
			return;
		}
		const FString Message = Result.GetError().FormatForModel();
		ExpectContains(TEXT("the refusal"), Message, TEXT("has no Level Blueprint yet"));
		ExpectContains(TEXT("the refusal"), Message, TEXT("Open Level Blueprint"));
		TestNull(TEXT("the read creates no Level Blueprint"), World->PersistentLevel->GetLevelScriptBlueprint(/*bDontCreate*/ true));
	});

	// Everything the Python DSL served on a Level Blueprint, other than actor references.
	It(TEXT("LevelBlueprintRetireReady"), [this]()
	{
		LevelScript = MakeUnique<FLevelScriptFixture>();
		const UE::BlueprintDsl::Private::FScopedOpenLevelOverride OpenLevel(LevelScript->World->PersistentLevel);
		UBlueprint& Blueprint = *LevelScript->Blueprint;
		const FString Path = Blueprint.GetPathName();
		ClearEventGraphs(Blueprint);
		AddVariable(Blueprint, TEXT("DslLevelCount"), IntType());
		AddOwnFunction(Blueprint, TEXT("DslLevelFn"), TEXT("Test"));

		// A whole write and a whole read, through the tools.
		const FString Whole = TEXT(
			"(event `self.ReceiveBeginPlay`\n"
			"  (set `self.DslLevelCount` 1)\n"
			"  (`self.DslLevelFn`))\n"
			"\n"
			"(event `DslLevelCustom`\n"
			"  (`KismetSystemLibrary.PrintString` \"custom\"))\n"
			"\n"
			"(fn `DslLevelFn`\n"
			"  (`KismetSystemLibrary.PrintString` \"in function\"))\n");
		FString Error = ToolError([&Path, &Whole]() { UBlueprintDslToolset::Write(Path, Whole, FString()); });
		if (!TestEqualSensitive(TEXT("the whole write raises nothing"), Error, FString()))
		{
			return;
		}
		FGraphDslReadResult WholeRead;
		Error = ToolError([&Path, &WholeRead]() { WholeRead = UBlueprintDslToolset::Read(Path, FString()); });
		TestEqualSensitive(TEXT("the whole read raises nothing"), Error, FString());
		ExpectContains(TEXT("the whole read"), WholeRead.Dsl, TEXT("(event `DslLevelCustom`"));
		ExpectContains(TEXT("the whole read"), WholeRead.Dsl, TEXT("(fn `DslLevelFn`"));
		ExpectContains(TEXT("the whole read"), WholeRead.Dsl, TEXT("`self.DslLevelCount`"));

		// One entry reads alone and edits in place, keeping the rest of the page.
		UEdGraph* EventGraph = FBlueprintEditorUtils::FindEventGraph(&Blueprint);
		if (!TestNotNull(TEXT("the event graph"), EventGraph))
		{
			return;
		}
		check(EventGraph);
		const FString Scope = EntryScope(TEXT("DslLevelCustom"));
		FGraphDslReadResult EntryRead;
		Error = ToolError([&Path, &Scope, &EntryRead]() { EntryRead = UBlueprintDslToolset::Read(Path, Scope); });
		TestEqualSensitive(TEXT("the entry read raises nothing"), Error, FString());
		TestFalse(TEXT("the entry read leaves BeginPlay out"), EntryRead.Dsl.Contains(TEXT("ReceiveBeginPlay")));
		UEdGraphNode* BeginPlay = nullptr;
		for (UEdGraphNode* Node : EventGraph->Nodes)
		{
			const UK2Node_Event* Event = Cast<UK2Node_Event>(Node);
			BeginPlay = Event && Event->EventReference.GetMemberName() == TEXT("ReceiveBeginPlay") ? Node : BeginPlay;
		}
		TArray<FGraphDslTextReplacement> Replacements;
		Replacements.AddDefaulted();
		Replacements[0].OldString = TEXT("\"custom\"");
		Replacements[0].NewString = TEXT("\"edited\"");
		Error = ToolError([&Path, &Scope, &Replacements, &EntryRead]() { UBlueprintDslToolset::Edit(Path, Replacements, EntryRead.Revision, Scope); });
		TestEqualSensitive(TEXT("the entry edit raises nothing"), Error, FString());
		TestTrue(TEXT("the edit keeps BeginPlay"), BeginPlay && EventGraph->Nodes.Contains(BeginPlay));
		ExpectContains(TEXT("the entry after the edit"), ReadText(Blueprint, Scope), TEXT("\"edited\""));

		// A function graph reads and writes by its scope.
		ExpectNoOpWrite(Blueprint, *FindFunctionGraph(Blueprint, TEXT("DslLevelFn")), TEXT("DslLevelFn"), TEXT("writing the level function back"));
		ExpectNoOpWrite(Blueprint, *EventGraph, FString(), TEXT("writing the whole Level Blueprint back"));

		// An unresolved node reads for inspection, as the Python DSL's allow_unresolved_references did.
		const TValueOrError<FGraphDslResult, FGraphDslError> Inspect =
			FGraphDslService::Get().Read(BlueprintDsl::FBlueprintDslDomain::Get(), Path, FString(), /*bIncludePositions*/ true);
		TestFalse(TEXT("a read with positions succeeds"), Inspect.HasError());

		// A write that breaks the compile is refused and says why.
		const FString Broken = WriteRefusal(Blueprint, TEXT(
			"(event `DslLevelCustom`\n"
			"  (`KismetSystemLibrary.PrintString` (`self.NoSuchLevelVariable`)))\n"), Scope, TEXT("a write naming no variable"));
		ExpectContains(TEXT("the refusal"), Broken, TEXT("NoSuchLevelVariable"));

		// Diff compares a Level Blueprint with itself.
		FString Diff;
		Error = ToolError([&Path, &Diff]() { Diff = UBlueprintDslToolset::Diff(Path, Path); });
		TestEqualSensitive(TEXT("the diff raises nothing"), Error, FString());
		TestTrue(FString::Printf(TEXT("the diff of a Level Blueprint with itself is empty (got: %s)"), *Diff), Diff.IsEmpty());
	});

	// S1-14: the actor-reference check looks only where the scope reaches, and past a collapsed graph's inputs.
	It(TEXT("LevelActorCheckPrecise"), [this]()
	{
		LevelScript = MakeUnique<FLevelScriptFixture>();
		const UE::BlueprintDsl::Private::FScopedOpenLevelOverride OpenLevel(LevelScript->World->PersistentLevel);
		UBlueprint& Blueprint = *LevelScript->Blueprint;
		ClearEventGraphs(Blueprint);
		const FString Seed = TEXT(
			"(event `self.ReceiveBeginPlay`\n"
			"  (`KismetSystemLibrary.PrintString` \"hello\"))\n"
			"\n"
			"(event `DslOther`\n"
			"  (`KismetSystemLibrary.PrintString` \"other\"))\n");
		if (!WriteOk(Blueprint, Seed, FString(), TEXT("the seed")))
		{
			return;
		}
		UEdGraph* EventGraph = FBlueprintEditorUtils::FindEventGraph(&Blueprint);
		UEdGraphNode* OtherPrint = PrintOf(Blueprint, TEXT("other"));
		if (!TestNotNull(TEXT("the event graph"), EventGraph) || !TestNotNull(TEXT("the other entry's print"), OtherPrint))
		{
			return;
		}
		check(EventGraph && OtherPrint);
		// An actor literal on the other entry's chain.
		UK2Node_CallFunction* NameCall = AddCall(*EventGraph, GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, GetDisplayName));
		UK2Node_Literal* Literal = AddNode<UK2Node_Literal>(*EventGraph);
		Literal->SetObjectRef(LevelScript->Actor);
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
		if (!TestTrue(TEXT("the literal feeds the other entry's print"),
			Schema->TryCreateConnection(Literal->GetValuePin(), NameCall->FindPin(TEXT("Object")))
			&& Schema->TryCreateConnection(NameCall->GetReturnValuePin(), OtherPrint->FindPin(TEXT("InString")))))
		{
			return;
		}

		const FString BeginPlayScope = EntryScope(TEXT("self.ReceiveBeginPlay"));
		ReadText(Blueprint, BeginPlayScope);
		WriteOk(Blueprint, TEXT(
			"(event `self.ReceiveBeginPlay`\n"
			"  (`KismetSystemLibrary.PrintString` \"hello again\"))\n"), BeginPlayScope, TEXT("a write of the entry without the reference"));
		TestTrue(TEXT("the literal is still in the graph"), EventGraph->Nodes.Contains(Literal));
		TestTrue(TEXT("the literal still feeds the other entry"), Literal->GetValuePin()->LinkedTo.Num() == 1);

		const TValueOrError<FGraphDslResult, FGraphDslError> Whole = WriteDoc(Blueprint, Seed);
		TestTrue(TEXT("a whole write still refuses the reference"), Whole.HasError()
			&& TestKit::HasErrorCode(Whole.GetError().FormatForModel(), BlueprintDsl::ErrorCodes::LevelActorReference));

		// An entry inside a collapsed graph whose value comes from an actor literal outside it.
		UK2Node_Composite* Composite = AddNode<UK2Node_Composite>(*EventGraph);
		UEdGraph* Inner = Composite->BoundGraph;
		if (!TestNotNull(TEXT("the composite has a collapsed graph"), Inner))
		{
			return;
		}
		check(Inner);
		UK2Node_Tunnel* InnerInputs = Composite->GetEntryNode();
		InnerInputs->CreateUserDefinedPin(TEXT("Target"), ObjectType(AActor::StaticClass()), EGPD_Output);
		UK2Node_CustomEvent* InnerEvent = AddNode<UK2Node_CustomEvent>(*Inner);
		InnerEvent->CustomFunctionName = TEXT("DslInnerEntry");
		UK2Node_CallFunction* InnerPrint = AddCall(*Inner, GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, PrintString));
		UK2Node_CallFunction* InnerName = AddCall(*Inner, GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, GetDisplayName));
		UK2Node_Literal* OuterLiteral = AddNode<UK2Node_Literal>(*EventGraph);
		OuterLiteral->SetObjectRef(LevelScript->Actor);
		if (!TestTrue(TEXT("the outside literal feeds the inner entry's chain"),
			Schema->TryCreateConnection(InnerEvent->FindPin(UEdGraphSchema_K2::PN_Then), InnerPrint->GetExecPin())
			&& Schema->TryCreateConnection(InnerName->GetReturnValuePin(), InnerPrint->FindPin(TEXT("InString")))
			&& Schema->TryCreateConnection(InnerInputs->FindPin(TEXT("Target"), EGPD_Output), InnerName->FindPin(TEXT("Object")))
			&& Schema->TryCreateConnection(OuterLiteral->GetValuePin(), Composite->FindPin(TEXT("Target"), EGPD_Input))))
		{
			return;
		}
		const TValueOrError<FGraphDslResult, FGraphDslError> InnerRead = ReadDoc(Blueprint, EntryScope(TEXT("DslInnerEntry")));
		const FString InnerMessage = InnerRead.HasError() ? InnerRead.GetError().FormatForModel() : FString();
		TestTrue(FString::Printf(TEXT("the inner entry's read is refused with level-actor-reference (got: %s)"), *InnerMessage),
			InnerRead.HasError() && TestKit::HasErrorCode(InnerMessage, BlueprintDsl::ErrorCodes::LevelActorReference));
	});

	// D-17: a multi-output call binds its outputs in order, and a member another class also declares reads with its owner.
	It(TEXT("BindOrderAndOwnedMembers"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("BindOrder"));
		AddMeshComponent(Blueprint, TEXT("DslMesh"));
		const FString Scope = EntryScope(TEXT("DslOwned"));
		if (!WriteOk(Blueprint, TEXT(
			"(event `DslOwned`\n"
			"  (bind (_min _max) (break `Box` (`KismetMathLibrary.MakeBox` (1 2 3) (4 5 6))))\n"
			"  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_VectorToString` _max))\n"
			"  (`KismetSystemLibrary.PrintString` (`KismetSystemLibrary.GetDisplayName` (`ActorComponent.GetOwner` (`self.DslMesh`)))))\n"),
			Scope, TEXT("the seed")))
		{
			return;
		}
		const FString Read = ReadText(Blueprint, Scope);
		ExpectContains(TEXT("the read"), Read, TEXT("(bind (_min _max)"));
		ExpectContains(TEXT("the read"), Read, TEXT("`ActorComponent.GetOwner`"));
		TestFalse(FString::Printf(TEXT("no member reads bare (got: %s)"), *Read), Read.Contains(TEXT("|GetOwner")));
		ExpectNoOpWrite(Blueprint, *FBlueprintEditorUtils::FindEventGraph(&Blueprint), Scope, TEXT("writing the read back"));
	});

	// D-21: an enhanced input action event writes and reads back.
	It(TEXT("EnhancedInputEventRoundTrips"), [this]()
	{
		UClass* ActionClass = FindFirstObject<UClass>(TEXT("InputAction"), EFindFirstObjectOptions::NativeFirst);
		if (!ActionClass)
		{
			AddInfo(TEXT("The EnhancedInput plugin is not loaded; skipped."));
			return;
		}
		const FString PackageName = MakeUniqueObjectName(nullptr, UPackage::StaticClass(), FName(TEXT("/Temp/DslReadsInput/IA_DslReads"))).ToString();
		UPackage* Package = CreatePackage(*PackageName);
		UObject* Action = NewObject<UObject>(Package, ActionClass, FName(FPackageName::GetShortName(PackageName)), RF_Public | RF_Standalone);
		ON_SCOPE_EXIT { Action->ClearFlags(RF_Standalone); Package->SetFlags(RF_Transient); };
		UBlueprint& Blueprint = Make(TEXT("EnhancedInput"));
		const FString Label = FString::Printf(TEXT("EnhancedInput|%s"), *PackageName);
		const FString Scope = FString::Printf(TEXT("%s/%s"), *GraphScope(), *Names::EncodeScopeSegment(Label));
		if (!WriteOk(Blueprint, FString::Printf(TEXT(
			"(event `%s`\n"
			"  (:`Triggered` (`KismetSystemLibrary.PrintString` \"fired\")))\n"), *Label), Scope, TEXT("the enhanced input event")))
		{
			return;
		}
		ExpectContains(TEXT("the read"), ReadText(Blueprint, Scope), FString::Printf(TEXT("(event `%s`"), *Label));
		ExpectNoOpWrite(Blueprint, *FBlueprintEditorUtils::FindEventGraph(&Blueprint), Scope, TEXT("writing the read back"));
	});

	// D-27: a bare word is a local, and a bare member name says how to spell the member.
	It(TEXT("BareMemberNameSaysSelf"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("BareMember"));
		AddVariable(Blueprint, TEXT("DslHealth"), StringType());
		const FString Refusal = WriteRefusal(Blueprint, TEXT(
			"(event `DslBare`\n"
			"  (`KismetSystemLibrary.PrintString` DslHealth))\n"), EntryScope(TEXT("DslBare")), TEXT("a bare member name"));
		ExpectContains(TEXT("the refusal"), Refusal, TEXT("Undefined variable \"DslHealth\""));
		ExpectContains(TEXT("the refusal"), Refusal, TEXT("`self.DslHealth`"));
		ExpectContains(TEXT("the docs"), BlueprintDsl::UsageDocs(), TEXT("Every bare non-literal atom is a local reference."));
	});

	// D-28: a function graph whose name has a space reads and is called by that name.
	It(TEXT("SpacedFunctionGraphName"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("SpacedFunction"));
		AddOwnFunction(Blueprint, TEXT("Dsl Spaced Fn"), TEXT("Test"));
		const FString Scope = EntryScope(TEXT("DslCallsSpaced"));
		if (!WriteOk(Blueprint, TEXT(
			"(event `DslCallsSpaced`\n"
			"  (`self.Dsl Spaced Fn`))\n"
			"\n"
			"(fn `Dsl Spaced Fn`\n"
			"  (`KismetSystemLibrary.PrintString` \"spaced\"))\n"), FString(), TEXT("the call and the function")))
		{
			return;
		}
		const FString Read = ReadText(Blueprint);
		ExpectContains(TEXT("the read"), Read, TEXT("(fn `Dsl Spaced Fn`"));
		ExpectContains(TEXT("the read"), Read, TEXT("(`self.Dsl Spaced Fn`)"));
		ExpectContains(TEXT("the function read"), ReadText(Blueprint, TEXT("Dsl Spaced Fn")), TEXT("\"spaced\""));
	});

	// D-29: another instance's member of this Blueprint's class, and an event bound to an inherited component.
	It(TEXT("OtherInstanceAndInheritedComponent"), [this]()
	{
		UBlueprint& Blueprint = *Temp.MakeWithDefaultEvents(TEXT("GraphDslReadFixes"), TEXT("Inherited"), ACharacter::StaticClass());
		ClearEventGraphs(Blueprint);
		AddVariable(Blueprint, TEXT("DslScore"), IntType());
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		AddObjectVariable(Blueprint, TEXT("DslPeer"), Blueprint.GeneratedClass, false);
		const FString ClassRef = UE::BlueprintReferences::GetTypeReference(*Blueprint.GeneratedClass.Get());
		const FString Scope = EntryScope(TEXT("DslPeerRead"));
		if (WriteOk(Blueprint, FString::Printf(TEXT(
			"(event `DslPeerRead`\n"
			"  (`KismetSystemLibrary.PrintString` (`KismetStringLibrary.Conv_IntToString` (`%s.DslScore` (`self.DslPeer`)))))\n"), *ClassRef),
			Scope, TEXT("a read of another instance's member")))
		{
			ExpectContains(TEXT("the read"), ReadText(Blueprint, Scope), FString::Printf(TEXT("`%s.DslScore`"), *ClassRef));
			ExpectNoOpWrite(Blueprint, *FBlueprintEditorUtils::FindEventGraph(&Blueprint), Scope, TEXT("writing the peer read back"));
		}
		const FString BoundScope = EntryScope(TEXT("self.CapsuleComponent.OnComponentHit"));
		if (WriteOk(Blueprint, TEXT(
			"(event `self.CapsuleComponent.OnComponentHit`\n"
			"  (`KismetSystemLibrary.PrintString` \"hit\"))\n"), BoundScope, TEXT("an event bound to the inherited capsule")))
		{
			ExpectContains(TEXT("the read"), ReadText(Blueprint, BoundScope), TEXT("(event `self.CapsuleComponent.OnComponentHit`"));
		}
	});

	// A macro with no pins reads as its own entry, and writing that read back changes nothing.
	It(TEXT("PinlessMacroWritesBack"), [this]()
	{
		UBlueprint& Blueprint = Make(TEXT("PinlessMacro"));
		UEdGraph* Macro = FBlueprintEditorUtils::CreateNewGraph(&Blueprint, TEXT("DslBare"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		FBlueprintEditorUtils::AddMacroGraph(&Blueprint, Macro, /*bIsUserCreated*/ true, nullptr);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		ExpectContains(TEXT("the macro's read"), ReadText(Blueprint, TEXT("DslBare")), TEXT("(macro `DslBare`"));
		ExpectNoOpWrite(Blueprint, *Macro, TEXT("DslBare"), TEXT("writing the pinless macro back"));
	});
}
} // namespace BlueprintDslReadFixesTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
