// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslTestFixture.h"
#include "BlueprintDslTestPermissionProvider.h"
#include "BlueprintDslToolset.h"

#include "Editor.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_Self.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UObject/Package.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslToolsetTestScope
{

using namespace BlueprintDslTest;

namespace
{
	const TCHAR* const EventDsl = TEXT("(event DoThing\n\t(KismetSystemLibrary.PrintString \"hello\"))\n");
	const TCHAR* const FullRebuild = TEXT("edit took the full-rebuild path");
	const TCHAR* const LayoutSkipped = TEXT("auto-layout skipped");

	// Named pure values with two consumers each, so the canonical text keeps their binds.
	const TCHAR* const CalcDsl = TEXT(
		"(event Calc\n"
		"\t(bind pa (self.K2_GetActorLocation))\n"
		"\t(bind pb (self.K2_GetActorLocation))\n"
		"\t(bind sum (+ pa pb))\n"
		"\t(self.K2_SetActorLocation (+ sum pb))\n"
		"\t(self.K2_SetActorLocation (+ sum pa)))\n");
	const TCHAR* const SwapDsl = TEXT(
		"(event Swap\n"
		"\t(bind pa (self.K2_GetActorLocation))\n"
		"\t(bind sum (+ pa pa))\n"
		"\t(self.K2_SetActorLocation sum)\n"
		"\t(self.K2_SetActorLocation sum))\n");
	const TCHAR* const BoxedDsl = TEXT(
		"(event Boxed\n"
		"\t; Setup phase\n"
		"\t(KismetSystemLibrary.PrintString \"setup\")\n"
		"\t; Apply\n"
		"\t(KismetSystemLibrary.PrintString \"done\"))\n");
	const TCHAR* const TwoEventsDsl = TEXT(
		"(event Stable\n"
		"\t(KismetSystemLibrary.PrintString \"left alone\"))\n"
		"\n"
		"(event Edited\n"
		"\t(KismetSystemLibrary.PrintString \"hello\"))\n");
	const TCHAR* const ToolsetFirstSecondDsl = TEXT(
		"(event First\n"
		"\t(KismetSystemLibrary.PrintString \"alpha\"))\n"
		"\n"
		"(event Second\n"
		"\t(KismetSystemLibrary.PrintString \"beta\"))\n");

	bool HasWarning(const TArray<FString>& Warnings, const TCHAR* Piece, const TCHAR* AndPiece = nullptr)
	{
		return Warnings.ContainsByPredicate([Piece, AndPiece](const FString& Warning)
		{
			return Warning.Contains(Piece) && (!AndPiece || Warning.Contains(AndPiece));
		});
	}

	// The trimmed canonical line containing Needle; binds occupy one line at any depth.
	FString LineWith(const FString& Text, const TCHAR* Needle)
	{
		TArray<FString> Lines;
		Text.ParseIntoArrayLines(Lines);
		const FString* Found = Lines.FindByPredicate([Needle](const FString& Line) { return Line.Contains(Needle); });
		return Found ? Found->TrimStartAndEnd() : FString();
	}

	// Bare tokens of a canonical line: "(bind _x (+ _a _b)))" -> bind, _x, +, _a, _b.
	TArray<FString> Tokens(const FString& Line)
	{
		TArray<FString> Out;
		Line.Replace(TEXT("("), TEXT(" ")).Replace(TEXT(")"), TEXT(" ")).ParseIntoArrayWS(Out);
		return Out;
	}

	// A bind's text without the parentheses that close enclosing forms on its line.
	FString BindText(const FString& Line)
	{
		int32 Depth = 0;
		for (int32 Index = 0; Index < Line.Len(); ++Index)
		{
			Depth += Line[Index] == TEXT('(') ? 1 : Line[Index] == TEXT(')') ? -1 : 0;
			if (Depth == 0)
			{
				return Line.Left(Index + 1);
			}
		}
		return Line;
	}
}

// Tool boundary coverage: sessions, revisions, model-facing errors, reference tools, and edits.
BEGIN_DEFINE_SPEC(FBlueprintDslToolsetSpec, "GraphDsl.Blueprint.Toolset", BlueprintDslTest::SpecFlags)
	FTempBlueprints Temp;
	TUniquePtr<UE::ToolsetRegistry::FToolCallExceptionHandler> Errors;

	UBlueprint* Make(const TCHAR* Name) { return Temp.Make(TEXT("GraphDslToolset"), Name); }

	FGraphDslReadResult Read(UBlueprint* Blueprint, const FString& Scope = FString(), bool bPositions = false)
	{
		FGraphDslReadResult Result;
		Errors->CaptureErrorsIn([&]() { Result = UBlueprintDslToolset::Read(Blueprint->GetPathName(), Scope, bPositions); });
		return Result;
	}

	// Omitted payloads mean the submitted text is canonical, so the caller's copy stands in.
	FGraphDslWriteResult Write(UBlueprint* Blueprint, const FString& Dsl, const FString& Scope = FString())
	{
		FGraphDslWriteResult Result;
		Errors->CaptureErrorsIn([&]() { Result = UBlueprintDslToolset::Write(Blueprint->GetPathName(), Dsl, Scope); });
		if (Result.bDslOmitted)
		{
			Result.Dsl = Dsl;
		}
		TestFalse(TEXT("the layout pass ran"), HasWarning(Result.Warnings, LayoutSkipped));
		return Result;
	}

	FGraphDslWriteResult Edit(UBlueprint* Blueprint, const FString& Old, const FString& New, const FString& Revision, const FString& Scope = FString())
	{
		FGraphDslTextReplacement Replacement;
		Replacement.OldString = Old;
		Replacement.NewString = New;
		FGraphDslWriteResult Result;
		Errors->CaptureErrorsIn([&]() { Result = UBlueprintDslToolset::Edit(Blueprint->GetPathName(), { Replacement }, Revision, Scope); });
		if (Result.bDslOmitted && Errors->GetException().IsEmpty())
		{
			Result.Dsl = Read(Blueprint, Scope).Dsl;
		}
		TestFalse(TEXT("the layout pass ran"), HasWarning(Result.Warnings, LayoutSkipped));
		return Result;
	}

	/** Runs a call the toolset must refuse. Kind is the error's leading label, which the script
	 *  exception also logs; Piece must appear in the message the model would see. */
	void Refuses(const TCHAR* Kind, const TCHAR* Piece, TFunctionRef<void()> Call)
	{
		AddExpectedErrorPlain(Kind);
		Call();
		const FString Message = Errors->GetException();
		TestTrue(FString::Printf(TEXT("refusal mentions '%s' (got: %s)"), Piece, *Message), Message.Contains(Piece));
		Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
	}

	// An incremental edit on A must match a full write of the edited document on twin B.
	FGraphDslWriteResult EditAndCompare(UBlueprint* A, UBlueprint* B, const FString& Base, const FString& Old, const FString& New,
		TFunctionRef<void()> BeforeEdit = []() {})
	{
		const FGraphDslWriteResult WriteA = Write(A, Base);
		const FGraphDslWriteResult WriteB = Write(B, Base);
		TestEqualSensitive(TEXT("twins agree"), WriteA.Dsl, WriteB.Dsl);
		int32 Count = 0;
		for (int32 At = WriteA.Dsl.Find(Old); At != INDEX_NONE; At = WriteA.Dsl.Find(Old, ESearchCase::CaseSensitive, ESearchDir::FromStart, At + 1))
		{
			++Count;
		}
		TestEqual(FString::Printf(TEXT("the edit anchor is unique in:\n%s"), *WriteA.Dsl), Count, 1);
		BeforeEdit();
		const FGraphDslWriteResult Edited = Edit(A, Old, New, WriteA.Revision);
		// Without a session, B's write is the whole-document rebuild the edit must match.
		UE::GraphDsl::FGraphDslService::Get().GetSessionManager().InvalidateAsset(B->GetPathName());
		const FGraphDslWriteResult WriteB2 = Write(B, WriteA.Dsl.Replace(*Old, *New));
		TestEqualSensitive(TEXT("the edit matches the full write"), Edited.Dsl, WriteB2.Dsl);
		return Edited;
	}
END_DEFINE_SPEC(FBlueprintDslToolsetSpec)

void FBlueprintDslToolsetSpec::Define()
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

	Describe(TEXT("Sessions"), [this]()
	{
		It(TEXT("reads a fresh Blueprint with a revision"), [this]()
		{
			TestFalse(TEXT("revision"), Read(Make(TEXT("Fresh"))).Revision.IsEmpty());
		});

		// Position-aware reads add :!pos to exact binds; the shared pure value keeps its bind.
		It(TEXT("carries :!pos only when positions are requested"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("Pos"));
			const FGraphDslWriteResult Written = Write(Blueprint, TEXT(
				"(event Positioned\n"
				"\t(bind _returnvalue (KismetMathLibrary.MakeVector 1.0 2.0 3.0))\n"
				"\t(KismetSystemLibrary.PrintString _returnvalue)\n"
				"\t(KismetSystemLibrary.PrintString _returnvalue))\n"));
			TestFalse(TEXT("write text"), Written.Dsl.Contains(TEXT(":!pos")));
			TestFalse(TEXT("plain read"), Read(Blueprint).Dsl.Contains(TEXT(":!pos")));
			TestTrue(TEXT("positioned read"), Read(Blueprint, FString(), true).Dsl.Contains(TEXT(":!pos [")));
		});

		It(TEXT("never leaks ids"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("Ids"));
			TestFalse(TEXT("write"), Write(Blueprint, CalcDsl).Dsl.Contains(TEXT(":!id")));
			TestFalse(TEXT("read"), Read(Blueprint).Dsl.Contains(TEXT(":!id")));
		});

		It(TEXT("applies an edit through the entry re-lower"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("Edit"));
			Write(Blueprint, EventDsl);
			const FGraphDslWriteResult Edited = Edit(Blueprint, TEXT("\"hello\""), TEXT("\"goodbye\""), Read(Blueprint).Revision);
			TestTrue(TEXT("new text"), Edited.Dsl.Contains(TEXT("\"goodbye\"")));
			TestFalse(TEXT("old text"), Edited.Dsl.Contains(TEXT("\"hello\"")));
			TestEqualSensitive(TEXT("read matches"), Read(Blueprint).Dsl, Edited.Dsl);
		});

		It(TEXT("refuses a stale revision"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("Stale"));
			Write(Blueprint, EventDsl);
			Read(Blueprint);
			Refuses(TEXT("Stale revision:"), TEXT("read it again"), [&]()
			{
				Edit(Blueprint, TEXT("\"hello\""), TEXT("\"nope\""), TEXT("bogus-revision"));
			});
		});

		// A mid-build failure rolls back and surfaces as one public error.
		It(TEXT("rolls a failed write back"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("Rollback"));
			const FGraphDslWriteResult Baseline = Write(Blueprint, EventDsl);
			Refuses(TEXT("Apply failed:"), TEXT("\"NoSuch|NodeType\" is not a reference"), [&]()
			{
				Write(Blueprint, TEXT("(event DoThing\n\t(KismetSystemLibrary.PrintString \"changed\")\n\t(NoSuch|NodeType \"boom\"))\n"));
			});
			TestEqualSensitive(TEXT("unchanged"), Read(Blueprint).Dsl, Baseline.Dsl);
		});

		It(TEXT("undoing an edit that disables an existing entry enables it again"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("UndoState"));
			Write(Blueprint, TEXT("(event UndoState\n\t(KismetSystemLibrary.PrintString \"a\"))\n"));
			const FGraphDslReadResult Before = Read(Blueprint);
			FString Head;
			if (!TestTrue(TEXT("the read has a head line"), Before.Dsl.Split(TEXT("\n"), &Head, nullptr)))
			{
				return;
			}
			Edit(Blueprint, Head, Head + TEXT(" :!enabledstate Disabled"), Before.Revision);
			const auto FindEvent = [Blueprint]() -> UK2Node_CustomEvent*
			{
				TArray<UK2Node_CustomEvent*> Events;
				FBlueprintEditorUtils::GetAllNodesOfClass(Blueprint, Events);
				UK2Node_CustomEvent* const* Found = Events.FindByPredicate([](const UK2Node_CustomEvent* Event) { return Event->CustomFunctionName == FName(TEXT("UndoState")); });
				return Found ? *Found : nullptr;
			};
			const UK2Node_CustomEvent* Edited = FindEvent();
			if (!TestTrue(TEXT("the edit disabled the entry"), Edited && Edited->GetDesiredEnabledState() == ENodeEnabledState::Disabled)
				|| !TestNotNull(TEXT("the editor"), GEditor))
			{
				return;
			}
			check(GEditor);
			GEditor->UndoTransaction();
			const UK2Node_CustomEvent* Undone = FindEvent();
			TestTrue(TEXT("the entry is enabled again"), Undone && Undone->GetDesiredEnabledState() == ENodeEnabledState::Enabled);
		});

		// The pin probe creates and removes a template node without staling the session.
		It(TEXT("keeps a session editable across a schema query"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("Probe"));
			Write(Blueprint, TEXT("(event Probe\n\t(KismetSystemLibrary.PrintString \"a\"))\n"));
			const FString Revision = Read(Blueprint).Revision;
			UBlueprintDslToolset::Schema(Blueprint->GetPathName(), TEXT("KismetSystemLibrary.PrintString"));
			TestTrue(TEXT("edited"), Edit(Blueprint, TEXT("\"a\""), TEXT("\"b\""), Revision).Dsl.Contains(TEXT("\"b\"")));
		});
	});

	// A write compiles inside its transaction, and undoing a compile must not take the class's placed actors with it.
	Describe(TEXT("Placed actors"), [this]()
	{
		const auto PlacedCount = [](const UBlueprint* Blueprint)
		{
			const UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
			int32 Count = 0;
			for (const AActor* Actor : World && World->PersistentLevel ? World->PersistentLevel->Actors : TArray<TObjectPtr<AActor>>())
			{
				Count += IsValid(Actor) && Actor->IsA(Blueprint->GeneratedClass) ? 1 : 0;
			}
			return Count;
		};
		const auto Place = [](const UBlueprint* Blueprint, int32 Count)
		{
			UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
			for (int32 Index = 0; World && Index < Count; ++Index)
			{
				World->SpawnActor<AActor>(Blueprint->GeneratedClass);
			}
		};
		const auto RemovePlaced = [](const UBlueprint* Blueprint)
		{
			UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
			for (AActor* Actor : World && World->PersistentLevel ? TArray<TObjectPtr<AActor>>(World->PersistentLevel->Actors) : TArray<TObjectPtr<AActor>>())
			{
				if (IsValid(Actor) && Actor->IsA(Blueprint->GeneratedClass))
				{
					World->DestroyActor(Actor);
				}
			}
		};

		It(TEXT("a refused write keeps the Blueprint's placed actors"), [this, PlacedCount, Place, RemovePlaced]()
		{
			UBlueprint* Blueprint = Make(TEXT("PlacedRefused"));
			Write(Blueprint, TEXT("(event PlacedRefused\n\t(KismetSystemLibrary.PrintString \"a\"))\n"));
			Place(Blueprint, 3);
			if (!TestEqual(TEXT("three placed"), PlacedCount(Blueprint), 3))
			{
				return;
			}
			Refuses(TEXT("Bad arguments:"), TEXT("_a"), [&]()
			{
				Write(Blueprint, TEXT("(event PlacedRefused\n\t(bind _a 1.0)\n\t(bind _a 2.0))\n"));
			});
			TestEqual(TEXT("still three placed"), PlacedCount(Blueprint), 3);
			RemovePlaced(Blueprint);
		});

		It(TEXT("a write that fails to apply keeps the Blueprint's placed actors"), [this, PlacedCount, Place, RemovePlaced]()
		{
			UBlueprint* Blueprint = Make(TEXT("PlacedApply"));
			Write(Blueprint, TEXT("(event PlacedApply\n\t(KismetSystemLibrary.PrintString \"a\"))\n"));
			Place(Blueprint, 3);
			Refuses(TEXT("Apply failed:"), TEXT("is not a reference"), [&]()
			{
				Write(Blueprint, TEXT("(event PlacedApply\n\t(NoSuch|NodeType))\n"));
			});
			TestEqual(TEXT("still three placed"), PlacedCount(Blueprint), 3);
			RemovePlaced(Blueprint);
		});

		It(TEXT("undoing a write keeps the Blueprint's placed actors"), [this, PlacedCount, Place, RemovePlaced]()
		{
			UBlueprint* Blueprint = Make(TEXT("PlacedUndo"));
			Write(Blueprint, TEXT("(event PlacedUndo\n\t(KismetSystemLibrary.PrintString \"a\"))\n"));
			Place(Blueprint, 3);
			Write(Blueprint, TEXT("(event PlacedUndo\n\t(KismetSystemLibrary.PrintString \"b\"))\n"));
			if (!TestEqual(TEXT("three placed after the write"), PlacedCount(Blueprint), 3) || !TestNotNull(TEXT("the editor"), GEditor))
			{
				return;
			}
			check(GEditor);
			GEditor->UndoTransaction();
			TestEqual(TEXT("still three placed after undo"), PlacedCount(Blueprint), 3);
			RemovePlaced(Blueprint);
		});
	});

	Describe(TEXT("Read"), [this]()
	{
		It(TEXT("reads without dirtying the Blueprint"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("ReadClean"));
			Write(Blueprint, TEXT(
				"(event ReadClean\n"
				"\t(setmembers `Margin` :`StructRef` (make `Margin` 1.0) :`Top` 2.0))\n"));
			FKismetEditorUtilities::CompileBlueprint(Blueprint);
			Blueprint->GetOutermost()->SetDirtyFlag(false);
			if (!TestEqual(TEXT("compiled before the read"), Blueprint->Status, BS_UpToDate)
				|| !TestFalse(TEXT("clean before the read"), Blueprint->GetOutermost()->IsDirty()))
			{
				return;
			}
			TestFalse(TEXT("the read produced text"), Read(Blueprint).Dsl.IsEmpty());
			TestEqual(TEXT("status after the read"), Blueprint->Status, BS_UpToDate);
			TestFalse(TEXT("package clean after the read"), Blueprint->GetOutermost()->IsDirty());
		});
	});

	Describe(TEXT("Reference"), [this]()
	{
		It(TEXT("returns the common grammar followed by the Blueprint dialect"), [this]()
		{
			const FString Docs = UBlueprintDslToolset::Docs();
			TestTrue(TEXT("common grammar"), Docs.Contains(TEXT("# Graph DSL: common grammar")));
			TestTrue(TEXT("dialect"), Docs.Contains(TEXT("BLUEPRINT DIALECT")) && Docs.Contains(TEXT("(mod a b)")) && Docs.Contains(TEXT("MULTI-EXEC")));
			TestTrue(TEXT("order"), Docs.Find(TEXT("common grammar")) < Docs.Find(TEXT("BLUEPRINT DIALECT")));
		});

		It(TEXT("renders a node type's pins as a schema form"), [this]()
		{
			const FString Schema = UBlueprintDslToolset::Schema(Make(TEXT("Schema"))->GetPathName(), TEXT("KismetSystemLibrary.PrintString"));
			TestTrue(FString::Printf(TEXT("head (got: %s)"), *Schema), Schema.StartsWith(TEXT("(node `KismetSystemLibrary.PrintString`\n")));
			TestTrue(TEXT("sections"), Schema.Contains(TEXT("(in ")) && Schema.Contains(TEXT("(out ")) && Schema.Contains(TEXT("(`InString`")));
		});

		It(TEXT("refuses a schema query for an unknown type"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("Schema"));
			Refuses(TEXT("Bad arguments:"), TEXT("No|SuchNodeType"), [&]()
			{
				Errors->CaptureErrorsIn([&]() { UBlueprintDslToolset::Schema(Blueprint->GetPathName(), TEXT("No|SuchNodeType")); });
			});
		});
	});

	/** Each incremental edit must match a full write of the edited document byte for byte. Node
	 *  paths and the full-rebuild warning identify which mutation path ran. */
	Describe(TEXT("Edits"), [this]()
	{
		// Swapping one positional reference on the '+' bind reconnects; the node object survives.
		It(TEXT("reconnects a positional operand without rebuilding"), [this]()
		{
			UBlueprint* A = Make(TEXT("A"));
			UBlueprint* B = Make(TEXT("B"));
			const FString Line = BindText(LineWith(Write(A, CalcDsl).Dsl, TEXT("(+ ")));
			const TArray<FString> Parts = Tokens(Line); // bind, name, +, first, second
			if (!TestEqual(TEXT("sum bind shape"), Parts.Num(), 5))
			{
				return;
			}
			const FString New = Line.Replace(*(TEXT(" ") + Parts[4] + TEXT(")")), *(TEXT(" ") + Parts[3] + TEXT(")")));
			TestNotEqual(TEXT("edit changes text"), New, Line);
			TArray<FString> Before;
			const FGraphDslWriteResult Edited = EditAndCompare(A, B, CalcDsl, Line, New, [&]() { Before = NodePaths(*A); });
			TestFalse(TEXT("no escalation"), HasWarning(Edited.Warnings, FullRebuild));
			TestEqual(TEXT("nodes survive"), NodePaths(*A), Before);
		});

		It(TEXT("applies :!pos to the bind's node without rebuilding"), [this]()
		{
			UBlueprint* A = Make(TEXT("A"));
			UBlueprint* B = Make(TEXT("B"));
			const FString Line = BindText(LineWith(Write(A, CalcDsl).Dsl, TEXT("(+ ")));
			const FString New = Line.LeftChop(2) + TEXT(" :!pos [1200 340]))");
			TArray<FString> Before;
			const FGraphDslWriteResult Edited = EditAndCompare(A, B, CalcDsl, Line, New, [&]() { Before = NodePaths(*A); });
			TestFalse(TEXT("no escalation"), HasWarning(Edited.Warnings, FullRebuild));
			TestEqual(TEXT("nodes survive"), NodePaths(*A), Before);
			TestEqual(TEXT("one node moved"), Nodes(*A).FilterByPredicate([this](UEdGraphNode* Node) { return PosOf(Node) == FIntPoint(1200, 340); }).Num(), 1);
		});

		// A trailing ';' on a pure bind sets the note in place; both paths omit it from the text.
		It(TEXT("adds a note without rebuilding and omits it from both texts"), [this]()
		{
			UBlueprint* A = Make(TEXT("A"));
			UBlueprint* B = Make(TEXT("B"));
			const FString Line = BindText(LineWith(Write(A, CalcDsl).Dsl, TEXT("(+ ")));
			TArray<FString> Before;
			const FGraphDslWriteResult Edited = EditAndCompare(A, B, CalcDsl, Line, Line + TEXT(" ; check me"), [&]() { Before = NodePaths(*A); });
			TestFalse(TEXT("no escalation"), HasWarning(Edited.Warnings, FullRebuild));
			TestEqual(TEXT("nodes survive"), NodePaths(*A), Before);
			TestEqual(TEXT("note set"), NotesReading(*A, TEXT("check me")), 1);
		});

		/** Replacing pa's node type and re-pointing sum's operands plans CreateNode, DeleteNode, and
		 *  rewires. The new node has no wired inputs, so it takes a fresh band below everything
		 *  (max Y + 400) at column 0, stepped down whole rows past any occupied spot. */
		It(TEXT("deletes, creates, and rewires without rebuilding"), [this]()
		{
			UBlueprint* A = Make(TEXT("A"));
			UBlueprint* B = Make(TEXT("B"));
			const FString Canonical = Write(A, SwapDsl).Dsl;
			const FString PaLine = BindText(LineWith(Canonical, TEXT("(`self.K2_GetActorLocation`")));
			const FString SumLine = BindText(LineWith(Canonical, TEXT("(+ ")));
			const TArray<FString> PaTokens = Tokens(PaLine);
			if (!TestTrue(TEXT("the getter bind is found and named"), PaTokens.Num() > 1))
			{
				return;
			}
			const FString PaName = PaTokens[1];
			const FString NewPa = FString::Printf(TEXT("(bind mv%s"), *PaLine.Mid(6 + PaName.Len())).Replace(TEXT("self.K2_GetActorLocation"), TEXT("KismetMathLibrary.MakeVector"));
			const FString NewSum = SumLine.Replace(*(TEXT(" ") + PaName + TEXT(" ")), TEXT(" mv ")).Replace(*(TEXT(" ") + PaName + TEXT(")")), TEXT(" mv)"));
			const int32 Start = Canonical.Find(PaLine);
			const int32 End = Canonical.Find(SumLine) + SumLine.Len();
			const FString Old = Canonical.Mid(Start, End - Start);
			const FString New = Old.Replace(*SumLine, *NewSum).Replace(*PaLine, *NewPa);
			TArray<FString> Before;
			const FGraphDslWriteResult Edited = EditAndCompare(A, B, SwapDsl, Old, New, [&]() { Before = NodePaths(*A); });
			TestFalse(TEXT("no escalation"), HasWarning(Edited.Warnings, FullRebuild));
			const TArray<FString> After = NodePaths(*A);
			const TArray<FString> Deleted = Before.FilterByPredicate([&After](const FString& Path) { return !After.Contains(Path); });
			const TArray<FString> Created = After.FilterByPredicate([&Before](const FString& Path) { return !Before.Contains(Path); });
			TestEqual(TEXT("one deletion"), Deleted.Num(), 1);
			if (!TestEqual(TEXT("one creation"), Created.Num(), 1))
			{
				return;
			}
			TArray<FIntPoint> Others;
			UEdGraphNode* NewNode = nullptr;
			for (UEdGraphNode* Node : Nodes(*A))
			{
				if (Node->GetPathName() == Created[0])
				{
					NewNode = Node;
				}
				else
				{
					Others.Add(PosOf(Node));
				}
			}
			// The new value has only literal inputs, so it goes one column left and one row below the node it feeds.
			const UEdGraphNode* Fed = nullptr;
			for (const UEdGraphPin* Pin : NewNode ? NewNode->Pins : TArray<UEdGraphPin*>())
			{
				if (!Fed && Pin->Direction == EGPD_Output && !Pin->LinkedTo.IsEmpty())
				{
					Fed = Pin->LinkedTo[0]->GetOwningNode();
				}
			}
			if (!TestNotNull(TEXT("the new node feeds a node"), Fed))
			{
				return;
			}
			const FIntPoint Consumer = PosOf(Fed);
			const int32 ExpectedX = Consumer.X - 350;
			int32 ExpectedY = Consumer.Y + 250;
			for (bool bStepped = true; bStepped;)
			{
				bStepped = Others.ContainsByPredicate([ExpectedX, ExpectedY](const FIntPoint& Other)
				{
					return FMath::Abs(Other.X - ExpectedX) < 175 && FMath::Abs(Other.Y - ExpectedY) < 250;
				});
				ExpectedY += bStepped ? 250 : 0;
			}
			TestEqual(TEXT("placed by the incremental rule"), NewNode ? PosOf(NewNode) : FIntPoint::NoneValue, FIntPoint(ExpectedX, ExpectedY));
		});

		// Comment-header edits redraw boxes around existing nodes; statement paths survive.
		It(TEXT("redraws a box for a header edit without rebuilding"), [this]()
		{
			UBlueprint* A = Make(TEXT("A"));
			UBlueprint* B = Make(TEXT("B"));
			TArray<FString> Before;
			const FGraphDslWriteResult Edited = EditAndCompare(A, B, BoxedDsl, TEXT("; Setup phase"), TEXT("; Prep phase"), [&]() { Before = NodePaths(*A); });
			TestFalse(TEXT("reconciled"), HasWarning(Edited.Warnings, FullRebuild));
			TestTrue(TEXT("new label"), Edited.Dsl.Contains(TEXT("; Prep phase")));
			TestEqual(TEXT("statements survive"), NodePaths(*A), Before);
			TArray<FString> Labels;
			for (const UEdGraphNode_Comment* Box : Boxes(*A))
			{
				Labels.Add(Box->NodeComment);
			}
			Labels.Sort();
			TestEqual(TEXT("live labels"), FString::Join(Labels, TEXT(", ")), TEXT("Apply, Prep phase"));
		});

		It(TEXT("applies a header retag's color and font without rebuilding"), [this]()
		{
			UBlueprint* A = Make(TEXT("A"));
			UBlueprint* B = Make(TEXT("B"));
			TArray<FString> Before;
			const FGraphDslWriteResult Edited = EditAndCompare(A, B, BoxedDsl, TEXT("; Apply"), TEXT(";[0.2 0.5 1 1 48] Apply"), [&]() { Before = NodePaths(*A); });
			TestFalse(TEXT("reconciled"), HasWarning(Edited.Warnings, FullRebuild));
			TestEqual(TEXT("statements survive"), NodePaths(*A), Before);
			const TArray<UEdGraphNode_Comment*> Tagged = Boxes(*A).FilterByPredicate([](const UEdGraphNode_Comment* Box) { return Box->NodeComment == TEXT("Apply"); });
			if (TestEqual(TEXT("one tagged box"), Tagged.Num(), 1))
			{
				TestEqual(TEXT("font"), Tagged[0]->FontSize, 48);
				TestTrue(TEXT("color"), Tagged[0]->CommentColor.Equals(FLinearColor(0.2f, 0.5f, 1.0f, 1.0f), 0.001f));
			}
		});

		// Reconciliation handles top-level runs only; a nested box rebuilds and must still match.
		It(TEXT("rebuilds for a nested box header edit"), [this]()
		{
			UBlueprint* A = Make(TEXT("A"));
			UBlueprint* B = Make(TEXT("B"));
			const FGraphDslWriteResult Edited = EditAndCompare(A, B, TEXT("(event Deep\n\t(if true\n\t\t; boxed\n\t\t(KismetSystemLibrary.PrintString \"inside\")))\n"), TEXT("; boxed"), TEXT("; crated"));
			TestTrue(TEXT("rebuild path"), HasWarning(Edited.Warnings, FullRebuild));
			TestTrue(TEXT("new label"), Edited.Dsl.Contains(TEXT("; crated")));
		});

		It(TEXT("rebuilds only the edited entry for a statement change"), [this]()
		{
			UBlueprint* A = Make(TEXT("A"));
			UBlueprint* B = Make(TEXT("B"));
			FString StablePath;
			const FGraphDslWriteResult Edited = EditAndCompare(A, B, TwoEventsDsl, TEXT("\"hello\""), TEXT("\"goodbye\""), [&]()
			{
				StablePath = GetPathNameSafe(PrintOf(*A, TEXT("left alone")));
			});
			TestFalse(TEXT("per-entry path"), HasWarning(Edited.Warnings, FullRebuild));
			TestEqual(TEXT("untouched entry keeps its node"), GetPathNameSafe(PrintOf(*A, TEXT("left alone"))), StablePath);
			TestNotNull(TEXT("edited statement"), PrintOf(*A, TEXT("goodbye")));
		});

		// The Blueprint domain matches statements, so a new entry rebuilds only itself.
		It(TEXT("rebuilds only a new entry and keeps the others' nodes"), [this]()
		{
			UBlueprint* A = Make(TEXT("A"));
			const FGraphDslWriteResult Written = Write(A, TwoEventsDsl);
			UEdGraphNode* Stable = PrintOf(*A, TEXT("left alone"));
			UEdGraphNode* Edited = PrintOf(*A, TEXT("hello"));
			const FGraphDslWriteResult Result = Edit(A, TEXT("(event `Stable`"),
				TEXT("(event Added\n\t(KismetSystemLibrary.PrintString \"new\"))\n\n(event `Stable`"), Written.Revision);
			TestFalse(TEXT("no whole-document path"), HasWarning(Result.Warnings, FullRebuild));
			TestNotNull(TEXT("added"), PrintOf(*A, TEXT("new")));
			TestTrue(TEXT("the other entries keep their nodes"), Stable && PrintOf(*A, TEXT("left alone")) == Stable && Edited && PrintOf(*A, TEXT("hello")) == Edited);
		});

		// A :default edit has no granular op, so it rebuilds the entry, which sets a default the function declares itself.
		It(TEXT("applies a parameter default edit through a rebuild"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("Fn"));
			AddOwnFunction(*Blueprint, TEXT("DoubleIt"), TEXT("Test"), { { TEXT("Value"), IntType() } }, { { TEXT("ReturnValue"), IntType() } });
			const FGraphDslWriteResult Written = Write(Blueprint, TEXT("(fn DoubleIt (params (Value))\n\t(return (* Value 2)))\n"), TEXT("DoubleIt"));
			const FString Decl = TEXT("(Value :type Integer");
			TestTrue(TEXT("declaration present"), Written.Dsl.Contains(Decl));
			const FGraphDslWriteResult Edited = Edit(Blueprint, Decl, Decl + TEXT(" :default 7"), Written.Revision, TEXT("DoubleIt"));
			TestTrue(TEXT("rebuild warned"), HasWarning(Edited.Warnings, FullRebuild));
			TestFalse(TEXT("no default warning"), HasWarning(Edited.Warnings, TEXT("declares :default 7")));
			TestTrue(FString::Printf(TEXT("default applied (got: %s)"), *Edited.Dsl), Edited.Dsl.Contains(Decl + TEXT(" :default 7)")));
		});

		// Names resolve in text order, so a bind moved below its consumer rebuilds, fails, and rolls back.
		It(TEXT("fails a bind moved below its consumer like a full write"), [this]()
		{
			UBlueprint* A = Make(TEXT("A"));
			const FGraphDslWriteResult Written = Write(A, SwapDsl);
			const FString SumLine = BindText(LineWith(Written.Dsl, TEXT("(+ ")));
			const FString Consumer = LineWith(Written.Dsl, TEXT("SetActorLocation"));
			const int32 Start = Written.Dsl.Find(SumLine);
			const int32 End = Written.Dsl.Find(Consumer, ESearchCase::CaseSensitive, ESearchDir::FromStart, Start) + Consumer.Len();
			const FString Old = Written.Dsl.Mid(Start, End - Start);
			Refuses(TEXT("Bad arguments:"), TEXT("Undefined variable"), [&]()
			{
				Edit(A, Old, Consumer + TEXT("\n") + SumLine, Written.Revision);
			});
			TestEqualSensitive(TEXT("rolled back"), Read(A).Dsl, Written.Dsl);
		});

		// A rebuilt entry lays out from its previous position; siblings and entry order stay put.
		It(TEXT("keeps sibling geometry across an entry rebuild"), [this]()
		{
			UBlueprint* A = Make(TEXT("A"));
			const FGraphDslWriteResult Written = Write(A, ToolsetFirstSecondDsl);
			const FIntPoint FirstBefore = PosOf(EventOf(*A, TEXT("First")));
			const FIntPoint SecondBefore = PosOf(EventOf(*A, TEXT("Second")));
			const FIntPoint AlphaBefore = PosOf(PrintOf(*A, TEXT("alpha")));
			const FGraphDslWriteResult Edited = Edit(A, TEXT("\"beta\""), TEXT("\"gamma\""), Written.Revision);
			TestFalse(TEXT("per-entry path"), HasWarning(Edited.Warnings, FullRebuild));
			TestEqual(TEXT("sibling entry"), PosOf(EventOf(*A, TEXT("First"))), FirstBefore);
			TestEqual(TEXT("sibling statement"), PosOf(PrintOf(*A, TEXT("alpha"))), AlphaBefore);
			TestEqual(TEXT("rebuilt entry anchor"), PosOf(EventOf(*A, TEXT("Second"))), SecondBefore);
			const FString After = Read(A).Dsl;
			TestTrue(TEXT("entry order"), After.Find(TEXT("First")) < After.Find(TEXT("Second")));
		});

		// Nodes no entry reaches are invisible to the document, so a scoped write or edit over their neighbours must not drop them.
		It(TEXT("leaves a disconnected exec island alone"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("Island"));
			Write(Blueprint, TEXT(
				"(event Keep\n"
				"\t(KismetSystemLibrary.PrintString \"keep\"))\n"
				"\n"
				"(event Gone\n"
				"\t(KismetSystemLibrary.PrintString \"island\"))\n"));
			UEdGraphNode* Orphaned = EventOf(*Blueprint, TEXT("Gone"));
			if (!TestNotNull(TEXT("the event to orphan"), Orphaned))
			{
				return;
			}
			check(Orphaned);
			Orphaned->BreakAllNodeLinks();
			Orphaned->GetGraph()->RemoveNode(Orphaned);
			UEdGraphNode* Island = PrintOf(*Blueprint, TEXT("island"));
			if (!TestNotNull(TEXT("the island statement"), Island))
			{
				return;
			}
			const FString Scope = EntryScope(TEXT("Keep"));
			const FGraphDslReadResult Scoped = Read(Blueprint, Scope);
			const FGraphDslWriteResult Rewritten = Write(Blueprint, Scoped.Dsl.Replace(TEXT("\"keep\""), TEXT("\"kept\"")), Scope);
			TestTrue(TEXT("the scoped write applied"), Rewritten.Dsl.Contains(TEXT("\"kept\"")));
			TestTrue(TEXT("the island survives the scoped write"), Nodes(*Blueprint).Contains(Island));
			const FGraphDslWriteResult Edited = Edit(Blueprint, TEXT("\"kept\""), TEXT("\"again\""), Read(Blueprint, Scope).Revision, Scope);
			TestTrue(TEXT("the edit applied"), Edited.Dsl.Contains(TEXT("\"again\"")));
			TestTrue(TEXT("the island survives the edit"), Nodes(*Blueprint).Contains(Island));
		});

		/** A write rebuilds the entry's statement nodes; an edit applies only the changed lines, so
		 *  it is the path that must leave every node it does not touch, and the self node a member
		 *  call reaches its target through, exactly as it was. */
		It(TEXT("edits a member call on self without creating or deleting a node"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("EditSelf"));
			const FString Scope = EntryScope(TEXT("EditSelf"));
			Write(Blueprint, TEXT(
				"(event EditSelf\n"
				"\t(Actor.SetActorHiddenInGame self true))\n"), Scope);
			const TArray<FString> Before = NodePaths(*Blueprint);
			const FGraphDslWriteResult Unchanged = Edit(Blueprint, TEXT("self true"), TEXT("self true"), Read(Blueprint, Scope).Revision, Scope);
			TestEqual(TEXT("the node set after an edit that changes nothing"), NodePaths(*Blueprint), Before);
			const FGraphDslWriteResult Changed = Edit(Blueprint, TEXT("self true"), TEXT("self false"), Unchanged.Revision, Scope);
			TestTrue(TEXT("the literal changed"), Changed.Dsl.Contains(TEXT("self false")));
			TestEqual(TEXT("the node count after an edit that changes a literal"), Nodes(*Blueprint).Num(), Before.Num());
			TestEqual(TEXT("one self node serves the call"), Nodes(*Blueprint).FilterByPredicate([](const UEdGraphNode* Node) { return Node->IsA<UK2Node_Self>(); }).Num(), 1);
		});

		// Control forms carry no node comment in the document, so an edit that changes nothing must not clear one.
		It(TEXT("keeps a hand-set Branch comment through an edit that changes nothing"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("EditBranch"));
			const FString Scope = EntryScope(TEXT("EditBranch"));
			Write(Blueprint, TEXT(
				"(event EditBranch\n"
				"\t(if (KismetMathLibrary.RandomBool)\n"
				"\t\t(KismetSystemLibrary.PrintString \"yes\")\n"
				"\t\t(else\n"
				"\t\t\t(KismetSystemLibrary.PrintString \"no\"))))\n"), Scope);
			UK2Node_IfThenElse* Branch = nullptr;
			for (UEdGraphNode* Node : Nodes(*Blueprint))
			{
				if (UK2Node_IfThenElse* Found = Cast<UK2Node_IfThenElse>(Node))
				{
					Branch = Found;
				}
			}
			if (!TestNotNull(TEXT("the Branch"), Branch))
			{
				return;
			}
			check(Branch);
			Branch->NodeComment = TEXT("hand note");
			Branch->bCommentBubbleVisible = true;
			const TArray<FString> Before = NodePaths(*Blueprint);
			Edit(Blueprint, TEXT("\"yes\""), TEXT("\"yes\""), Read(Blueprint, Scope).Revision, Scope);
			TestEqual(TEXT("the node set"), NodePaths(*Blueprint), Before);
			TestTrue(TEXT("the Branch is the same node"), Nodes(*Blueprint).Contains(Branch));
			TestEqual(TEXT("the comment text"), Branch->NodeComment, FString(TEXT("hand note")));
			TestTrue(TEXT("the bubble stays shown"), Branch->bCommentBubbleVisible);
		});

		// A box the document does not represent is the user's own; a scoped write or edit must not delete it.
		It(TEXT("leaves a standalone comment box in place"), [this]()
		{
			UBlueprint* Blueprint = Make(TEXT("Standalone"));
			const FString Scope = EntryScope(TEXT("Standalone"));
			Write(Blueprint, TEXT(
				"(event Standalone\n"
				"\t(KismetSystemLibrary.PrintString \"one\"))\n"), Scope);
			UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(Blueprint);
			UEdGraphNode_Comment* Box = NewObject<UEdGraphNode_Comment>(Graph);
			Graph->AddNode(Box, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			Box->CreateNewGuid();
			Box->PostPlacedNewNode();
			Box->NodeComment = TEXT("Standalone box");
			Box->NodePosX = 5000;
			Box->NodePosY = 5000;
			Box->NodeWidth = 400;
			Box->NodeHeight = 200;
			const FGraphDslReadResult Baseline = Read(Blueprint, Scope);
			// A box that wraps no node prints in its entry as a header over _, so writing the text back restates it.
			TestTrue(FString::Printf(TEXT("the document shows the box over _:\n%s"), *Baseline.Dsl), Baseline.Dsl.Contains(TEXT("; Standalone box\n  _")));
			Write(Blueprint, Baseline.Dsl, Scope);
			TestTrue(TEXT("the box survives a scoped write"), Boxes(*Blueprint).Contains(Box));
			Edit(Blueprint, TEXT("\"one\""), TEXT("\"two\""), Read(Blueprint, Scope).Revision, Scope);
			TestTrue(TEXT("the box survives an edit"), Boxes(*Blueprint).Contains(Box));
			TestEqual(TEXT("and stays alone"), Boxes(*Blueprint).Num(), 1);
			TestEqual(TEXT("with its text"), Box->NodeComment, FString(TEXT("Standalone box")));
		});
	});

	Describe(TEXT("Writes"), [this]()
	{
		/** Writing back the text just read changes nothing: nested impure calls, a bound getter, and a
		 *  default stored in a spelling the read normalizes all keep their nodes, places and strings. */
		for (const TCHAR* Scope : { TEXT(""), TEXT("EventGraph/Nested") })
		{
			It(FString::Printf(TEXT("keeps every node for a write of the text just read at scope '%s'"), Scope), [this, Scope]()
			{
				UBlueprint* Blueprint = Make(TEXT("NoOp"));
				Write(Blueprint, TEXT(
					"(event Nested\n"
					"\t(bind loc (self.K2_GetActorLocation))\n"
					"\t(self.SetActorHiddenInGame (self.K2_TeleportTo loc))\n"
					"\t(self.K2_SetActorLocation loc true)\n"
					"\t(self.SetActorTickInterval 10.0))\n"
					"\n"
					"(event Other\n"
					"\t(KismetSystemLibrary.PrintString \"other\"))\n"));
				for (UEdGraphNode* Node : Nodes(*Blueprint))
				{
					if (UEdGraphPin* Interval = Node->FindPin(TEXT("TickInterval")))
					{
						Interval->DefaultValue = TEXT("10.000000");
					}
				}

				const FGraphDslReadResult Before = Read(Blueprint, Scope);
				TMap<UEdGraphNode*, FIntPoint> Places;
				TMap<FString, FString> Defaults;
				for (UEdGraphNode* Node : Nodes(*Blueprint))
				{
					Places.Add(Node, PosOf(Node));
					for (const UEdGraphPin* Pin : Node->Pins)
					{
						Defaults.Add(Node->GetName() + TEXT(".") + Pin->PinName.ToString(), Pin->DefaultValue);
					}
				}
				TestTrue(TEXT("the stored default is in its long spelling"), Defaults.FindKey(TEXT("10.000000")) != nullptr);

				const FGraphDslWriteResult Written = Write(Blueprint, Before.Dsl, Scope);
				TestTrue(TEXT("the text is canonical"), Written.bDslOmitted);
				TestEqual(TEXT("no warnings"), Written.Warnings.Num(), 0);

				const TArray<UEdGraphNode*> After = Nodes(*Blueprint);
				TestEqual(TEXT("node count"), After.Num(), Places.Num());
				for (UEdGraphNode* Node : After)
				{
					const FIntPoint* Place = Places.Find(Node);
					if (!TestNotNull(FString::Printf(TEXT("%s is a node the graph held"), *Node->GetName()), Place))
					{
						continue;
					}
					check(Place);
					TestEqual(FString::Printf(TEXT("%s keeps its place"), *Node->GetName()), PosOf(Node), *Place);
					for (const UEdGraphPin* Pin : Node->Pins)
					{
						const FString Key = Node->GetName() + TEXT(".") + Pin->PinName.ToString();
						const FString* Default = Defaults.Find(Key);
						TestEqual(FString::Printf(TEXT("%s keeps its default string"), *Key), Pin->DefaultValue, Default ? *Default : FString());
					}
				}
			});
		}

		for (const TCHAR* Scope : { TEXT(""), TEXT("EventGraph/NoopSelf") })
		{
			It(FString::Printf(TEXT("keeps a member call on self for a write of the text just read at scope '%s'"), Scope), [this, Scope]()
			{
				UBlueprint* Blueprint = Make(TEXT("NoopSelf"));
				Write(Blueprint, TEXT("(event NoopSelf\n\t(Actor.SetActorHiddenInGame self true))\n"), Scope);
				const FGraphDslReadResult Baseline = Read(Blueprint, Scope);
				const TArray<FString> Before = NodePaths(*Blueprint);
				Write(Blueprint, Baseline.Dsl, Scope);
				TestEqual(TEXT("node set after one write"), NodePaths(*Blueprint), Before);
				Write(Blueprint, Baseline.Dsl, Scope);
				TestEqual(TEXT("node set after another write"), NodePaths(*Blueprint), Before);
			});
		}

		It(TEXT("keeps a hand-set Branch comment for an entry write of the text just read"), [this]()
		{
			const TCHAR* const Scope = TEXT("EventGraph/NoopBranch");
			UBlueprint* Blueprint = Make(TEXT("NoopBranch"));
			Write(Blueprint, TEXT(
				"(event NoopBranch\n"
				"\t(if (KismetMathLibrary.RandomBool)\n"
				"\t\t(KismetSystemLibrary.PrintString \"yes\")\n"
				"\t\t(else\n"
				"\t\t\t(KismetSystemLibrary.PrintString \"no\"))))\n"), Scope);
			UK2Node_IfThenElse* Branch = nullptr;
			for (UEdGraphNode* Node : Nodes(*Blueprint))
			{
				Branch = Branch ? Branch : Cast<UK2Node_IfThenElse>(Node);
			}
			if (!TestNotNull(TEXT("the Branch"), Branch))
			{
				return;
			}
			check(Branch);
			Branch->NodeComment = TEXT("hand note");
			Branch->bCommentBubbleVisible = true;
			const FGraphDslReadResult Baseline = Read(Blueprint, Scope);
			const TArray<FString> Before = NodePaths(*Blueprint);
			Write(Blueprint, Baseline.Dsl, Scope);
			TestEqual(TEXT("node set"), NodePaths(*Blueprint), Before);
			TestTrue(TEXT("same Branch"), Nodes(*Blueprint).Contains(Branch));
			TestEqual(TEXT("comment kept"), Branch->NodeComment, FString(TEXT("hand note")));
			TestTrue(TEXT("bubble kept"), Branch->bCommentBubbleVisible);
		});
	});

	Describe(TEXT("Visibility"), [this]()
	{
		It(TEXT("is hidden from a restricted provider and visible to an unrestricted one"), [this]()
		{
			UBlueprintDslTestPermissionProvider* Provider = NewObject<UBlueprintDslTestPermissionProvider>(GetTransientPackage());
			const UBlueprintDslToolset* Toolset = GetDefault<UBlueprintDslToolset>();

			Provider->bRestricted = false;
			TestFalse(TEXT("visible when unrestricted"), Toolset->IsToolsetHidden_Implementation(Provider));
			Provider->bRestricted = true;
			TestTrue(TEXT("hidden when restricted"), Toolset->IsToolsetHidden_Implementation(Provider));
		});
	});
}
} // namespace BlueprintDslToolsetTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
