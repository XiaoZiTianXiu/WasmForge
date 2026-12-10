// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslDomain.h"
#include "BlueprintDslTestBlueprint.h"
#include "BlueprintDslTestFixture.h"
#include "BlueprintDslToolset.h"
#include "BlueprintToolset.h"

#include "Algo/Count.h"
#include "Components/SceneComponent.h"
#include "Curves/CurveFloat.h"
#include "EdGraphNode_Comment.h"
#include "GameFramework/Pawn.h"
#include "K2Node_Composite.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_Self.h"
#include "K2Node_Tunnel.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "GraphDsl/GraphDslService.h"
#include "Misc/ScopeExit.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslDiffTestScope
{

using namespace BlueprintDslTest;

namespace
{
	const TCHAR* const HelloDsl = TEXT("(event DoThing\n\t(KismetSystemLibrary.PrintString \"hello\"))\n");
	const TCHAR* const GoodbyeDsl = TEXT("(event DoThing\n\t(KismetSystemLibrary.PrintString \"goodbye\"))\n");

	// DiffString prints only the lines that differ, each led by "+ [", "- [" or "~ [".
	int32 CountChanges(const FString& Diff)
	{
		TArray<FString> Lines;
		Diff.ParseIntoArrayLines(Lines);
		return Algo::CountIf(Lines, [](const FString& Line)
		{
			return Line.StartsWith(TEXT("+ [")) || Line.StartsWith(TEXT("- [")) || Line.StartsWith(TEXT("~ ["));
		});
	}

	AActor* DefaultsOf(UBlueprint* Blueprint)
	{
		return Blueprint->GeneratedClass ? Cast<AActor>(Blueprint->GeneratedClass->GetDefaultObject()) : nullptr;
	}

	UK2Node_CallFunction* AddPrint(UEdGraph& Graph, const TCHAR* Text)
	{
		UK2Node_CallFunction* Node = NewObject<UK2Node_CallFunction>(&Graph);
		Node->FunctionReference.SetExternalMember(GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, PrintString), UKismetSystemLibrary::StaticClass());
		Graph.AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
		Node->CreateNewGuid();
		Node->PostPlacedNewNode();
		Node->AllocateDefaultPins();
		GetDefault<UEdGraphSchema_K2>()->TrySetDefaultValue(*Node->FindPinChecked(TEXT("InString")), Text);
		return Node;
	}

	/** A K2_DestroyActor call, whose target pin takes several links. */
	UK2Node_CallFunction* AddDestroyActor(UEdGraph& Graph)
	{
		UK2Node_CallFunction* Node = NewObject<UK2Node_CallFunction>(&Graph);
		Node->FunctionReference.SetExternalMember(GET_FUNCTION_NAME_CHECKED(AActor, K2_DestroyActor), AActor::StaticClass());
		Graph.AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
		Node->CreateNewGuid();
		Node->PostPlacedNewNode();
		Node->AllocateDefaultPins();
		return Node;
	}

	void Link(UEdGraphNode& From, const TCHAR* OutputPin, UEdGraphNode& To, const TCHAR* InputPin)
	{
		From.FindPinChecked(FName(OutputPin), EGPD_Output)->MakeLinkTo(To.FindPinChecked(FName(InputPin), EGPD_Input));
	}

	/** A macro of Blueprint with an exec input In and an exec output Out, left unwired. */
	struct FDiffMacro
	{
		UEdGraph* Graph = nullptr;
		UK2Node_Tunnel* Entry = nullptr;
		UK2Node_Tunnel* Exit = nullptr;
	};

	FDiffMacro AddMacro(UBlueprint& Blueprint, const TCHAR* Name = TEXT("DiffMacro"))
	{
		FDiffMacro Macro;
		Macro.Graph = FBlueprintEditorUtils::CreateNewGraph(&Blueprint, FName(Name), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		FBlueprintEditorUtils::AddMacroGraph(&Blueprint, Macro.Graph, /*bIsUserCreated*/ false, nullptr);
		for (UEdGraphNode* Node : Macro.Graph->Nodes)
		{
			if (UK2Node_Tunnel* Tunnel = Cast<UK2Node_Tunnel>(Node))
			{
				(Tunnel->bCanHaveOutputs ? Macro.Entry : Macro.Exit) = Tunnel;
			}
		}
		check(Macro.Entry && Macro.Exit);
		Macro.Entry->CreateUserDefinedPin(TEXT("In"), PinType(UEdGraphSchema_K2::PC_Exec), EGPD_Output);
		Macro.Exit->CreateUserDefinedPin(TEXT("Out"), PinType(UEdGraphSchema_K2::PC_Exec), EGPD_Input);
		return Macro;
	}

	/** A macro that runs In through one PrintString of Text to Out. */
	UK2Node_CallFunction* AddPrintMacro(UBlueprint& Blueprint, const TCHAR* Text)
	{
		const FDiffMacro Macro = AddMacro(Blueprint);
		UK2Node_CallFunction* Print = AddPrint(*Macro.Graph, Text);
		Link(*Macro.Entry, TEXT("In"), *Print, TEXT("execute"));
		Link(*Print, TEXT("then"), *Macro.Exit, TEXT("Out"));
		return Print;
	}

	template <typename TNode>
	TNode* SpawnIn(UEdGraph& Graph)
	{
		TNode* Node = NewObject<TNode>(&Graph);
		Graph.AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
		Node->CreateNewGuid();
		Node->PostPlacedNewNode();
		Node->AllocateDefaultPins();
		return Node;
	}
}

BEGIN_DEFINE_SPEC(FBlueprintDslDiffSpec, "AIAssistant.Toolsets.BlueprintToolsets.BlueprintDslToolset.Diff", BlueprintDslTest::SpecFlags)
	FTempBlueprints Temp;
	TUniquePtr<UE::ToolsetRegistry::FToolCallExceptionHandler> Errors;

	UBlueprint* Make(const TCHAR* Name) { return Temp.Make(TEXT("GraphDslDiff"), Name); }

	UBlueprint* MakePawn(const TCHAR* Name)
	{
		Temp.Assets.Add(MakeUnique<UE::GraphDsl::TestKit::TGraphDslAssetFixture<UBlueprint>>(
			*FString::Printf(TEXT("/Temp/GraphDslDiff_%s"), Name), Name,
			[this](UPackage* Package, const TCHAR* AssetName)
			{
				Package->ClearFlags(RF_Transient);
				const FName Unique = MakeUniqueObjectName(Package, UBlueprint::StaticClass(), FName(AssetName));
				UBlueprint* Created = FKismetEditorUtilities::CreateBlueprint(
					APawn::StaticClass(), Package, Unique, BPTYPE_Normal,
					UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
				Temp.Fixtures.Fixtures.Add(Created);
				return Created;
			}));
		UBlueprint* Blueprint = Temp.Assets.Last()->Asset;
		ClearEventGraphs(*Blueprint);
		return Blueprint;
	}

	FString Diff(const FString& OldPath, const FString& NewPath)
	{
		FString Result;
		Errors->CaptureErrorsIn([this, &Result, &OldPath, &NewPath]()
		{
			Result = UBlueprintDslToolset::Diff(OldPath, NewPath);
		});
		return Result;
	}

	FString FindReferences(const FString& AssetPath, const FString& Query)
	{
		FString Result;
		Errors->CaptureErrorsIn([&Result, &AssetPath, &Query]()
		{
			Result = UBlueprintDslToolset::FindNodeReferences(AssetPath, Query);
		});
		return Result;
	}

	FString Diff(UBlueprint* Old, UBlueprint* New) { return Diff(Old->GetPathName(), New->GetPathName()); }

	FGraphDslReadResult Read(UBlueprint* Blueprint, const FString& Scope = FString())
	{
		FGraphDslReadResult Result;
		Errors->CaptureErrorsIn([this, &Result, Blueprint, &Scope]()
		{
			Result = UBlueprintDslToolset::Read(Blueprint->GetPathName(), Scope);
		});
		return Result;
	}

	void Write(UBlueprint* Blueprint, const FString& Dsl)
	{
		Errors->CaptureErrorsIn([this, Blueprint, &Dsl]()
		{
			UBlueprintDslToolset::Write(Blueprint->GetPathName(), Dsl);
		});
	}

	FString Edit(UBlueprint* Blueprint, const FString& Old, const FString& New, const FString& Revision, const FString& Scope)
	{
		FGraphDslTextReplacement Replacement;
		Replacement.OldString = Old;
		Replacement.NewString = New;
		Errors->CaptureErrorsIn([Blueprint, &Replacement, &Revision, &Scope]()
		{
			UBlueprintDslToolset::Edit(Blueprint->GetPathName(), { Replacement }, Revision, Scope);
		});
		return Read(Blueprint, Scope).Dsl;
	}

	// Adds a mesh component and compiles so the class defaults carry it.
	void AddMeshAndCompile(UBlueprint* Blueprint)
	{
		AddMeshComponent(*Blueprint, TEXT("DiffMesh"));
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
	}
END_DEFINE_SPEC(FBlueprintDslDiffSpec)

void FBlueprintDslDiffSpec::Define()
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

	It(TEXT("is empty for two matching Blueprints"), [this]()
	{
		UBlueprint* Old = Make(TEXT("SameOld"));
		UBlueprint* New = Make(TEXT("SameNew"));
		Write(Old, HelloDsl);
		Write(New, HelloDsl);
		TestEqualSensitive(TEXT("diff"), Diff(Old, New), FString());
	});

	It(TEXT("shows a free-standing comment box only one Blueprint has, and is empty when both have it"), [this]()
	{
		const TCHAR* const BoxedDsl = TEXT("(event DoThing\n\t; Notes\n\t_\n\t(KismetSystemLibrary.PrintString \"hello\"))\n");
		UBlueprint* Old = Make(TEXT("FreeBoxOld"));
		UBlueprint* New = Make(TEXT("FreeBoxNew"));
		Write(Old, HelloDsl);
		Write(New, BoxedDsl);
		TArray<UEdGraphNode_Comment*> Boxes;
		FBlueprintEditorUtils::GetAllNodesOfClass(New, Boxes);
		TestEqual(TEXT("the new Blueprint has the box"), Boxes.Num(), 1);
		const FString Result = Diff(Old, New);
		TestTrue(FString::Printf(TEXT("the box is reported (got: %s)"), *Result), Result.Contains(TEXT("Notes")));
		TestEqual(TEXT("as two added lines, the header and its _"), CountChanges(Result), 2);
		Write(Old, BoxedDsl);
		TestEqualSensitive(TEXT("two Blueprints with the same box diff empty"), Diff(Old, New), FString());
	});

	It(TEXT("shows a changed literal as the old and new line"), [this]()
	{
		UBlueprint* Old = Make(TEXT("LiteralOld"));
		UBlueprint* New = Make(TEXT("LiteralNew"));
		Write(Old, HelloDsl);
		Write(New, GoodbyeDsl);
		const FString Result = Diff(Old, New);
		TestTrue(TEXT("old line removed"), Result.Contains(TEXT("hello")));
		TestTrue(TEXT("new line added"), Result.Contains(TEXT("goodbye")));
		TestTrue(TEXT("graph named"), Result.Contains(TEXT("graph ") + UEdGraphSchema_K2::GN_EventGraph.ToString()));
		TestEqual(TEXT("exactly one line changed"), CountChanges(Result), 1);
	});

	It(TEXT("shows a changed class default"), [this]()
	{
		UBlueprint* Old = Make(TEXT("DefaultOld"));
		UBlueprint* New = Make(TEXT("DefaultNew"));
		AActor* Defaults = DefaultsOf(New);
		if (!TestNotNull(TEXT("new defaults"), Defaults))
		{
			return;
		}
		check(Defaults);
		Defaults->InitialLifeSpan = 7.f;
		const FString Result = Diff(Old, New);
		TestTrue(TEXT("property named"), Result.Contains(TEXT("initialLifeSpan")));
		TestEqual(TEXT("nothing else changed"), CountChanges(Result), 1);
	});

	It(TEXT("shows a component only one Blueprint has"), [this]()
	{
		UBlueprint* Old = Make(TEXT("ComponentOld"));
		UBlueprint* New = Make(TEXT("ComponentNew"));
		AddMeshAndCompile(New);
		TestTrue(TEXT("component added"), Diff(Old, New).Contains(TEXT("DiffMesh")));
	});

	It(TEXT("shows the class change and only the defaults a Pawn parent changes"), [this]()
	{
		UBlueprint* Old = Make(TEXT("ParentActor"));
		UBlueprint* New = MakePawn(TEXT("ParentPawn"));
		const FString Result = Diff(Old, New);
		TestTrue(*FString::Printf(TEXT("old parent in:\n%s"), *Result.Left(3000)), Result.Contains(TEXT("/Script/Engine.Actor")));
		TestTrue(TEXT("new parent"), Result.Contains(TEXT("/Script/Engine.Pawn")));
		TestTrue(TEXT("a pawn-only property is added"), Result.Contains(TEXT("autoPossessPlayer")));
		TestTrue(TEXT("a default the pawn changes"), Result.Contains(TEXT("bReplicates")));
		TestFalse(TEXT("a shared default stays out"), Result.Contains(TEXT("bCanBeDamaged")));
		TestFalse(TEXT("a shared default stays out"), Result.Contains(TEXT("bHidden")));
	});

	It(TEXT("shows a new function graph and an overridden component property"), [this]()
	{
		UBlueprint* Old = Make(TEXT("FunctionOld"));
		UBlueprint* New = Make(TEXT("FunctionNew"));
		AddMeshAndCompile(Old);
		AddMeshAndCompile(New);
		AddOwnFunction(*New, TEXT("DiffExtra"), TEXT("Test"));
		const USCS_Node* Node = New->SimpleConstructionScript ? New->SimpleConstructionScript->FindSCSNode(TEXT("DiffMesh")) : nullptr;
		USceneComponent* Template = Node ? Cast<USceneComponent>(Node->ComponentTemplate) : nullptr;
		if (!TestNotNull(TEXT("component template"), Template))
		{
			return;
		}
		check(Template);
		Template->bHiddenInGame = true;
		FKismetEditorUtilities::CompileBlueprint(New);

		const FString Result = Diff(Old, New);
		TestTrue(TEXT("function graph added"), Result.Contains(TEXT("DiffExtra")));
		TestTrue(*FString::Printf(TEXT("component property changed in:\n%s"), *Result), Result.Contains(TEXT("bHiddenInGame")));
		TestTrue(TEXT("new graph named"), Result.Contains(TEXT("graph DiffExtra")));
		TestFalse(TEXT("a graph that matches gets no section"), Result.Contains(TEXT("graph ") + UEdGraphSchema_K2::GN_EventGraph.ToString()));
	});

	It(TEXT("raises for an asset that is not a Blueprint"), [this]()
	{
		UBlueprint* Blueprint = Make(TEXT("NotBlueprintOther"));
		UE::GraphDsl::TestKit::TGraphDslAssetFixture<UCurveFloat> Curve(TEXT("/Temp/GraphDslDiff_NotBlueprint"));
		AddExpectedErrorPlain(TEXT("Not a Blueprint"));
		Diff(Curve.Path, Blueprint->GetPathName());
		const FString Message = Errors->GetException();
		TestTrue(FString::Printf(TEXT("refusal names the type (got: %s)"), *Message), Message.Contains(TEXT("Not a Blueprint")));
		Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
	});

	It(TEXT("raises for a Blueprint subclass instead of returning an empty diff, and diffs a macro library"), [this]()
	{
		UBlueprint* Plain = Make(TEXT("RefusePlain"));
		UE::GraphDsl::TestKit::TGraphDslAssetFixture<UBlueprintDslUnlistedTestBlueprint> Unlisted(TEXT("/Temp/GraphDslDiff_Unlisted"));
		UE::GraphDsl::TestKit::TGraphDslAssetFixture<UBlueprint> MacroLibrary(TEXT("/Temp/GraphDslDiff_MacroLibrary"), TEXT("Macros"),
			[this](UPackage* Package, const TCHAR* AssetName)
			{
				Package->ClearFlags(RF_Transient);
				UBlueprint* Created = FKismetEditorUtilities::CreateBlueprint(
					UObject::StaticClass(), Package, FName(AssetName), BPTYPE_MacroLibrary,
					UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
				Temp.Fixtures.Fixtures.Add(Created);
				return Created;
			});

		AddExpectedErrorPlain(TEXT("assets are not supported"));
		Diff(Unlisted.Path, Plain->GetPathName());
		TestTrue(TEXT("a subclass on the old side is refused"), Errors->GetException().Contains(TEXT("assets are not supported")));
		Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();

		AddExpectedErrorPlain(TEXT("assets are not supported"));
		Diff(Plain->GetPathName(), Unlisted.Path);
		TestTrue(TEXT("a subclass on the new side is refused"), Errors->GetException().Contains(TEXT("assets are not supported")));
		Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();

		// A macro library's macros are graphs like any other.
		Diff(Plain->GetPathName(), MacroLibrary.Path);
		TestEqualSensitive(TEXT("a macro library diffs"), Errors->GetException(), FString());
		Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
	});

	It(TEXT("leaves both Blueprints' status and dirty state alone"), [this]()
	{
		UBlueprint* Old = Make(TEXT("StateOld"));
		UBlueprint* New = Make(TEXT("StateNew"));
		Write(Old, HelloDsl);
		Write(New, GoodbyeDsl);
		const EBlueprintStatus OldStatus = Old->Status;
		const EBlueprintStatus NewStatus = New->Status;
		const bool bOldDirty = Old->GetOutermost()->IsDirty();
		const bool bNewDirty = New->GetOutermost()->IsDirty();

		Diff(Old, New);

		TestEqual(TEXT("old status"), Old->Status, OldStatus);
		TestEqual(TEXT("new status"), New->Status, NewStatus);
		TestEqual(TEXT("old dirty"), Old->GetOutermost()->IsDirty(), bOldDirty);
		TestEqual(TEXT("new dirty"), New->GetOutermost()->IsDirty(), bNewDirty);
	});

	It(TEXT("leaves no session on a scope the caller had not read"), [this]()
	{
		UBlueprint* Old = Make(TEXT("LeakOld"));
		UBlueprint* New = Make(TEXT("LeakNew"));
		Write(Old, HelloDsl);
		Write(New, GoodbyeDsl);
		const FString Scope = UEdGraphSchema_K2::GN_EventGraph.ToString();
		UE::GraphDsl::FGraphDslSessionManager& Sessions = UE::GraphDsl::FGraphDslService::Get().GetSessionManager();
		const FName DomainName = UE::GraphDsl::BlueprintDsl::FBlueprintDslDomain::Get().GetInfo().DomainName;
		Sessions.Remove(Old->GetPathName(), Scope, DomainName);
		Sessions.Remove(New->GetPathName(), Scope, DomainName);

		Diff(Old, New);

		TestNull(TEXT("old side session"), Sessions.Find(Old->GetPathName(), Scope, DomainName));
		TestNull(TEXT("new side session"), Sessions.Find(New->GetPathName(), Scope, DomainName));
	});

	Describe(TEXT("node id styles"), [this]()
	{
		It(TEXT("tells a palette type id used as a Graph DSL call head where to find a reference"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("PaletteHead"));
			AddExpectedErrorPlain(TEXT("Apply failed"), EAutomationExpectedErrorFlags::Contains, -1);
			Write(Blueprint, TEXT("(event DoThing\n\t(`Development|PrintString` \"hello\"))\n"));
			const FString Message = Errors->GetException();
			TestTrue(FString::Printf(TEXT("names palette type ids (got: %s)"), *Message), Message.Contains(TEXT("palette type id")));
			TestTrue(TEXT("points to FindNodeReferences"), Message.Contains(TEXT("FindNodeReferences")));
			Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
		});

		It(TEXT("keeps the palette hint off the dialect's own pipe heads"), [this]()
		{
			for (const TCHAR* Head : { TEXT("Timeline|DoesNotExist"), TEXT("|MakeArrya") })
			{
				UBlueprint* Blueprint = Make(TEXT("PipeHeads"));
				AddExpectedErrorPlain(TEXT("Apply failed"), EAutomationExpectedErrorFlags::Contains, -1);
				Write(Blueprint, FString::Printf(TEXT("(event DoThing\n\t(`%s` \"hello\"))\n"), Head));
				const FString Message = Errors->GetException();
				TestFalse(FString::Printf(TEXT("no palette hint for %s (got: %s)"), Head, *Message), Message.Contains(TEXT("palette type id")));
				TestTrue(FString::Printf(TEXT("the write still failed for %s"), Head), !Message.IsEmpty());
				Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
			}
		});

		It(TEXT("points an unknown head with no suggestion to FindNodeReferences"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("NoSuggestion"));
			AddExpectedErrorPlain(TEXT("Apply failed"), EAutomationExpectedErrorFlags::Contains, -1);
			Write(Blueprint, TEXT("(event DoThing\n\t(`ZzzNoSuchOwner.ZzzNoSuchMember` \"hello\"))\n"));
			const FString Message = Errors->GetException();
			TestTrue(FString::Printf(TEXT("names FindNodeReferences (got: %s)"), *Message), Message.Contains(TEXT("FindNodeReferences")));
			Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
		});

		It(TEXT("finds a node's reference by its palette name"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("FindReferences"));
			const FString Result = FindReferences(Blueprint->GetPathName(), TEXT("print string"));
			TestTrue(FString::Printf(TEXT("the reference is listed (got: %s)"), *Result.Left(600)),
				Result.Contains(TEXT("`KismetSystemLibrary.PrintString` (palette: ")));
		});

		It(TEXT("says when nothing matches"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("FindNothing"));
			TestEqual(TEXT("no matches"), FindReferences(Blueprint->GetPathName(), TEXT("zzzqqqnotanode")),
				FString(TEXT("No node references match \"zzzqqqnotanode\".")));
		});

		It(TEXT("caps a broad query and says how many more"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("FindCap"));
			const FString Result = FindReferences(Blueprint->GetPathName(), TEXT("get"));
			TArray<FString> Lines;
			Result.ParseIntoArrayLines(Lines);
			if (TestTrue(TEXT("the query lists matches"), Lines.Num() > 1))
			{
				TestEqual(TEXT("fifty matches plus the cap line"), Lines.Num(), 51);
				TestTrue(FString::Printf(TEXT("cap line (got: %s)"), *Lines.Last()),
					Lines.Last().EndsWith(TEXT(" more matches; refine the query.")));
			}
		});

		It(TEXT("searches a function library's function graph"), [this]()
		{
			UE::GraphDsl::TestKit::TGraphDslAssetFixture<UBlueprint> Library(TEXT("/Temp/GraphDslDiff_FunctionLibrary"), TEXT("Library"),
				[this](UPackage* Package, const TCHAR* AssetName)
				{
					Package->ClearFlags(RF_Transient);
					UBlueprint* Created = FKismetEditorUtilities::CreateBlueprint(
						UBlueprintFunctionLibrary::StaticClass(), Package, FName(AssetName), BPTYPE_FunctionLibrary,
						UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
					Temp.Fixtures.Fixtures.Add(Created);
					return Created;
				});
			AddOwnFunction(*Library.Asset, TEXT("LibraryFunction"), TEXT("Test"));
			const FString Result = FindReferences(Library.Path, TEXT("print string"));
			TestTrue(FString::Printf(TEXT("the reference is listed (got: %s)"), *Result.Left(300)),
				Result.Contains(TEXT("KismetSystemLibrary.PrintString")));
		});

		It(TEXT("refuses FindNodeReferences on a Blueprint subclass"), [this]()
		{
			UE::GraphDsl::TestKit::TGraphDslAssetFixture<UBlueprintDslUnlistedTestBlueprint> Unlisted(TEXT("/Temp/GraphDslDiff_FindNodesSubclass"));
			AddExpectedErrorPlain(TEXT("assets are not supported"), EAutomationExpectedErrorFlags::Contains, -1);
			Errors->CaptureErrorsIn([&Unlisted]()
			{
				UBlueprintDslToolset::FindNodeReferences(Unlisted.Path, TEXT("print"));
			});
			TestTrue(TEXT("the subclass is refused"), Errors->GetException().Contains(TEXT("assets are not supported")));
			Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
		});
	});

	Describe(TEXT("Read sessions"), [this]()
	{
		It(TEXT("survives a read of another scope"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("TwoScopes"));
			Write(Blueprint, HelloDsl);
			const FString Revision = Read(Blueprint).Revision;
			Read(Blueprint, UEdGraphSchema_K2::GN_EventGraph.ToString());
			const FString Edited = Edit(Blueprint, TEXT("\"hello\""), TEXT("\"changed\""), Revision, FString());
			TestTrue(TEXT("the first read's revision still edits"), Edited.Contains(TEXT("\"changed\"")));
		});

		It(TEXT("goes stale when the asset really changes after the read"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("RealChange"));
			Write(Blueprint, HelloDsl);
			const FString Revision = Read(Blueprint).Revision;
			Blueprint->Modify();
			AddOwnFunction(*Blueprint, TEXT("DiffLate"), TEXT("Test"));

			AddExpectedErrorPlain(TEXT("Stale revision:"));
			Edit(Blueprint, TEXT("\"hello\""), TEXT("\"changed\""), Revision, FString());
			TestTrue(TEXT("the edit was refused"), Errors->GetException().Contains(TEXT("Stale revision:")));
			Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
		});
	});

	Describe(TEXT("with an Edit session open on a diffed Blueprint"), [this]()
	{
		auto ExpectEditAfterDiff = [this](const TCHAR* Name, const FString& Scope)
		{
			UBlueprint* Old = Make(*FString::Printf(TEXT("%sOld"), Name));
			UBlueprint* New = Make(*FString::Printf(TEXT("%sNew"), Name));
			Write(Old, HelloDsl);
			Write(New, GoodbyeDsl);
			const FString Revision = Read(Old, Scope).Revision;

			Diff(Old, New);
			Diff(New, Old);

			const FString Edited = Edit(Old, TEXT("\"hello\""), TEXT("\"changed\""), Revision, Scope);
			TestTrue(TEXT("the earlier revision still edits"), Edited.Contains(TEXT("\"changed\"")));
		};

		It(TEXT("keeps a whole-asset revision editable"), [this, ExpectEditAfterDiff]()
		{
			ExpectEditAfterDiff(TEXT("SessionAsset"), FString());
		});

		It(TEXT("keeps a graph-scoped revision editable"), [this, ExpectEditAfterDiff]()
		{
			ExpectEditAfterDiff(TEXT("SessionGraph"), UEdGraphSchema_K2::GN_EventGraph.ToString());
		});
	});

	Describe(TEXT("macro graphs"), [this]()
	{
		It(TEXT("is empty for two matching macros"), [this]()
		{
			UBlueprint* Old = Make(TEXT("MacroSameOld"));
			UBlueprint* New = Make(TEXT("MacroSameNew"));
			AddPrintMacro(*Old, TEXT("hello"));
			AddPrintMacro(*New, TEXT("hello"));
			TestEqualSensitive(TEXT("diff"), Diff(Old, New), FString());
		});

		It(TEXT("shows a node's comment, comment bubble and enabled state"), [this]()
		{
			struct FCase
			{
				const TCHAR* Name;
				TFunction<void(UEdGraphNode&)> Both;
				TFunction<void(UEdGraphNode&)> NewOnly;
			};
			auto Comment = [](UEdGraphNode& Node) { Node.NodeComment = TEXT("prints the greeting"); };
			const FCase Cases[] = {
				{ TEXT("Comment"), [](UEdGraphNode&) {}, Comment },
				{ TEXT("Bubble"), Comment, [](UEdGraphNode& Node) { Node.bCommentBubbleVisible = true; } },
				{ TEXT("Pinned"), Comment, [](UEdGraphNode& Node) { Node.bCommentBubblePinned = true; } },
				{ TEXT("Enabled"), [](UEdGraphNode&) {}, [](UEdGraphNode& Node) { Node.SetEnabledState(ENodeEnabledState::Disabled); } },
			};
			for (const FCase& Case : Cases)
			{
				UBlueprint* Old = Make(*FString::Printf(TEXT("Macro%sOld"), Case.Name));
				UBlueprint* New = Make(*FString::Printf(TEXT("Macro%sNew"), Case.Name));
				UK2Node_CallFunction* OldPrint = AddPrintMacro(*Old, TEXT("hello"));
				UK2Node_CallFunction* NewPrint = AddPrintMacro(*New, TEXT("hello"));
				Case.Both(*OldPrint);
				Case.Both(*NewPrint);
				Case.NewOnly(*NewPrint);
				const FString Result = Diff(Old, New);
				TestTrue(FString::Printf(TEXT("%s: the macro differs (got: %s)"), Case.Name, *Result), Result.StartsWith(TEXT("macro DiffMacro\n")));
				TestEqual(FString::Printf(TEXT("%s: one line changed"), Case.Name), CountChanges(Result), 1);
			}
		});

		It(TEXT("keeps a multi-line comment on its node's line"), [this]()
		{
			UBlueprint* Old = Make(TEXT("MacroLinesOld"));
			UBlueprint* New = Make(TEXT("MacroLinesNew"));
			AddPrintMacro(*Old, TEXT("hello"));
			AddPrintMacro(*New, TEXT("hello"))->NodeComment = TEXT("first\nsecond");
			TestEqual(TEXT("one line changed"), CountChanges(Diff(Old, New)), 1);
		});

		It(TEXT("shows a changed macro input or output type"), [this]()
		{
			for (const EEdGraphPinDirection Direction : { EGPD_Output, EGPD_Input })
			{
				const TCHAR* Side = Direction == EGPD_Output ? TEXT("Input") : TEXT("Output");
				UBlueprint* Old = Make(*FString::Printf(TEXT("MacroType%sOld"), Side));
				UBlueprint* New = Make(*FString::Printf(TEXT("MacroType%sNew"), Side));
				const FDiffMacro OldMacro = AddMacro(*Old);
				const FDiffMacro NewMacro = AddMacro(*New);
				UK2Node_Tunnel* OldTunnel = Direction == EGPD_Output ? OldMacro.Entry : OldMacro.Exit;
				UK2Node_Tunnel* NewTunnel = Direction == EGPD_Output ? NewMacro.Entry : NewMacro.Exit;
				OldTunnel->CreateUserDefinedPin(TEXT("Count"), IntType(), Direction);
				NewTunnel->CreateUserDefinedPin(TEXT("Count"), FloatType(), Direction);
				const FString Result = Diff(Old, New);
				TestTrue(FString::Printf(TEXT("%s: the macro differs (got: %s)"), Side, *Result), Result.StartsWith(TEXT("macro DiffMacro\n")));
			}
		});

		It(TEXT("shows a macro instance pin that changes only direction"), [this]()
		{
			// The instance's Go pin is an input when the inner macro takes it and an output when it gives it,
			// and it sits between In and Out either way.
			auto Build = [this](const TCHAR* Name, EEdGraphPinDirection InnerDirection)
			{
				UBlueprint* Blueprint = Make(Name);
				const FDiffMacro Inner = AddMacro(*Blueprint, TEXT("DiffInner"));
				if (InnerDirection == EGPD_Output)
				{
					Inner.Entry->CreateUserDefinedPin(TEXT("Go"), PinType(UEdGraphSchema_K2::PC_Exec), EGPD_Output);
				}
				else
				{
					Inner.Exit->RemoveUserDefinedPinByName(TEXT("Out"));
					Inner.Exit->CreateUserDefinedPin(TEXT("Go"), PinType(UEdGraphSchema_K2::PC_Exec), EGPD_Input);
					Inner.Exit->CreateUserDefinedPin(TEXT("Out"), PinType(UEdGraphSchema_K2::PC_Exec), EGPD_Input);
				}
				const FDiffMacro Outer = AddMacro(*Blueprint);
				UK2Node_MacroInstance* Instance = NewObject<UK2Node_MacroInstance>(Outer.Graph);
				Instance->SetMacroGraph(Inner.Graph);
				Outer.Graph->AddNode(Instance, /*bFromUI*/ false, /*bSelectNewNode*/ false);
				Instance->CreateNewGuid();
				Instance->PostPlacedNewNode();
				Instance->AllocateDefaultPins();
				Link(*Outer.Entry, TEXT("In"), *Instance, TEXT("In"));
				return Blueprint;
			};
			UBlueprint* Old = Build(TEXT("MacroDirectionOld"), EGPD_Output);
			UBlueprint* New = Build(TEXT("MacroDirectionNew"), EGPD_Input);
			auto PinNames = [](const UBlueprint& Blueprint)
			{
				FString Names;
				for (const UEdGraphNode* Node : Blueprint.MacroGraphs.Last()->Nodes)
				{
					if (Node->IsA<UK2Node_MacroInstance>())
					{
						Names = FString::JoinBy(Node->Pins, TEXT(" "), [](const UEdGraphPin* Pin) { return Pin->PinName.ToString(); });
					}
				}
				return Names;
			};
			TestEqual(TEXT("the instance's pins are in the same order"), PinNames(*New), PinNames(*Old));
			const FString Result = Diff(Old, New);
			TestTrue(FString::Printf(TEXT("the macro holding the instance differs (got: %s)"), *Result), Result.Contains(TEXT("macro DiffMacro\n")));
		});

		It(TEXT("shows a macro pin's changed container type or reference flag, and a changed hidden default"), [this]()
		{
			auto RefType = [](FEdGraphPinType Type) { Type.bIsReference = true; return Type; };
			auto ArrayType = [](FEdGraphPinType Type) { Type.ContainerType = EPinContainerType::Array; return Type; };
			const TPair<const TCHAR*, FEdGraphPinType> Cases[] = {
				{ TEXT("Container"), ArrayType(StringType()) },
				{ TEXT("Reference"), RefType(StringType()) },
			};
			for (const TPair<const TCHAR*, FEdGraphPinType>& Case : Cases)
			{
				UBlueprint* Old = Make(*FString::Printf(TEXT("Macro%sOld"), Case.Key));
				UBlueprint* New = Make(*FString::Printf(TEXT("Macro%sNew"), Case.Key));
				AddMacro(*Old).Entry->CreateUserDefinedPin(TEXT("Text"), StringType(), EGPD_Output);
				AddMacro(*New).Entry->CreateUserDefinedPin(TEXT("Text"), Case.Value, EGPD_Output);
				const FString Result = Diff(Old, New);
				TestTrue(FString::Printf(TEXT("%s: the macro differs (got: %s)"), Case.Key, *Result), Result.StartsWith(TEXT("macro DiffMacro\n")));
			}

			UBlueprint* Old = Make(TEXT("MacroHiddenOld"));
			UBlueprint* New = Make(TEXT("MacroHiddenNew"));
			AddPrintMacro(*Old, TEXT("hello"));
			UEdGraphPin* Self = AddPrintMacro(*New, TEXT("hello"))->FindPinChecked(UEdGraphSchema_K2::PN_Self);
			TestTrue(TEXT("a static call's self pin is hidden"), Self->bHidden);
			Self->DefaultObject = UKismetSystemLibrary::StaticClass();
			const FString Result = Diff(Old, New);
			TestTrue(FString::Printf(TEXT("Hidden: the macro differs (got: %s)"), *Result), Result.StartsWith(TEXT("macro DiffMacro\n")));
		});

		It(TEXT("shows a link moved between two nodes of the same title and pins"), [this]()
		{
			auto Build = [this](const TCHAR* Name, bool bLinkFirst)
			{
				UBlueprint* Blueprint = Make(Name);
				const FDiffMacro Macro = AddMacro(*Blueprint);
				UK2Node_CallFunction* First = AddPrint(*Macro.Graph, TEXT("first"));
				UK2Node_CallFunction* Second = AddPrint(*Macro.Graph, TEXT("second"));
				Link(*Macro.Entry, TEXT("In"), bLinkFirst ? *First : *Second, TEXT("execute"));
				return Blueprint;
			};
			const FString Result = Diff(Build(TEXT("MacroRewireOld"), true), Build(TEXT("MacroRewireNew"), false));
			TestTrue(FString::Printf(TEXT("the macro differs (got: %s)"), *Result), Result.StartsWith(TEXT("macro DiffMacro\n")));
		});

		It(TEXT("is empty for equal macros whose nodes and links were made in another order"), [this]()
		{
			auto Build = [this](const TCHAR* Name, bool bFirstFirst)
			{
				UBlueprint* Blueprint = Make(Name);
				const FDiffMacro Macro = AddMacro(*Blueprint);
				Macro.Entry->CreateUserDefinedPin(TEXT("Text"), StringType(), EGPD_Output);
				const TCHAR* Durations[] = { TEXT("1.0"), TEXT("2.0") };
				UK2Node_CallFunction* Prints[2] = {};
				for (int32 Index = 0; Index < 2; ++Index)
				{
					const int32 Which = bFirstFirst ? Index : 1 - Index;
					Prints[Which] = AddPrint(*Macro.Graph, TEXT(""));
					GetDefault<UEdGraphSchema_K2>()->TrySetDefaultValue(*Prints[Which]->FindPinChecked(TEXT("Duration")), Durations[Which]);
				}
				for (int32 Index = 0; Index < 2; ++Index)
				{
					Link(*Macro.Entry, TEXT("Text"), *Prints[bFirstFirst ? Index : 1 - Index], TEXT("InString"));
				}
				Link(*Macro.Entry, TEXT("In"), *Prints[0], TEXT("execute"));
				Link(*Prints[0], TEXT("then"), *Prints[1], TEXT("execute"));
				return Blueprint;
			};
			TestEqualSensitive(TEXT("diff"), Diff(Build(TEXT("MacroOrderOld"), true), Build(TEXT("MacroOrderNew"), false)), FString());
		});

		It(TEXT("shows a multi-target call whose target links changed order"), [this]()
		{
			auto Build = [this](const TCHAR* Name, bool bFirstFirst)
			{
				UBlueprint* Blueprint = Make(Name);
				const FDiffMacro Macro = AddMacro(*Blueprint);
				Macro.Entry->CreateUserDefinedPin(TEXT("First"), ObjectType(AActor::StaticClass()), EGPD_Output);
				Macro.Entry->CreateUserDefinedPin(TEXT("Second"), ObjectType(AActor::StaticClass()), EGPD_Output);
				UK2Node_CallFunction* Destroy = AddDestroyActor(*Macro.Graph);
				Link(*Macro.Entry, bFirstFirst ? TEXT("First") : TEXT("Second"), *Destroy, TEXT("self"));
				Link(*Macro.Entry, bFirstFirst ? TEXT("Second") : TEXT("First"), *Destroy, TEXT("self"));
				Link(*Macro.Entry, TEXT("In"), *Destroy, TEXT("execute"));
				Link(*Destroy, TEXT("then"), *Macro.Exit, TEXT("Out"));
				return Blueprint;
			};
			// The call runs once per target link, in link order, so the order is part of what the macro does.
			const FString Result = Diff(Build(TEXT("MacroTargetOrderOld"), true), Build(TEXT("MacroTargetOrderNew"), false));
			TestTrue(FString::Printf(TEXT("the macro differs (got: %s)"), *Result), Result.StartsWith(TEXT("macro DiffMacro\n")));
		});

		It(TEXT("is empty for a multi-target call whose interchangeable targets were made in another order"), [this]()
		{
			auto Build = [this](const TCHAR* Name, bool bFirstFirst)
			{
				UBlueprint* Blueprint = Make(Name);
				const FDiffMacro Macro = AddMacro(*Blueprint);
				UK2Node_Self* Selves[2] = { SpawnIn<UK2Node_Self>(*Macro.Graph), SpawnIn<UK2Node_Self>(*Macro.Graph) };
				UK2Node_CallFunction* Destroy = AddDestroyActor(*Macro.Graph);
				Link(*Selves[bFirstFirst ? 0 : 1], TEXT("self"), *Destroy, TEXT("self"));
				Link(*Selves[bFirstFirst ? 1 : 0], TEXT("self"), *Destroy, TEXT("self"));
				return Blueprint;
			};
			TestEqualSensitive(TEXT("diff"), Diff(Build(TEXT("MacroSelvesOld"), true), Build(TEXT("MacroSelvesNew"), false)), FString());
		});

		It(TEXT("shows a macro instance replaced by a same-named macro of another library"), [this]()
		{
			UBlueprint* Libraries[2] = {};
			for (int32 Index = 0; Index < 2; ++Index)
			{
				Temp.Assets.Add(MakeUnique<UE::GraphDsl::TestKit::TGraphDslAssetFixture<UBlueprint>>(
					*FString::Printf(TEXT("/Temp/GraphDslDiff_MacroLibrary%d"), Index), TEXT("DiffMacros"),
					[this](UPackage* Package, const TCHAR* AssetName)
					{
						Package->ClearFlags(RF_Transient);
						UBlueprint* Created = FKismetEditorUtilities::CreateBlueprint(
							AActor::StaticClass(), Package, FName(AssetName), BPTYPE_MacroLibrary,
							UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
						Temp.Fixtures.Fixtures.Add(Created);
						return Created;
					}));
				Libraries[Index] = Temp.Assets.Last()->Asset;
				AddMacro(*Libraries[Index], TEXT("DiffShared"));
			}
			auto Build = [this](const TCHAR* Name, UBlueprint& Library)
			{
				UBlueprint* Blueprint = Make(Name);
				const FDiffMacro Macro = AddMacro(*Blueprint);
				UK2Node_MacroInstance* Instance = NewObject<UK2Node_MacroInstance>(Macro.Graph);
				Instance->SetMacroGraph(Library.MacroGraphs[0]);
				Macro.Graph->AddNode(Instance, /*bFromUI*/ false, /*bSelectNewNode*/ false);
				Instance->CreateNewGuid();
				Instance->PostPlacedNewNode();
				Instance->AllocateDefaultPins();
				Link(*Macro.Entry, TEXT("In"), *Instance, TEXT("In"));
				return Blueprint;
			};
			const FString Result = Diff(Build(TEXT("MacroLibraryOld"), *Libraries[0]), Build(TEXT("MacroLibraryNew"), *Libraries[1]));
			TestTrue(FString::Printf(TEXT("the macro differs (got: %s)"), *Result), Result.StartsWith(TEXT("macro DiffMacro\n")));
			TestTrue(TEXT("the new library is named"), Result.Contains(TEXT("GraphDslDiff_MacroLibrary1")));
		});

		It(TEXT("is empty for two Blueprints that each use their own same-named macro"), [this]()
		{
			auto Build = [this](const TCHAR* Name)
			{
				UBlueprint* Blueprint = Make(Name);
				const FDiffMacro Inner = AddMacro(*Blueprint, TEXT("DiffInner"));
				const FDiffMacro Outer = AddMacro(*Blueprint);
				UK2Node_MacroInstance* Instance = NewObject<UK2Node_MacroInstance>(Outer.Graph);
				Instance->SetMacroGraph(Inner.Graph);
				Outer.Graph->AddNode(Instance, /*bFromUI*/ false, /*bSelectNewNode*/ false);
				Instance->CreateNewGuid();
				Instance->PostPlacedNewNode();
				Instance->AllocateDefaultPins();
				Link(*Outer.Entry, TEXT("In"), *Instance, TEXT("In"));
				return Blueprint;
			};
			TestEqualSensitive(TEXT("diff"), Diff(Build(TEXT("MacroOwnOld")), Build(TEXT("MacroOwnNew"))), FString());
		});

		It(TEXT("shows a change inside a collapsed graph in a macro"), [this]()
		{
			auto Build = [this](const TCHAR* Name, const TCHAR* Text)
			{
				UBlueprint* Blueprint = Make(Name);
				const FDiffMacro Macro = AddMacro(*Blueprint);
				UK2Node_Composite* Collapsed = SpawnIn<UK2Node_Composite>(*Macro.Graph);
				check(Collapsed->BoundGraph);
				AddPrint(*Collapsed->BoundGraph, Text);
				return Blueprint;
			};
			const FString Result = Diff(Build(TEXT("MacroCollapsedOld"), TEXT("hello")), Build(TEXT("MacroCollapsedNew"), TEXT("goodbye")));
			TestTrue(FString::Printf(TEXT("the macro differs (got: %s)"), *Result), Result.StartsWith(TEXT("macro DiffMacro\n")));
			TestTrue(TEXT("the inner change is shown"), Result.Contains(TEXT("goodbye")));
		});

		It(TEXT("ends on a macro whose collapsed graphs contain each other"), [this]()
		{
			// Only a corrupt asset has a collapsed graph that contains its own composite.
			UBlueprint* Old = Make(TEXT("MacroCycleOld"));
			UBlueprint* New = Make(TEXT("MacroCycleNew"));
			const FDiffMacro Macro = AddMacro(*Old);
			UK2Node_Composite* Outer = SpawnIn<UK2Node_Composite>(*Macro.Graph);
			UEdGraph* OuterGraph = Outer->BoundGraph;
			if (!TestNotNull(TEXT("collapsed graph"), OuterGraph))
			{
				return;
			}
			UK2Node_Composite* Inner = SpawnIn<UK2Node_Composite>(*OuterGraph);
			UEdGraph* InnerGraph = Inner->BoundGraph;
			if (!TestNotNull(TEXT("nested collapsed graph"), InnerGraph))
			{
				return;
			}
			Inner->BoundGraph = OuterGraph;
			ON_SCOPE_EXIT
			{
				Inner->BoundGraph = InnerGraph;
			};
			const FString Result = Diff(Old, New);
			TestTrue(FString::Printf(TEXT("the macro differs (got: %s)"), *Result), Result.StartsWith(TEXT("macro DiffMacro\n")));
		});
	});

	Describe(TEXT("collapsed graphs"), [this]()
	{
		It(TEXT("shows a collapsed graph pin's changed type, container, reference flag or direction"), [this]()
		{
			auto Build = [this](const TCHAR* Name, EEdGraphPinDirection Direction, const FEdGraphPinType& Type)
			{
				UBlueprint* Blueprint = Make(Name);
				UEdGraph* EventGraph = FBlueprintEditorUtils::FindEventGraph(Blueprint);
				check(EventGraph);
				UK2Node_CustomEvent* Event = SpawnIn<UK2Node_CustomEvent>(*EventGraph);
				Event->CustomFunctionName = TEXT("DoThing");
				Event->ReconstructNode();
				UK2Node_Composite* Collapsed = SpawnIn<UK2Node_Composite>(*EventGraph);
				FBlueprintEditorUtils::RenameGraph(Collapsed->BoundGraph, TEXT("DiffCollapsed"));
				UK2Node_Tunnel* Entry = Collapsed->GetEntryNode();
				UK2Node_Tunnel* Exit = Collapsed->GetExitNode();
				Entry->CreateUserDefinedPin(TEXT("execute"), PinType(UEdGraphSchema_K2::PC_Exec), EGPD_Output);
				Exit->CreateUserDefinedPin(TEXT("then"), PinType(UEdGraphSchema_K2::PC_Exec), EGPD_Input);
				// An input of the collapsed node is an output of its entry tunnel, and an output an input of its exit.
				(Direction == EGPD_Input ? Entry : Exit)->CreateUserDefinedPin(TEXT("Points"), Type, UEdGraphPin::GetComplementaryDirection(Direction));
				Collapsed->ReconstructNode();
				Link(*Event, TEXT("then"), *Collapsed, TEXT("execute"));
				Link(*Entry, TEXT("execute"), *Exit, TEXT("then"));
				return Blueprint;
			};
			auto RefType = [](FEdGraphPinType Type) { Type.bIsReference = true; return Type; };
			auto ArrayType = [](FEdGraphPinType Type) { Type.ContainerType = EPinContainerType::Array; return Type; };
			struct FCase
			{
				const TCHAR* Name;
				EEdGraphPinDirection OldDirection;
				EEdGraphPinDirection NewDirection;
				FEdGraphPinType NewType;
			};
			const FCase Cases[] = {
				{ TEXT("InputType"), EGPD_Input, EGPD_Input, IntType() },
				{ TEXT("InputContainer"), EGPD_Input, EGPD_Input, ArrayType(StringType()) },
				{ TEXT("InputReference"), EGPD_Input, EGPD_Input, RefType(StringType()) },
				{ TEXT("Direction"), EGPD_Input, EGPD_Output, StringType() },
				{ TEXT("OutputType"), EGPD_Output, EGPD_Output, IntType() },
				{ TEXT("OutputContainer"), EGPD_Output, EGPD_Output, ArrayType(StringType()) },
				{ TEXT("OutputReference"), EGPD_Output, EGPD_Output, RefType(StringType()) },
			};
			for (const FCase& Case : Cases)
			{
				UBlueprint* Old = Build(*FString::Printf(TEXT("Collapsed%sOld"), Case.Name), Case.OldDirection, StringType());
				UBlueprint* New = Build(*FString::Printf(TEXT("Collapsed%sNew"), Case.Name), Case.NewDirection, Case.NewType);
				const FString Result = Diff(Old, New);
				TestTrue(FString::Printf(TEXT("%s: the collapsed graph differs (got: %s)"), Case.Name, *Result), Result.Contains(TEXT("DiffCollapsed")));
			}
		});

		It(TEXT("is empty for two matching collapsed graphs"), [this]()
		{
			auto Build = [this](const TCHAR* Name)
			{
				UBlueprint* Blueprint = Make(Name);
				UEdGraph* EventGraph = FBlueprintEditorUtils::FindEventGraph(Blueprint);
				check(EventGraph);
				UK2Node_Composite* Collapsed = SpawnIn<UK2Node_Composite>(*EventGraph);
				FBlueprintEditorUtils::RenameGraph(Collapsed->BoundGraph, TEXT("DiffCollapsed"));
				Collapsed->GetExitNode()->CreateUserDefinedPin(TEXT("Points"), IntType(), EGPD_Input);
				Collapsed->ReconstructNode();
				return Blueprint;
			};
			TestEqualSensitive(TEXT("diff"), Diff(Build(TEXT("CollapsedSameOld")), Build(TEXT("CollapsedSameNew"))), FString());
		});
	});

	It(TEXT("shows a graph or macro on one side only without a phantom blank line"), [this]()
	{
		UBlueprint* Old = Make(TEXT("OneSideOld"));
		UBlueprint* New = Make(TEXT("OneSideNew"));
		AddOwnFunction(*New, TEXT("DiffExtra"), TEXT("Test"));
		AddMacro(*New);
		const FString Result = Diff(Old, New);
		TestTrue(FString::Printf(TEXT("both are shown (got: %s)"), *Result), Result.Contains(TEXT("graph DiffExtra\n")) && Result.Contains(TEXT("macro DiffMacro\n")));
		TestFalse(TEXT("no blank line pairs with the added lines"), Result.Contains(TEXT("whitespace or case only")));
		TestFalse(TEXT("no line is removed"), Result.Contains(TEXT("- [")));
	});
}

} // namespace BlueprintDslDiffTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
