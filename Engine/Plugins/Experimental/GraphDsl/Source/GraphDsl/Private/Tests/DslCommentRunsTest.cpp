// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/DslCommentRuns.h"
#include "GraphDsl/DslParser.h"
#include "Tests/GraphDslTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

BEGIN_DEFINE_SPEC(FGraphDslCommentRunsSpec, "GraphDsl.Core.CommentRuns", GraphDslTest::Flags)
	TArray<FDslForm> Parsed;

	/** Parses Source with the core parser so comment attachment matches production input, then
	 * returns pointers to the top-level forms. */
	TArray<const FDslForm*> Forms(const TCHAR* Source)
	{
		Parsed = GraphDslTest::ParseOk(Source);
		TArray<const FDslForm*> Ptrs;
		for (const FDslForm& Form : Parsed)
		{
			Ptrs.Add(&Form);
		}
		return Ptrs;
	}

	static bool IsBind(const FDslForm& Form)
	{
		return Form.Head().Equals(TEXT("bind"), ESearchCase::CaseSensitive);
	}
END_DEFINE_SPEC(FGraphDslCommentRunsSpec)

void FGraphDslCommentRunsSpec::Define()
{
	Describe(TEXT("PartitionRuns"), [this]()
	{
		It(TEXT("opens a run per header; members join until the next header, the opener included"), [this]()
		{
			const TArray<const FDslForm*> Items = Forms(
				TEXT("; first\n(bind A (N))\n(bind B (N))\n; second\n(bind C (N))\n"));
			TArray<CommentRuns::FDslCommentRun> Runs;
			TArray<int32> RunOf;
			CommentRuns::PartitionRuns(Items, &IsBind, Runs, RunOf);
			TestEqual(TEXT("two runs"), Runs.Num(), 2);
			TestEqual(TEXT("run 0 members"), Runs[0].Members, TArray<int32>({ 0, 1 }));
			TestEqual(TEXT("run 1 members"), Runs[1].Members, TArray<int32>({ 2 }));
			TestEqual(TEXT("run of each item"), RunOf, TArray<int32>({ 0, 0, 1 }));
			TestEqualSensitive(TEXT("first label"), Runs[0].Header.Text, FString(TEXT("first")));
			TestEqualSensitive(TEXT("second label"), Runs[1].Header.Text, FString(TEXT("second")));
		});

		It(TEXT("a header can ride a non-joining form; non-joiners neither join nor end a run"), [this]()
		{
			/** A header may sit on a non-member such as a PCG reroute. The run still collects
			 * later binds across other non-members. */
			const TArray<const FDslForm*> Items = Forms(
				TEXT("; box\n(reroute R A)\n(bind A (N))\n(output P A)\n(bind B (N))\n"));
			TArray<CommentRuns::FDslCommentRun> Runs;
			TArray<int32> RunOf;
			CommentRuns::PartitionRuns(Items, &IsBind, Runs, RunOf);
			TestEqual(TEXT("one run"), Runs.Num(), 1);
			TestEqual(TEXT("only the binds joined"), Runs[0].Members, TArray<int32>({ 1, 3 }));
			TestEqual(TEXT("run of each item"), RunOf, TArray<int32>({ INDEX_NONE, 0, INDEX_NONE, 0 }));
		});

		It(TEXT("forms before the first header are outside any run"), [this]()
		{
			const TArray<const FDslForm*> Items = Forms(
				TEXT("(bind A (N))\n; late\n(bind B (N))\n"));
			TArray<CommentRuns::FDslCommentRun> Runs;
			TArray<int32> RunOf;
			CommentRuns::PartitionRuns(Items, &IsBind, Runs, RunOf);
			TestEqual(TEXT("one run"), Runs.Num(), 1);
			TestEqual(TEXT("run of each item"), RunOf, TArray<int32>({ INDEX_NONE, 0 }));
		});

		It(TEXT("a memberless run still records (the dialects own the warning)"), [this]()
		{
			const TArray<const FDslForm*> Items = Forms(
				TEXT("; empty\n(reroute R A)\n; full\n(bind A (N))\n"));
			TArray<CommentRuns::FDslCommentRun> Runs;
			TArray<int32> RunOf;
			CommentRuns::PartitionRuns(Items, &IsBind, Runs, RunOf);
			TestEqual(TEXT("two runs"), Runs.Num(), 2);
			TestEqual(TEXT("first run is empty"), Runs[0].Members.Num(), 0);
			TestEqual(TEXT("second run holds the bind"), Runs[1].Members, TArray<int32>({ 1 }));
		});

		It(TEXT("headers parse through the shared tag grammar, multi-line labels joined"), [this]()
		{
			const TArray<const FDslForm*> Items = Forms(
				TEXT(";[0.2 0.5 1 1 24] Setup\n; second line\n(bind A (N))\n"));
			TArray<CommentRuns::FDslCommentRun> Runs;
			TArray<int32> RunOf;
			CommentRuns::PartitionRuns(Items, &IsBind, Runs, RunOf);
			if (TestEqual(TEXT("one run"), Runs.Num(), 1))
			{
				TestEqualSensitive(TEXT("label"), Runs[0].Header.Text, FString(TEXT("Setup\nsecond line")));
				TestTrue(TEXT("tag consumed"), Runs[0].Header.bHasTag);
				TestTrue(TEXT("color"), Runs[0].Header.Color.Equals(FLinearColor(0.2f, 0.5f, 1.0f, 1.0f)));
				TestEqual(TEXT("font size"), Runs[0].Header.FontSize, 24);
			}
		});

		It(TEXT("an untagged header leaves the tag flag unset and the defaults untouched"), [this]()
		{
			const TArray<const FDslForm*> Items = Forms(TEXT("; plain\n(bind A (N))\n"));
			TArray<CommentRuns::FDslCommentRun> Runs;
			TArray<int32> RunOf;
			CommentRuns::PartitionRuns(Items, &IsBind, Runs, RunOf);
			if (TestEqual(TEXT("one run"), Runs.Num(), 1))
			{
				TestFalse(TEXT("no tag"), Runs[0].Header.bHasTag);
				TestTrue(TEXT("color stays White"), Runs[0].Header.Color == FLinearColor::White);
				TestEqual(TEXT("default font size"), Runs[0].Header.FontSize, DefaultCommentFontSize);
			}
		});
	});

	Describe(TEXT("NestedRuns"), [this]()
	{
		/** The ";;" grammar: depth = leading ';' count; a depth-N header closes open runs of
		 * depth >= N and nests under the innermost survivor; members join the deepest run. */

		It(TEXT("nests a ';;' run under its parent and closes it at the next ';' header"), [this]()
		{
			const TArray<const FDslForm*> Items = Forms(
				TEXT("; outer\n(bind A (N))\n;; inner\n(bind B (N))\n; next\n(bind C (N))\n"));
			TArray<CommentRuns::FDslCommentRun> Runs;
			TArray<int32> RunOf;
			CommentRuns::PartitionRuns(Items, &IsBind, Runs, RunOf);
			TestEqual(TEXT("three runs"), Runs.Num(), 3);
			TestEqual(TEXT("run of each item"), RunOf, TArray<int32>({ 0, 1, 2 }));
			if (Runs.Num() == 3)
			{
				TestEqual(TEXT("outer depth"), Runs[0].Header.Depth, 1);
				TestEqual(TEXT("inner depth"), Runs[1].Header.Depth, 2);
				TestEqual(TEXT("inner nests under outer"), Runs[1].Parent, 0);
				TestEqual(TEXT("next is a root again"), Runs[2].Parent, INDEX_NONE);
				TestEqualSensitive(TEXT("inner label"), Runs[1].Header.Text, FString(TEXT("inner")));
			}
		});

		It(TEXT("a pooled group carries headers at several depths"), [this]()
		{
			/** "; outer" directly above ";; inner" arrives as one pooled group on the bind;
			 * depth segmentation splits it, and the bind joins the deepest run. */
			const TArray<const FDslForm*> Items = Forms(
				TEXT("; outer\n;; inner\n(bind A (N))\n"));
			TArray<CommentRuns::FDslCommentRun> Runs;
			TArray<int32> RunOf;
			CommentRuns::PartitionRuns(Items, &IsBind, Runs, RunOf);
			TestEqual(TEXT("two runs"), Runs.Num(), 2);
			TestEqual(TEXT("the bind joins the inner run"), RunOf, TArray<int32>({ 1 }));
			if (Runs.Num() == 2)
			{
				TestEqual(TEXT("outer has no direct members"), Runs[0].Members.Num(), 0);
				TestEqual(TEXT("inner's parent is outer"), Runs[1].Parent, 0);
			}
		});

		It(TEXT("a deep header with no enclosure is a root at its authored depth"), [this]()
		{
			const TArray<const FDslForm*> Items = Forms(TEXT(";;; deep\n(bind A (N))\n"));
			TArray<CommentRuns::FDslCommentRun> Runs;
			TArray<int32> RunOf;
			CommentRuns::PartitionRuns(Items, &IsBind, Runs, RunOf);
			if (TestEqual(TEXT("one run"), Runs.Num(), 1))
			{
				TestEqual(TEXT("depth 3"), Runs[0].Header.Depth, 3);
				TestEqual(TEXT("root"), Runs[0].Parent, INDEX_NONE);
			}
		});

		It(TEXT("a same-depth header closes its sibling, not the parent"), [this]()
		{
			const TArray<const FDslForm*> Items = Forms(
				TEXT("; outer\n(bind A (N))\n;; one\n(bind B (N))\n;; two\n(bind C (N))\n"));
			TArray<CommentRuns::FDslCommentRun> Runs;
			TArray<int32> RunOf;
			CommentRuns::PartitionRuns(Items, &IsBind, Runs, RunOf);
			TestEqual(TEXT("three runs"), Runs.Num(), 3);
			TestEqual(TEXT("run of each item"), RunOf, TArray<int32>({ 0, 1, 2 }));
			if (Runs.Num() == 3)
			{
				TestEqual(TEXT("both siblings nest under outer"), Runs[1].Parent, 0);
				TestEqual(TEXT("second sibling too"), Runs[2].Parent, 0);
			}
		});
	});

	Describe(TEXT("FDslRunEmitter"), [this]()
	{
		It(TEXT("queued header lines attach to the next emitted form exactly once"), [this]()
		{
			CommentRuns::FDslRunEmitter Emitter;
			Emitter.Queue({ TEXT("box one") });
			Emitter.Queue({ TEXT("second line") });
			FDslForm First = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("bind")) });
			Emitter.Attach(First);
			TestEqual(TEXT("both lines on the first form"), First.LeadingCommentLines,
				TArray<FString>({ TEXT("box one"), TEXT("second line") }));
			FDslForm Second = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("bind")) });
			Emitter.Attach(Second);
			TestEqual(TEXT("nothing left for the second"), Second.LeadingCommentLines.Num(), 0);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
