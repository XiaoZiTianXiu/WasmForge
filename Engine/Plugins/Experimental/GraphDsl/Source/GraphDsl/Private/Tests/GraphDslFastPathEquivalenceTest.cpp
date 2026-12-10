// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "Tests/GraphDslEquivalenceTestUtils.h"
#include "Tests/GraphDslTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;
using namespace GraphDslEquivalence;

BEGIN_DEFINE_SPEC(FGraphDslEquivalenceSpec, "GraphDsl.Equivalence", GraphDslTest::Flags)
END_DEFINE_SPEC(FGraphDslEquivalenceSpec)

void FGraphDslEquivalenceSpec::Define()
{
	// Edit equivalence requires the editor transaction system.
	auto RequireEditor = [this]() -> bool
	{
		if (GEditor == nullptr)
		{
			AddWarning(TEXT("No GEditor; skipping equivalence check."));
			return false;
		}
		return true;
	};

	auto AssertEquivalent = [this](const FEquivResult& R)
	{
		TestTrue(TEXT("harness ran"), R.bOk);
		if (!R.bOk)
		{
			AddError(R.ErrorText);
			return;
		}
		TestEqual(TEXT("fast path == full re-lower"), R.FastPathText, R.RelowerText);
	};

	Describe(TEXT("FastPath"), [=, this]()
	{
		It(TEXT("literal tweak: value change goes granular and matches a full re-lower"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			FEquivResult R = RunEquivalence(TEXT("Literal"),
				TEXT("(bind A (Source :value 1))\n"),
				TEXT("(bind A (Source :value 42))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			TestTrue(TEXT("SetValue ran"), R.FastPathEditCallLog.Contains(FString(TEXT("SetValue(testid_A.value)"))));
		});

		It(TEXT("reconnect: a changed edge goes granular and matches"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			FEquivResult R = RunEquivalence(TEXT("Reconnect"),
				TEXT("(bind A (Source))\n(bind B (Sink :in A.out1))\n"),
				TEXT("(bind A (Source))\n(bind B (Sink :in A.out2))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			TestTrue(TEXT("Disconnect ran"), R.FastPathEditCallLog.Contains(FString(TEXT("Disconnect(testid_A.out1->testid_B.in)"))));
			TestTrue(TEXT("Connect ran"), R.FastPathEditCallLog.Contains(FString(TEXT("Connect(testid_A.out2->testid_B.in)"))));
		});

		It(TEXT("edge to literal: Disconnect runs before SetValue so no domain ever sees both"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			/** Edge-to-literal edits must disconnect before setting the value, just as literal-to-edge
			 * edits clear the value before connecting. */
			FEquivResult R = RunEquivalence(TEXT("EdgeToLiteral"),
				TEXT("(bind A (Source))\n(bind B (Sink :in A.out1))\n"),
				TEXT("(bind A (Source))\n(bind B (Sink :in 42))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			const int32 DisconnectIndex = R.FastPathEditCallLog.IndexOfByPredicate(
				[](const FString& Call) { return Call == TEXT("Disconnect(testid_A.out1->testid_B.in)"); });
			const int32 SetValueIndex = R.FastPathEditCallLog.IndexOfByPredicate(
				[](const FString& Call) { return Call == TEXT("SetValue(testid_B.in)"); });
			TestTrue(TEXT("Disconnect ran"), DisconnectIndex != INDEX_NONE);
			TestTrue(TEXT("SetValue ran"), SetValueIndex != INDEX_NONE);
			TestTrue(TEXT("Disconnect precedes SetValue"), DisconnectIndex < SetValueIndex);
		});

		It(TEXT("node add with an inline ref: CreateNode does not wire, explicit Connect does"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			FEquivResult R = RunEquivalence(TEXT("NodeAdd"),
				TEXT("(bind A (Source))\n"),
				TEXT("(bind A (Source))\n(bind C (Filter :in A.out))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			TestTrue(TEXT("CreateNode ran"), R.FastPathEditCallLog.Contains(FString(TEXT("CreateNode(C)"))));
			// Existing and created endpoints must both resolve to opaque IDs.
			TestTrue(TEXT("Connect ran"), R.FastPathEditCallLog.Contains(FString(TEXT("Connect(testid_A.out->testid_C.in)"))));
			const int32 CreateAt = R.FastPathEditCallLog.IndexOfByKey(FString(TEXT("CreateNode(C)")));
			const int32 ConnectAt = R.FastPathEditCallLog.IndexOfByKey(FString(TEXT("Connect(testid_A.out->testid_C.in)")));
			TestTrue(TEXT("create precedes connect"), CreateAt != INDEX_NONE && ConnectAt != INDEX_NONE && CreateAt < ConnectAt);
		});

		It(TEXT("wire fan-in add and remove go granular and match"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			FEquivResult R = RunEquivalence(TEXT("WireFanIn"),
				TEXT("(bind A (Source))\n(bind C (Source))\n(bind D (Source))\n(bind B (Sink :in (wire A.p C.p)))\n"),
				TEXT("(bind A (Source))\n(bind C (Source))\n(bind D (Source))\n(bind B (Sink :in (wire A.p D.p)))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			TestTrue(TEXT("Disconnect ran"), R.FastPathEditCallLog.Contains(FString(TEXT("Disconnect(testid_C.p->testid_B.in)"))));
			TestTrue(TEXT("Connect ran"), R.FastPathEditCallLog.Contains(FString(TEXT("Connect(testid_D.p->testid_B.in)"))));
		});

		It(TEXT("a wire order-only change escalates and stays equivalent"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			FEquivResult R = RunEquivalence(TEXT("WireOrder"),
				TEXT("(bind A (Source))\n(bind C (Source))\n(bind B (Sink :in (wire A.p C.p)))\n"),
				TEXT("(bind A (Source))\n(bind C (Source))\n(bind B (Sink :in (wire C.p A.p)))\n"));
			AssertEquivalent(R);
			TestFalse(TEXT("escalated"), R.bUsedFastPath);
		});

		It(TEXT("node delete goes granular and matches"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			FEquivResult R = RunEquivalence(TEXT("NodeDelete"),
				TEXT("(bind A (Source))\n(bind B (Sink))\n"),
				TEXT("(bind A (Source))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			TestTrue(TEXT("DeleteNode ran"), R.FastPathEditCallLog.Contains(FString(TEXT("DeleteNode(testid_B)"))));
		});

		It(TEXT("rename goes granular through RenameNode and matches"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			FEquivResult R = RunEquivalence(TEXT("Rename"),
				TEXT("(bind Old (Source :value 1))\n"),
				TEXT("(bind New (Source :value 1))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			TestTrue(TEXT("RenameNode ran"), R.FastPathEditCallLog.Contains(FString(TEXT("RenameNode(testid_Old->New)"))));
		});

		It(TEXT("rename with an edge into the renamed node does not churn the edge"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// Endpoint remapping must avoid unnecessary disconnect and reconnect operations.
			FEquivResult R = RunEquivalence(TEXT("RenameEdge"),
				TEXT("(bind Old (Source))\n(bind K (Sink :in Old))\n"),
				TEXT("(bind New (Source))\n(bind K (Sink :in New))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			TestTrue(TEXT("RenameNode ran"), R.FastPathEditCallLog.Contains(FString(TEXT("RenameNode(testid_Old->New)"))));
			for (const FString& Call : R.FastPathEditCallLog)
			{
				TestFalse(TEXT("no edge churn"), Call.StartsWith(TEXT("Disconnect(")) || Call.StartsWith(TEXT("Connect(")));
			}
		});

		It(TEXT("position change goes granular and matches (positions ignored in compare)"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// An authored position differs from a display baseline whose positions were hidden.
			FEquivResult R = RunEquivalence(TEXT("Position"),
				TEXT("(bind A (Source :value 1))\n"),
				TEXT("(bind A (Source :value 1 :!pos [200 100]))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			TestTrue(TEXT("SetPosition ran"), R.FastPathEditCallLog.Contains(FString(TEXT("SetPosition(testid_A)"))));
		});

		It(TEXT("note change goes granular and matches"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			FEquivResult R = RunEquivalence(TEXT("Note"),
				TEXT("(bind A (Source :value 1))\n"),
				TEXT("(bind A (Source :value 1)) ; hello\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			TestTrue(TEXT("SetNote ran"), R.FastPathEditCallLog.Contains(FString(TEXT("SetNote(testid_A)"))));
		});

		It(TEXT("pinned-state change goes granular and matches"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// :!pinned changes are classifiable through SetNotePinned.
			FEquivResult R = RunEquivalence(TEXT("Pinned"),
				TEXT("(bind A (Source :value 1))\n"),
				TEXT("(bind A (Source :value 1 :!pinned true))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			TestTrue(TEXT("SetNotePinned ran"), R.FastPathEditCallLog.Contains(FString(TEXT("SetNotePinned(testid_A)"))));
		});

		It(TEXT("a note and a pinned change together still go granular and match"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// A note and its pinned state commonly change together.
			FEquivResult R = RunEquivalence(TEXT("NotePinned"),
				TEXT("(bind A (Source :value 1))\n"),
				TEXT("(bind A (Source :value 1 :!pinned true)) ; hello\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			TestTrue(TEXT("SetNote ran"), R.FastPathEditCallLog.Contains(FString(TEXT("SetNote(testid_A)"))));
			TestTrue(TEXT("SetNotePinned ran"), R.FastPathEditCallLog.Contains(FString(TEXT("SetNotePinned(testid_A)"))));
		});

		It(TEXT("comment group add / update / delete stay on the fast path via the box reconcile"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// Header changes reconcile persisted comment boxes without rebuilding nodes.
			FEquivResult Add = RunEquivalence(TEXT("CommentAdd"),
				TEXT("(bind A (Source))\n"),
				TEXT("; hi\n(bind A (Source))\n"));
			AssertEquivalent(Add);
			TestTrue(TEXT("add stayed fast"), Add.bUsedFastPath);
			TestTrue(TEXT("add reconciled"), Add.FastPathEditCallLog.Contains(FString(TEXT("ReconcileCommentBoxes"))));

			FEquivResult Update = RunEquivalence(TEXT("CommentUpdate"),
				TEXT("; hi\n(bind A (Source))\n"),
				TEXT("; bye\n(bind A (Source))\n"));
			AssertEquivalent(Update);
			TestTrue(TEXT("update stayed fast"), Update.bUsedFastPath);
			TestTrue(TEXT("update reconciled"), Update.FastPathEditCallLog.Contains(FString(TEXT("ReconcileCommentBoxes"))));

			FEquivResult Delete = RunEquivalence(TEXT("CommentDelete"),
				TEXT("; hi\n(bind A (Source))\n"),
				TEXT("(bind A (Source))\n"));
			AssertEquivalent(Delete);
			TestTrue(TEXT("delete stayed fast"), Delete.bUsedFastPath);
			TestTrue(TEXT("delete reconciled"), Delete.FastPathEditCallLog.Contains(FString(TEXT("ReconcileCommentBoxes"))));
		});

		It(TEXT("multi-change batch goes granular and matches"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			FEquivResult R = RunEquivalence(TEXT("Batch"),
				TEXT("(bind A (Source :value 1))\n(bind B (Sink :in A))\n(bind D (Dead))\n"),
				TEXT("(bind A (Source :value 9))\n(bind B (Sink))\n(bind N (Filter :in A))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			// Incremental operations must follow safe bucket order.
			const TArray<FString>& Log = R.FastPathEditCallLog;
			auto Rank = [](const FString& Op) -> int32
			{
				if (Op.StartsWith(TEXT("CreateNode"))) { return 0; }
				if (Op.StartsWith(TEXT("Disconnect"))) { return 2; }
				// SetNote's prefix also matches SetNotePinned, so it must be checked first or not at all.
				if (Op.StartsWith(TEXT("SetValue")) || Op.StartsWith(TEXT("SetPosition")) || Op.StartsWith(TEXT("SetNote"))) { return 3; }
				if (Op.StartsWith(TEXT("Connect"))) { return 4; }
				if (Op.StartsWith(TEXT("DeleteNode"))) { return 5; }
				return -1; // BeginMutation / Lower / Raise / EndMutation: ignore in the ordering check
			};
			int32 Last = -1;
			bool bMonotonic = true;
			for (const FString& Op : Log)
			{
				const int32 R2 = Rank(Op);
				if (R2 < 0) { continue; }
				if (R2 < Last) { bMonotonic = false; break; }
				Last = R2;
			}
			TestTrue(TEXT("granular ops fired in canonical order"), bMonotonic);
		});

		It(TEXT("escalates to a full re-lower when granular ops are not implemented, still equivalent"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// An unavailable incremental operation must rebuild without changing the result.
			FEquivResult R = RunEquivalence(TEXT("Escalate"),
				TEXT("(bind A (Source :value 1))\n"),
				TEXT("(bind A (Source :value 42))\n"),
				/*bGranularOpsNotImplemented*/ true);
			AssertEquivalent(R);
			TestFalse(TEXT("did NOT use fast path (escalated)"), R.bUsedFastPath);
			TestTrue(TEXT("Lower ran during escalation"), R.FastPathEditCallLog.Contains(FString(TEXT("Lower"))));
		});

		It(TEXT("qualified in-node keyword ref goes through and matches"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// Keyword references must remain edges through both paths.
			FEquivResult R = RunEquivalence(TEXT("KeywordRef"),
				TEXT("(bind A (Source))\n(bind K (Filter :in A))\n"),
				TEXT("(bind A (Source))\n(bind K (Filter :in A :extra 1))\n"));
			AssertEquivalent(R);
		});

		It(TEXT("positional in-node ref goes through and matches"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// Positional references use their argument index as the destination pin.
			FEquivResult R = RunEquivalence(TEXT("PositionalRef"),
				TEXT("(bind A (Source))\n(bind K (Filter A))\n"),
				TEXT("(bind A (Source))\n(bind K (Filter A :extra 1))\n"));
			AssertEquivalent(R);
		});

		It(TEXT("a created node with a symbol literal keeps the literal through the fast path"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// An unbound symbol remains a literal during node creation.
			FEquivResult R = RunEquivalence(TEXT("SymbolLiteral"),
				TEXT("(bind A (Source))\n"),
				TEXT("(bind A (Source))\n(bind C (Filter :mode fast))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			TestTrue(TEXT("CreateNode ran"), R.FastPathEditCallLog.Contains(FString(TEXT("CreateNode(C)"))));
		});

		It(TEXT("changing :in A to :in B on a surviving bind reconnects and matches"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			FEquivResult R = RunEquivalence(TEXT("SwitchRef"),
				TEXT("(bind A (Source))\n(bind B (Source))\n(bind K (Filter :in A))\n"),
				TEXT("(bind A (Source))\n(bind B (Source))\n(bind K (Filter :in B))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
		});

		It(TEXT("editing a leading comment reconciles on the fast path and stays equivalent"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// Box reconciliation must persist edited header text.
			FEquivResult R = RunEquivalence(TEXT("LeadingComment"),
				TEXT("; box one\n(bind A (Source :value 1))\n"),
				TEXT("; box TWO\n(bind A (Source :value 1))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("stayed on the fast path"), R.bUsedFastPath);
			TestTrue(TEXT("reconciled"), R.FastPathEditCallLog.Contains(FString(TEXT("ReconcileCommentBoxes"))));
			// The edit log is reset after the baseline write, so any full rebuild here is an escalation.
			TestFalse(TEXT("no Lower on the fast path"), R.FastPathEditCallLog.Contains(FString(TEXT("Lower"))));
		});

		It(TEXT("a comment-group change riding on a rename reconciles and stays equivalent"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// Reconciliation must preserve a box edit and follow its renamed member.
			FEquivResult R = RunEquivalence(TEXT("RenameComment"),
				TEXT("; old\n(bind Old (Source))\n"),
				TEXT("; new\n(bind New (Source))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("stayed on the fast path"), R.bUsedFastPath);
			TestTrue(TEXT("RenameNode ran"), R.FastPathEditCallLog.Contains(FString(TEXT("RenameNode(testid_Old->New)"))));
			TestTrue(TEXT("reconciled"), R.FastPathEditCallLog.Contains(FString(TEXT("ReconcileCommentBoxes"))));
		});

				It(TEXT("reordering binds routes through a full re-lower and stays equivalent"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			FEquivResult R = RunEquivalence(TEXT("Reorder"),
				TEXT("(bind A (Source))\n(bind B (Sink))\n"),
				TEXT("(bind B (Sink))\n(bind A (Source))\n"));
			AssertEquivalent(R);
			TestFalse(TEXT("escalated (no fast path)"), R.bUsedFastPath);
		});

		It(TEXT("partial escalation: an op reports not-implemented mid-plan and escalates in place, still equivalent"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// Escalation after a partial create must still match a clean full rebuild.
			FEquivResult R = RunEquivalence(TEXT("PartialEscalate"),
				TEXT("(bind A (Source :value 1 :extra 2))\n"),
				TEXT("(bind A (Source :value 1))\n(bind N (Sink))\n"),
				/*bGranularOpsNotImplemented*/ true);
			AssertEquivalent(R);
			TestFalse(TEXT("escalated (no fast path)"), R.bUsedFastPath);
			const int32 CreateAt = R.FastPathEditCallLog.IndexOfByKey(FString(TEXT("CreateNode(N)")));
			const int32 LowerAt = R.FastPathEditCallLog.IndexOfByKey(FString(TEXT("Lower")));
			TestTrue(TEXT("create ran before the escalation Lower"),
				CreateAt != INDEX_NONE && LowerAt != INDEX_NONE && CreateAt < LowerAt);
		});

		It(TEXT("removing a keyword drives a granular ClearValue and matches a full re-lower"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			FEquivResult R = RunEquivalence(TEXT("ClearValue"),
				TEXT("(bind A (Source :value 1 :extra 2))\n"),
				TEXT("(bind A (Source :value 1))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			TestTrue(TEXT("ClearValue ran"), R.FastPathEditCallLog.Contains(FString(TEXT("ClearValue(testid_A.extra)"))));
			// The edit log is reset after the baseline write, so any full rebuild here is an escalation.
			TestFalse(TEXT("no Lower on the fast path"), R.FastPathEditCallLog.Contains(FString(TEXT("Lower"))));
		});

		It(TEXT("a value edit inside a comment group's run stays granular and keeps the box"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// A member value edit must preserve its unchanged box without reconciliation.
			FEquivResult R = RunEquivalence(TEXT("CommentRunValueEdit"),
				TEXT("; grp\n(bind A (Source :value 1))\n"),
				TEXT("; grp\n(bind A (Source :value 9))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			TestTrue(TEXT("SetValue ran"), R.FastPathEditCallLog.Contains(FString(TEXT("SetValue(testid_A.value)"))));
			TestFalse(TEXT("no reconcile fired"), R.FastPathEditCallLog.Contains(FString(TEXT("ReconcileCommentBoxes"))));
		});

		It(TEXT("two created nodes wired to each other substitute both returned ids"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// Created-name endpoints must be substituted with returned IDs.
			FEquivResult R = RunEquivalence(TEXT("TwoCreatedWired"),
				TEXT("(bind Seed (Source))\n"),
				TEXT("(bind Seed (Source))\n(bind NewA (Filter))\n(bind NewB (Filter :in NewA))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			TestTrue(TEXT("CreateNode(NewA) ran"), R.FastPathEditCallLog.Contains(FString(TEXT("CreateNode(NewA)"))));
			TestTrue(TEXT("CreateNode(NewB) ran"), R.FastPathEditCallLog.Contains(FString(TEXT("CreateNode(NewB)"))));
			TestTrue(TEXT("Connect used both created ids"),
				R.FastPathEditCallLog.Contains(FString(TEXT("Connect(testid_NewA.->testid_NewB.in)"))));
		});

		It(TEXT("case-variant created names substitute their own ids, not each other's"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// Created-ID lookup must distinguish names that differ only by case.
			FEquivResult R = RunEquivalence(TEXT("CaseVariantCreates"),
				TEXT("(bind Seed (Source))\n"),
				TEXT("(bind Seed (Source :in newx.out))\n(bind newx (Filter))\n(bind NewX (Filter))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			TestTrue(TEXT("CreateNode(newx) ran"), R.FastPathEditCallLog.Contains(FString(TEXT("CreateNode(newx)"))));
			TestTrue(TEXT("CreateNode(NewX) ran"), R.FastPathEditCallLog.Contains(FString(TEXT("CreateNode(NewX)"))));
			TestTrue(TEXT("Connect used the lowercase bind's id"),
				R.FastPathEditCallLog.Contains(FString(TEXT("Connect(testid_newx.out->testid_Seed.in)"))));
		});

		It(TEXT("a case-only value change is a real edit, applied and visible"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// A case-only literal edit must not vanish through FString comparison.
			FEquivResult R = RunEquivalence(TEXT("CaseValue"),
				TEXT("(bind A (Source :label \"hello\"))\n"),
				TEXT("(bind A (Source :label \"Hello\"))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			TestTrue(TEXT("new casing landed"), R.FastPathText.Contains(TEXT("Hello"), ESearchCase::CaseSensitive));
			TestFalse(TEXT("old casing gone"), R.FastPathText.Contains(TEXT("\"hello\""), ESearchCase::CaseSensitive));
		});

		It(TEXT("a case-only rename applies as a granular rename"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// Case-only node renames require exact name keys.
			FEquivResult R = RunEquivalence(TEXT("CaseRename"),
				TEXT("(bind foo (Source :value 1))\n"),
				TEXT("(bind Foo (Source :value 1))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			TestTrue(TEXT("RenameNode ran"), R.FastPathEditCallLog.Contains(FString(TEXT("RenameNode(testid_foo->Foo)"))));
			TestTrue(TEXT("new casing landed"), R.FastPathText.Contains(TEXT("Foo"), ESearchCase::CaseSensitive));
		});

		It(TEXT("a created node declared before the node it references still wires correctly"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// Forward references must be stripped from create forms and wired after all creates.
			FEquivResult R = RunEquivalence(TEXT("ForwardWired"),
				TEXT("(bind Seed (Source))\n"),
				TEXT("(bind Seed (Source))\n(bind NewB (Filter :in NewA))\n(bind NewA (Filter))\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("used fast path"), R.bUsedFastPath);
			// The inline spelling is the same either way; the Connect op proves it wired.
			TestTrue(TEXT("ref wired through an explicit Connect"),
				R.FastPathEditCallLog.Contains(FString(TEXT("Connect(testid_NewA.->testid_NewB.in)"))));
		});

		It(TEXT("deleting a bind while keeping a reference to it escalates and stays equivalent"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// The kept reference dangles; only a rebuild decides its meaning on both paths.
			FEquivResult R = RunEquivalence(TEXT("DeleteKeepRef"),
				TEXT("(bind A (Source))\n(bind B (Sink :in A))\n"),
				TEXT("(bind B (Sink :in A))\n"));
			AssertEquivalent(R);
			TestFalse(TEXT("escalated (no fast path)"), R.bUsedFastPath);
		});

		It(TEXT("a trailing-comment note lands identically on both paths"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			// Trailing bind comments must produce the same note through SetNote and a full rebuild.
			FEquivResult R = RunEquivalence(TEXT("TrailingNote"),
				TEXT("(bind A (Source :value 1))\n"),
				TEXT("(bind A (Source :value 1)) ; hello\n"));
			AssertEquivalent(R);
			TestTrue(TEXT("note landed"), R.FastPathText.Contains(TEXT("hello"), ESearchCase::CaseSensitive));
		});

		It(TEXT("warnings agree across both paths"), [=, this]()
		{
			if (!RequireEditor()) { return; }
			FEquivResult R = RunEquivalence(TEXT("Warnings"),
				TEXT("(bind A (Source :value 1))\n"),
				TEXT("(bind A (Source :value 2))\n"));
			AssertEquivalent(R);
			TestEqual(TEXT("fast-path warning count"), R.FastPathWarnings.Num(), 0);
			TestEqual(TEXT("re-lower warning count"), R.RelowerWarnings.Num(), 0);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
