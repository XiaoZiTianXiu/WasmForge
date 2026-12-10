// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/DslParser.h"
#include "GraphDsl/GraphDslDiffPlanner.h"
#include "GraphDsl/GraphDslDomain.h"
#include "Tests/GraphDslTestFixture.h"
#include "Tests/TestDomain/GraphDslTestAsset.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

namespace DiffPlannerTest
{
	// Returns the opaque ID used for an existing test node.
	FString TestId(const TCHAR* Name)
	{
		return UGraphDslTestAsset::MakeInternalNodeId(Name);
	}

	// Recursively stamps bind forms because bind names are not stable node IDs.
	void StampBinds(FDslForm& Form)
	{
		if (Form.Head() == TEXT("bind") && Form.Items.Num() >= 2 && Form.Items[1].Kind == EDslFormKind::Symbol)
		{
			Form.InternalNodeId = UGraphDslTestAsset::MakeInternalNodeId(Form.Items[1].StringValue);
		}
		for (FDslForm& Item : Form.Items)
		{
			StampBinds(Item);
		}
	}

	// Parses forms and assigns the opaque IDs that a raised baseline would contain.
	TArray<FDslForm> ParseAnnotated(const TCHAR* Source)
	{
		TArray<FDslForm> Forms = GraphDslTest::ParseOk(Source);
		for (FDslForm& Form : Forms)
		{
			StampBinds(Form);
		}
		return Forms;
	}

	// Domain metadata without containers, wired like the reference test domain.
	FGraphDslDomainInfo HeadlessInfo()
	{
		FGraphDslDomainInfo Info;
		Info.DomainName = FName(TEXT("PlannerTest"));
		Info.bWireValueForms = true;
		return Info;
	}

	// Domain metadata for a dialect without wire forms.
	FGraphDslDomainInfo NoWireInfo()
	{
		FGraphDslDomainInfo Info;
		Info.DomainName = FName(TEXT("PlannerTestNoWire"));
		return Info;
	}

	// Domain metadata with one entry head.
	FGraphDslDomainInfo EntryInfo()
	{
		FGraphDslDomainInfo Info;
		Info.DomainName = FName(TEXT("PlannerTestEntry"));
		Info.ContainerHeads = { TEXT("fn") };
		Info.bWireValueForms = true;
		return Info;
	}

	// Treats mode and its subkeys as type-determining.
	bool ModeIsDetermining(const FString& NodeType, const FString& Key)
	{
		return Key == TEXT("mode") || Key.StartsWith(TEXT("mode."));
	}

	bool NoneDetermining(const FString&, const FString&) { return false; }

	// Counts deltas of one kind.
	int32 CountKind(const FGraphDslEditPlan& P, EGraphDslDeltaKind Kind)
	{
		int32 N = 0;
		for (const FGraphDslDelta& D : P.Deltas) { if (D.Kind == Kind) { ++N; } }
		return N;
	}

	const FGraphDslDelta* FirstOfKind(const FGraphDslEditPlan& P, EGraphDslDeltaKind Kind)
	{
		for (const FGraphDslDelta& D : P.Deltas) { if (D.Kind == Kind) { return &D; } }
		return nullptr;
	}
}

BEGIN_DEFINE_SPEC(FGraphDslPlannerSpec, "GraphDsl.Planner", GraphDslTest::Flags)
END_DEFINE_SPEC(FGraphDslPlannerSpec)

void FGraphDslPlannerSpec::Define()
{
	Describe(TEXT("NoChange"), [this]()
	{
		It(TEXT("emits no deltas and no fallback on identical input"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n(bind B (Sink))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n(bind B (Sink))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("no deltas"), P.Deltas.Num(), 0);
		});
	});

	Describe(TEXT("SetValue"), [this]()
	{
		It(TEXT("classifies a literal keyword change as SetValue with the new value"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 42))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::SetValue);
			if (D)
			{
				TestEqual(TEXT("node id A"), D->NodeId, DiffPlannerTest::TestId(TEXT("A")));
				TestEqual(TEXT("key value"), D->Key, FString(TEXT("value")));
				TestTrue(TEXT("new value is 42"), D->Form.Kind == EDslFormKind::Int && D->Form.IntValue == 42);
			}
		});
	});

	Describe(TEXT("ClearValue"), [this]()
	{
		It(TEXT("classifies a removed keyword as ClearValue"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1 :extra 2))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("one ClearValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ClearValue), 1);
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::ClearValue);
			if (D) { TestEqual(TEXT("cleared key"), D->Key, FString(TEXT("extra"))); }
		});
	});

	Describe(TEXT("DeterminingKey"), [this]()
	{
		It(TEXT("re-lowers when a determining key changes"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :mode fast))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :mode slow))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::ModeIsDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the key"), P.FallbackReason.Contains(TEXT("mode")));
		});

		It(TEXT("SetValues a non-determining key even when the type has determining keys"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 2))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::ModeIsDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
		});
	});

	Describe(TEXT("CreateNode"), [this]()
	{
		It(TEXT("emits CreateNode for a new bind, and a Connect for its reference arg"), [this]()
		{
			// Node creation carries literals only; its reference becomes a separate connection.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n(bind C (Filter :input A))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("one CreateNode"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::CreateNode), 1);
			TestEqual(TEXT("one Connect"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Connect), 1);
			const FGraphDslDelta* Create = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::CreateNode);
			const FGraphDslDelta* Conn = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::Connect);
			if (Create)
			{
				TestEqual(TEXT("new bind is C"), Create->BindName, FString(TEXT("C")));
				// References must not reach a domain as create-time literals.
				bool bHasRefArg = false;
				for (const FDslForm& Item : Create->Form.Items)
				{
					if (Item.Kind == EDslFormKind::Symbol && Item.StringValue == TEXT(":input")) { bHasRefArg = true; }
				}
				TestFalse(TEXT("ref arg stripped from create form"), bHasRefArg);
			}
			if (Conn)
			{
				// Existing nodes use IDs; newly created nodes use names until application.
				TestEqual(TEXT("connect source is A's id"), Conn->Src.Value, DiffPlannerTest::TestId(TEXT("A")));
				TestEqual(TEXT("connect dest is created name C"), Conn->Dst.Value, FString(TEXT("C")));
				TestEqual(TEXT("dest pin is the key name"), Conn->DstPin, FString(TEXT("input")));
			}
		});
	});

	Describe(TEXT("DeleteNode"), [this]()
	{
		It(TEXT("emits DeleteNode for a removed bind"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("one DeleteNode"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::DeleteNode), 1);
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::DeleteNode);
			if (D) { TestEqual(TEXT("deletes B"), D->NodeId, DiffPlannerTest::TestId(TEXT("B"))); }
		});
	});

	Describe(TEXT("RenameNode"), [this]()
	{
		It(TEXT("detects a rename when a removed and added bind have equal node forms"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind Old (Source :value 1))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind New (Source :value 1))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("one RenameNode"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::RenameNode), 1);
			TestEqual(TEXT("no create"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::CreateNode), 0);
			TestEqual(TEXT("no delete"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::DeleteNode), 0);
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::RenameNode);
			if (D)
			{
				TestEqual(TEXT("old id"), D->NodeId, DiffPlannerTest::TestId(TEXT("Old")));
				TestEqual(TEXT("new name"), D->BindName, FString(TEXT("New")));
			}
		});

		It(TEXT("escalates a position change riding on a rename"), [this]()
		{
			// A position change accompanying a rename cannot be represented by rename matching alone.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :!pos [0 0]))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind B (Source :!pos [100 100]))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, /*bBaselineHadPositions*/ true);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the position"), P.FallbackReason.Contains(TEXT("position")));
		});

		It(TEXT("a rename with an unchanged position stays a rename"), [this]()
		{
			/** The annotated baseline always carries :!pos; its mere absence from the new text is
			 * the display convention, not a change, so a plain rename keeps the fast path. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :!pos [0 0]))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind B (Source))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, /*bBaselineHadPositions*/ false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("one RenameNode"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::RenameNode), 1);
		});

		It(TEXT("treats a rename with a changed node form as delete + create, not a rename"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind Old (Source :value 1))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind New (Source :value 2))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestEqual(TEXT("no rename"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::RenameNode), 0);
			TestEqual(TEXT("one create"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::CreateNode), 1);
			TestEqual(TEXT("one delete"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::DeleteNode), 1);
		});
	});

	Describe(TEXT("Wires"), [this]()
	{
		It(TEXT("diffs a wire list's membership into Disconnect and Connect deltas"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind C (Source))\n(bind D (Source))\n(bind B (Sink :in (wire A C)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind C (Source))\n(bind D (Source))\n(bind B (Sink :in (wire A D)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("one Disconnect"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Disconnect), 1);
			TestEqual(TEXT("one Connect"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Connect), 1);
			const FGraphDslDelta* Dis = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::Disconnect);
			if (Dis)
			{
				TestEqual(TEXT("disconnect source is C's id"), Dis->Src.Value, DiffPlannerTest::TestId(TEXT("C")));
				TestEqual(TEXT("disconnect dst pin"), Dis->DstPin, FString(TEXT("in")));
			}
			const FGraphDslDelta* C = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::Connect);
			if (C)
			{
				TestEqual(TEXT("connect source is D's id"), C->Src.Value, DiffPlannerTest::TestId(TEXT("D")));
				TestEqual(TEXT("connect dst pin"), C->DstPin, FString(TEXT("in")));
			}
		});

		It(TEXT("escalates a pin changing between a bare reference and a wire list"), [this]()
		{
			// A dialect may read the two spellings differently on one key (value vs override pin).
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind C (Source))\n(bind B (Sink :in A))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind C (Source))\n(bind B (Sink :in (wire A C)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("fallback"), P.bFullReLower);
			TestTrue(TEXT("reason names the spelling"), P.FallbackReason.Contains(TEXT("between a bare reference and a wire list")));
		});

		It(TEXT("adds a trailing wire source granularly"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind C (Source))\n(bind B (Sink :in (wire A)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind C (Source))\n(bind B (Sink :in (wire A C)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("no Disconnect"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Disconnect), 0);
			TestEqual(TEXT("one Connect"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Connect), 1);
		});

		It(TEXT("escalates a membership change whose addition does not trail"), [this]()
		{
			// Granular connects append, so a new source anywhere but the tail cannot apply.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind C (Source))\n(bind D (Source))\n(bind B (Sink :in (wire A C)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind C (Source))\n(bind D (Source))\n(bind B (Sink :in (wire D A)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("fallback"), P.bFullReLower);
			TestTrue(TEXT("reason names the order"), P.FallbackReason.Contains(TEXT("source order")));
		});

		It(TEXT("escalates an order-only change of a wire list"), [this]()
		{
			// Fan-in order is the pin's wiring order; granular connects can only append.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind C (Source))\n(bind B (Sink :in (wire A C)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind C (Source))\n(bind B (Sink :in (wire C A)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("fallback"), P.bFullReLower);
			TestTrue(TEXT("reason names the order"), P.FallbackReason.Contains(TEXT("source order")));
		});

		It(TEXT("a literal and a wire list under one key diff independently"), [this]()
		{
			// The property/override-pin pair: same keyword, one stored value, one edge list.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink :in \"x\" :in (wire A)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink :in \"y\" :in (wire A)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
			TestEqual(TEXT("no edge churn"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Disconnect) + DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Connect), 0);
		});

		It(TEXT("escalates a repeated source within one wire list"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink :in A))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink :in (wire A A)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("fallback"), P.bFullReLower);
		});

		It(TEXT("escalates a wire list naming an unknown source"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink :in A))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink :in (wire Ghost)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("fallback"), P.bFullReLower);
		});

		It(TEXT("an unchanged wire list naming non-bind sources stays granular; changing it escalates"), [this]()
		{
			/** Parameter, input-pin, and reroute sources cannot resolve to node IDs, so their wire
			 * lists compare verbatim without making an unchanged bind unclassifiable. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind B (Sink :v 1 :in (wire P)))\n"));
			TArray<FDslForm> Unchanged = DiffPlannerTest::ParseAnnotated(TEXT("(bind B (Sink :v 2 :in (wire P)))\n"));
			FGraphDslEditPlan Granular = Plan(Base, Unchanged, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), Granular.bFullReLower);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(Granular, EGraphDslDeltaKind::SetValue), 1);
			TestEqual(TEXT("no edge deltas"), DiffPlannerTest::CountKind(Granular, EGraphDslDeltaKind::Connect) + DiffPlannerTest::CountKind(Granular, EGraphDslDeltaKind::Disconnect), 0);

			TArray<FDslForm> Changed = DiffPlannerTest::ParseAnnotated(TEXT("(bind B (Sink :v 1 :in (wire Q)))\n"));
			FGraphDslEditPlan Escalated = Plan(Base, Changed, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("fallback"), Escalated.bFullReLower);
			TestTrue(TEXT("reason names the non-bind sources"), Escalated.FallbackReason.Contains(TEXT("sources other than binds")));
		});

		It(TEXT("an unchanged wire list naming a graph-owned source stays granular; changing it escalates"), [this]()
		{
			/** A graph-owned source requires a full rebuild to resolve, so the wire list
			 * compares verbatim rather than becoming edges. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind B (Sink :v 1 :in (wire `P`)))\n"));
			TArray<FDslForm> Unchanged = DiffPlannerTest::ParseAnnotated(TEXT("(bind B (Sink :v 2 :in (wire `P`)))\n"));
			FGraphDslEditPlan Granular = Plan(Base, Unchanged, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), Granular.bFullReLower);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(Granular, EGraphDslDeltaKind::SetValue), 1);
			TestEqual(TEXT("no edge deltas"), DiffPlannerTest::CountKind(Granular, EGraphDslDeltaKind::Connect) + DiffPlannerTest::CountKind(Granular, EGraphDslDeltaKind::Disconnect), 0);

			TArray<FDslForm> Changed = DiffPlannerTest::ParseAnnotated(TEXT("(bind B (Sink :v 1 :in (wire `Q`)))\n"));
			FGraphDslEditPlan Escalated = Plan(Base, Changed, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("fallback"), Escalated.bFullReLower);
			TestTrue(TEXT("reason names the non-bind sources"), Escalated.FallbackReason.Contains(TEXT("sources other than binds")));
		});

		It(TEXT("escalates a wire list for a dialect without wire forms"), [this]()
		{
			// A dialect without wire forms may interpret (wire ...) differently or reject it.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink :in A))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink :in (wire A)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::NoWireInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("fallback"), P.bFullReLower);
		});
	});

	Describe(TEXT("SetPosition"), [this]()
	{
		It(TEXT("classifies a :!pos change as SetPosition"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :!pos [0 0]))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :!pos [100 50]))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, /*bBaselineHadPositions*/ true);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("one SetPosition"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetPosition), 1);
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::SetPosition);
			if (D)
			{
				TestEqual(TEXT("x"), D->Position.X, 100);
				TestEqual(TEXT("y"), D->Position.Y, 50);
			}
		});

		It(TEXT("does not treat a position missing when the baseline had none as a delta"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, /*bBaselineHadPositions*/ false);
			TestEqual(TEXT("no SetPosition"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetPosition), 0);
			TestEqual(TEXT("no deltas"), P.Deltas.Num(), 0);
		});

		It(TEXT("rounds float :!pos slots like a full Lower would"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :!pos [0 0]))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :!pos [100.5 200]))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, /*bBaselineHadPositions*/ true);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::SetPosition);
			if (TestNotNull(TEXT("one SetPosition"), D))
			{
				TestEqual(TEXT("x rounded"), D->Position.X, 101);
				TestEqual(TEXT("y"), D->Position.Y, 200);
			}
		});

		It(TEXT("re-lowers a malformed :!pos rather than pin at a half-parsed spot"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :!pos [0 0]))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :!pos [oops 200]))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, /*bBaselineHadPositions*/ true);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});

		It(TEXT("re-lowers a duplicated :!pos rather than diff one occurrence"), [this]()
		{
			// Duplicate positions cannot be represented by the planner's single-value map.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :!pos [0 0]))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :!pos [0 0] :!pos [5 5]))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, /*bBaselineHadPositions*/ true);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});

		It(TEXT("re-lowers a duplicated :!pos under comment groups (never diffable)"), [this]()
		{
			// Classification must still escalate when the box guard cannot trust duplicate positions.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("; box\n(bind A (Source :!pos [0 400]))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("; box\n(bind A (Source :!pos [0 400] :!pos [0 900]))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, /*bBaselineHadPositions*/ true);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the unclassifiable arg"), P.FallbackReason.Contains(TEXT("unclassifiable arg")));
			TestEqual(TEXT("no reconcile survives the escalation"), P.Reconciles.Num(), 0);
		});

		It(TEXT("re-lowers a duplicated :!pos riding on a rename"), [this]()
		{
			// Rename matching must not hide duplicate position metadata.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :!pos [0 0]))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind B (Source :!pos [0 0] :!pos [5 5]))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, /*bBaselineHadPositions*/ true);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the duplicate"), P.FallbackReason.Contains(TEXT("duplicates :!pos")));
		});
	});

	Describe(TEXT("SetNote"), [this]()
	{
		It(TEXT("classifies a trailing-note change as SetNote"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source)) ; old\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source)) ; new\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("one SetNote"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetNote), 1);
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::SetNote);
			if (D) { TestEqual(TEXT("note text"), D->Text, FString(TEXT("new"))); }
		});

		It(TEXT("delivers a multi-line note DECODED in the delta"), [this]()
		{
			/** SetNote receives decoded text; the \n escape exists only in the
			 * comment payload (Refs::DecodeNoteText, applied by ClassifyNode). */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source)) ; old\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source)) ; line1\\nline2\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::SetNote);
			if (D) { TestEqual(TEXT("decoded text"), D->Text, FString(TEXT("line1\nline2"))); }
		});

		It(TEXT("escalates an authored :!note pair as unknown metadata"), [this]()
		{
			/** Notes use trailing ';' comments. A full rebuild treats an authored :!note pair as
			 * unknown metadata, so the incremental planner must not consume it. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source)) ; old\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :!note \"new\"))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});
	});

	Describe(TEXT("SetNotePinned"), [this]()
	{
		It(TEXT("classifies a :!pinned change as SetNotePinned"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :!pinned true))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("one SetNotePinned"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetNotePinned), 1);
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::SetNotePinned);
			if (D) { TestTrue(TEXT("pinned true"), D->bPinned); }
		});

		It(TEXT("does not treat an absent :!pinned as a delta on either side"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestEqual(TEXT("no SetNotePinned"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetNotePinned), 0);
			TestEqual(TEXT("no deltas"), P.Deltas.Num(), 0);
		});

		It(TEXT("treats an explicit :!pinned false the same as absent"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :!pinned false))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestEqual(TEXT("no SetNotePinned"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetNotePinned), 0);
		});

		It(TEXT("re-lowers a malformed :!pinned rather than guess its value"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :!pinned oops))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});

		It(TEXT("re-lowers a duplicated :!pinned rather than diff one occurrence"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :!pinned true :!pinned false))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});

		It(TEXT("re-lowers a duplicated :!pinned riding on a rename"), [this]()
		{
			// Rename matching must not hide duplicate pinned metadata, the same way it must not for :!pos.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind B (Source :!pinned true :!pinned false))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the duplicate"), P.FallbackReason.Contains(TEXT("duplicates :!pinned")));
		});

		It(TEXT("escalates a :!pinned change riding on a rename"), [this]()
		{
			// The survivor loop does not visit renamed binds, so this is the only place it is caught.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind B (Source :!pinned true))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the rename"), P.FallbackReason.Contains(TEXT("changed :!pinned across a rename")));
		});
	});

	Describe(TEXT("Comments"), [this]()
	{
		// Box edits use ordinary deltas followed by full box reconciliation.
		It(TEXT("plans a reconcile when an own-line comment group is added above a bind"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("; box\n(bind A (Source))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("no deltas"), P.Deltas.Num(), 0);
			TestEqual(TEXT("one reconcile"), P.Reconciles.Num(), 1);
			if (P.Reconciles.Num() == 1)
			{
				TestEqual(TEXT("head-less entry is empty"), P.Reconciles[0].Entry, FString());
				TestTrue(TEXT("reason names the header"), P.Reconciles[0].Reason.Contains(TEXT("own-line comment")));
				const FGraphDslNodeRef* Ref = P.Reconciles[0].BindRefs.Find(TEXT("A"));
				TestTrue(TEXT("A resolves to its baseline id"),
					Ref != nullptr && !Ref->bIsCreatedName && Ref->Value == DiffPlannerTest::TestId(TEXT("A")));
			}
		});

		It(TEXT("keeps a position change granular under comment groups and flags the reconcile"), [this]()
		{
			// Position changes require reconciliation because box membership is geometric.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :!pos [0 0]))\n; box\n(bind B (Sink :!pos [0 400]))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :!pos [0 0]))\n; box\n(bind B (Sink :!pos [0 900]))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, /*bBaselineHadPositions*/ true);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("one SetPosition"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetPosition), 1);
			TestEqual(TEXT("one reconcile"), P.Reconciles.Num(), 1);
			if (P.Reconciles.Num() == 1)
			{
				TestTrue(TEXT("reason names geometric membership"), P.Reconciles[0].Reason.Contains(TEXT("geometric")));
			}
		});

		It(TEXT("re-lowers a bind created ahead of surviving binds under comment groups"), [this]()
		{
			// Mid-run creation would diverge from rebuild order because granular creates append.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("; box\n(bind A (Source))\n(bind B (Sink))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("; box\n(bind A (Source))\n(bind C (Filter))\n(bind B (Sink))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the creation order"), P.FallbackReason.Contains(TEXT("created ahead of surviving binds")));
			TestEqual(TEXT("no reconcile survives the escalation"), P.Reconciles.Num(), 0);
		});

		It(TEXT("keeps a structural change granular under comment groups and flags the reconcile"), [this]()
		{
			// Tail creation preserves rebuild order and can be reconciled granularly.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("; box\n(bind A (Source))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("; box\n(bind A (Source))\n(bind B (Sink))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("one CreateNode"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::CreateNode), 1);
			TestEqual(TEXT("one reconcile"), P.Reconciles.Num(), 1);
			if (P.Reconciles.Num() == 1)
			{
				TestTrue(TEXT("reason names positional membership"), P.Reconciles[0].Reason.Contains(TEXT("own-line comment groups")));
				const FGraphDslNodeRef* Created = P.Reconciles[0].BindRefs.Find(TEXT("B"));
				TestTrue(TEXT("the created bind rides as a created-name ref"),
					Created != nullptr && Created->bIsCreatedName && Created->Value == TEXT("B"));
			}
		});

		It(TEXT("plans a rename plus a reconcile for a comment-group change riding on it"), [this]()
		{
			// Rename matching ignores comments, so box headers need a separate guard.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("; old\n(bind A (Source))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("; new\n(bind B (Source))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("one RenameNode"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::RenameNode), 1);
			TestEqual(TEXT("one reconcile"), P.Reconciles.Num(), 1);
			if (P.Reconciles.Num() == 1)
			{
				const FGraphDslNodeRef* Ref = P.Reconciles[0].BindRefs.Find(TEXT("B"));
				TestTrue(TEXT("the renamed bind resolves to its baseline id"),
					Ref != nullptr && !Ref->bIsCreatedName && Ref->Value == DiffPlannerTest::TestId(TEXT("A")));
			}
		});

		It(TEXT("escalates a note change riding on a rename"), [this]()
		{
			// Rename matching ignores comments, so notes need a separate guard.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source)) ; x\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind B (Source)) ; y\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the rename"), P.FallbackReason.Contains(TEXT("across a rename")));
		});

		It(TEXT("escalates a comment change on an entry signature form to a ReLowerEntry"), [this]()
		{
			// Signature comments may head body runs despite being ignored by form equality.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P)) (bind A (Source)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo\n  ; box\n  (params (P))\n  (bind A (Source)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("one ReLowerEntry"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ReLowerEntry), 1);
		});

				It(TEXT("treats a (comment ...) form as an unclassifiable statement"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(comment C1 \"hello\")\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the form"), P.FallbackReason.Contains(TEXT("unclassifiable")));
		});

	});

	Describe(TEXT("Sugar"), [this]()
	{
		It(TEXT("escalates instead of baking a name that resolves to nothing"), [this]()
		{
			/** `Some Param` is an external name, not a local bind or literal. The planner must rebuild
			 * so the domain can resolve it. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value `Some Param`))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestEqual(TEXT("no SetValue baking the name"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 0);
		});

		It(TEXT("escalates a name that spells a bind rather than wiring it to that bind"), [this]()
		{
			/** An external name remains distinct from a same-spelled local bind. The planner rebuilds
			 * instead of interpreting it as either an edge or a literal. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink :Target `A`))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestEqual(TEXT("no Connect"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Connect), 0);
			TestEqual(TEXT("no SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 0);
		});

		It(TEXT("escalates a name in positional, dotted, and wire position alike"), [this]()
		{
			// External names require a rebuild in every slot that can hold a reference.
			const TCHAR* Cases[] = {
				TEXT("(bind A (Source))\n(bind B (Sink `A`))\n"),
				TEXT("(bind A (Source))\n(bind B (Sink :Target `A.Out`))\n"),
				TEXT("(bind A (Source))\n(bind B (Sink :Target (wire `A`)))\n"),
				TEXT("(bind A (Source))\n(bind B (Sink :Target (wire A `A`)))\n"),
			};
			const TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink))\n"));
			for (const TCHAR* Case : Cases)
			{
				TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(Case);
				FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
				TestTrue(*FString::Printf(TEXT("full re-lower for: %s"), Case), P.bFullReLower);
				TestEqual(*FString::Printf(TEXT("no Connect for: %s"), Case),
					DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Connect), 0);
				TestEqual(*FString::Printf(TEXT("no SetValue for: %s"), Case),
					DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 0);
			}
		});

		It(TEXT("stays granular when an unchanged external name sits beside an edited key"), [this]()
		{
			/** An unchanged external name remains opaque, allowing a granular SetValue on another
			 * key of the same bind. */
			{
				TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink `A` :value 2))\n"));
				TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink `A` :value 3))\n"));
				FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
				TestFalse(TEXT("no full re-lower (positional)"), P.bFullReLower);
				TestEqual(TEXT("one SetValue (positional)"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
			}
			{
				TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink :Target `A` :value 2))\n"));
				TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink :Target `A` :value 3))\n"));
				FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
				TestFalse(TEXT("no full re-lower (keyword)"), P.bFullReLower);
				TestEqual(TEXT("one SetValue (keyword)"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
			}
		});

		It(TEXT("escalates an unchanged external name that spells a removed bind"), [this]()
		{
			/** An external name remains opaque only while it is resolvable. If it names a bind removed
			 * by the edit, it becomes a dangling reference. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink `A`))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind B (Sink `A`))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});

		It(TEXT("escalates when the external name itself changes, positional or keyword"), [this]()
		{
			/** Changing an opaque graph-owned reference requires a full rebuild; edits to unrelated
			 * keys do not. */
			{
				TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind C (Source))\n(bind B (Sink `A`))\n"));
				TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind C (Source))\n(bind B (Sink `C`))\n"));
				FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
				TestTrue(TEXT("full re-lower (positional)"), P.bFullReLower);
			}
			{
				TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind C (Source))\n(bind B (Sink :Target `A`))\n"));
				TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind C (Source))\n(bind B (Sink :Target `C`))\n"));
				FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
				TestTrue(TEXT("full re-lower (keyword)"), P.bFullReLower);
			}
		});

		It(TEXT("escalates a name nested inside an otherwise bakeable value form"), [this]()
		{
			/** A declared value form is bakeable only when all nested values are literals; an external
			 * name requires graph lookup. */
			FGraphDslDomainInfo Info = DiffPlannerTest::HeadlessInfo();
			Info.ValueFormHeads = { TEXT("struct") };
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value (struct :f 1)))\n"));
			TArray<FDslForm> Named = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value (struct :f `Some Param`)))\n"));
			FGraphDslEditPlan P = Plan(Base, Named, Info, DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestEqual(TEXT("no SetValue baking the value form"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 0);

			// An external keyword labels its field and is not a value reference.
			TArray<FDslForm> Keyed = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value (struct :`My Field` 2)))\n"));
			FGraphDslEditPlan Q = Plan(Base, Keyed, Info, DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), Q.bFullReLower);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(Q, EGraphDslDeltaKind::SetValue), 1);
		});

		It(TEXT("bakes a bare symbol value as a literal"), [this]()
		{
			// A bare word that matches no local bind is a literal pin value.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value SomeWord))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::SetValue);
			if (D)
			{
				TestTrue(TEXT("value is the symbol"), D->Form.Kind == EDslFormKind::Symbol);
				TestEqual(TEXT("value text"), D->Form.StringValue, FString(TEXT("SomeWord")));
			}
		});

		It(TEXT("classifies a scope-symbol-free list value as a baked SetValue"), [this]()
		{
			// Declared compound literals remain granular when they contain no bind references.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value (0 0 50)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value (0 0 100)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::SetValue);
			if (D)
			{
				TestTrue(TEXT("value is the list form"), D->Form.Kind == EDslFormKind::List);
			}
		});

		It(TEXT("re-lowers any symbol-headed list value not declared a value form"), [this]()
		{
			// Undeclared list heads may be calls and therefore escalate.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value (merge 1 2)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});

		It(TEXT("bakes a declared value-form head, exact and prefix"), [this]()
		{
			FGraphDslDomainInfo Info = DiffPlannerTest::HeadlessInfo();
			Info.ValueFormHeads = { TEXT("struct"), TEXT("class:") };
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value (struct :f 1) :obj (class:/Script/P.C :g 2)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value (struct :f 3) :obj (class:/Script/P.C :g 2)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, Info, DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
		});

		It(TEXT("re-lowers when a list value mentions an in-scope bind"), [this]()
		{
			/** A tuple-shaped list (empty head, so it passes the head rule) mentioning B (a bind)
			 * cannot be trusted as a literal. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n(bind B (Sink))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value (1 B 2)))\n(bind B (Sink))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});

		It(TEXT("re-lowers a positional arg placed after a keyword"), [this]()
		{
			/** The full-rebuild grammar rejects positional arguments after keywords. The planner
			 * must therefore rebuild rather than accept this as an incremental edit. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n(bind B (Sink))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1 B))\n(bind B (Sink))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});

		It(TEXT("re-lowers when a top-level non-bind statement changes"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(loop 3)\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(loop 5)\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});
	});

	Describe(TEXT("ExactShapes"), [this]()
	{
		// Partial shape recognition could silently ignore content understood by full Lower.
		It(TEXT("escalates a top-level connect form as unclassifiable"), [this]()
		{
			// The connect head left the grammar; edges spell inline on their consumer.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink))\n(connect A out B in)\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the form"), P.FallbackReason.Contains(TEXT("unclassifiable")));
		});

		It(TEXT("escalates junk after a bind's node form"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1) junk)\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the bind"), P.FallbackReason.Contains(TEXT("malformed")));
		});

		It(TEXT("escalates a case-variant bind head instead of classifying it"), [this]()
		{
			/** FString == is case-insensitive, but DSL heads are not. The planner must not classify
			 * '(BIND ...)' as a bind when the domain may reject it. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(BIND A (Source))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the form"), P.FallbackReason.Contains(TEXT("unclassifiable")));
		});
	});

	Describe(TEXT("Statements"), [this]()
	{
		// Opaque statements pass only when unchanged and unaffected by bind lifecycle changes.
		auto StatementInfo = []()
		{
			FGraphDslDomainInfo Info = DiffPlannerTest::HeadlessInfo();
			Info.StatementHeads = { TEXT("output"), TEXT("reroute") };
			return Info;
		};

		It(TEXT("passes an unchanged statement through and keeps the edit granular"), [this, StatementInfo]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n(output Out A)\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 2))\n(output Out A)\n"));
			FGraphDslEditPlan P = Plan(Base, New, StatementInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
		});

		It(TEXT("escalates when a statement's content changes"), [this, StatementInfo]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink))\n(output Out A)\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink))\n(output Out B)\n"));
			FGraphDslEditPlan P = Plan(Base, New, StatementInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the statement"), P.FallbackReason.Contains(TEXT("statement")));
		});

		It(TEXT("escalates when a statement is added or removed"), [this, StatementInfo]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(output Out A)\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n"));
			FGraphDslEditPlan P = Plan(Base, New, StatementInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});

		It(TEXT("escalates a delete of a bind an unchanged statement mentions"), [this, StatementInfo]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink))\n(output Out A)\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind B (Sink))\n(output Out A)\n"));
			FGraphDslEditPlan P = Plan(Base, New, StatementInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the bind"), P.FallbackReason.Contains(TEXT("'A'")));
		});

		It(TEXT("escalates a rename of a bind an unchanged statement mentions"), [this, StatementInfo]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(output Out A)\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind C (Source))\n(output Out A)\n"));
			FGraphDslEditPlan P = Plan(Base, New, StatementInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});

		It(TEXT("escalates a create of a bind an unchanged statement mentions"), [this, StatementInfo]()
		{
			// A new bind may capture a symbol that previously resolved outside the bind scope.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(output Out R)\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind R (Sink))\n(output Out R)\n"));
			FGraphDslEditPlan P = Plan(Base, New, StatementInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});

		It(TEXT("a value edit beside unchanged statements and other deltas stays granular"), [this, StatementInfo]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n(bind B (Sink A))\n(reroute R A)\n(output Out B)\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 2))\n(bind B (Sink A.aux))\n(reroute R A)\n(output Out B)\n"));
			FGraphDslEditPlan P = Plan(Base, New, StatementInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
			TestEqual(TEXT("one Disconnect"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Disconnect), 1);
			TestEqual(TEXT("one Connect"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Connect), 1);
		});

		It(TEXT("a changed statement placed before the first bind still escalates (never signature)"), [this, StatementInfo]()
		{
			/** BodyStart stops at statement heads, so a statement ahead of the binds cannot slip
			 * into the signature compare and bypass the statement guards. */
			FGraphDslDomainInfo Info;
			Info.DomainName = FName(TEXT("PlannerTestEntryStatements"));
			Info.ContainerHeads = { TEXT("fn") };
			Info.StatementHeads = { TEXT("output") };
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (output Out A) (bind A (Source)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (output Out2 A) (bind A (Source)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, Info, DiffPlannerTest::NoneDetermining, false);
			/** An entry-body failure rebuilds only that entry. The delta's Text carries the reason,
			 * rather than the plan's FallbackReason. */
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::ReLowerEntry);
			if (TestNotNull(TEXT("one ReLowerEntry"), D))
			{
				TestTrue(TEXT("statement guard fired, not the signature compare"),
					D->Text.Contains(TEXT("statement")));
			}
		});

		It(TEXT("plans a reconcile for a leading-comment change nested inside a statement form"), [this, StatementInfo]()
		{
			// Statement content is opaque, but leading comments are box headers handled by reconciliation.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(output Out\n\t; tag\n\tA)\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(output Out\n\t; retagged\n\tA)\n"));
			FGraphDslEditPlan P = Plan(Base, New, StatementInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("no deltas"), P.Deltas.Num(), 0);
			TestEqual(TEXT("one reconcile"), P.Reconciles.Num(), 1);
			if (P.Reconciles.Num() == 1)
			{
				TestTrue(TEXT("reason names the statement header"), P.Reconciles[0].Reason.Contains(TEXT("statement")));
			}
		});

		It(TEXT("still escalates a trailing-comment change nested inside a statement form"), [this, StatementInfo]()
		{
			/** A trailing comment inside an opaque statement is a node note that the planner cannot
			 * attribute (statements carry no ids), so it stays an escalation. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(output Out A) ; note\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(output Out A) ; renoted\n"));
			FGraphDslEditPlan P = Plan(Base, New, StatementInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the statement"), P.FallbackReason.Contains(TEXT("statement")));
		});

		It(TEXT("plans a reconcile for a statement carrying a comment header that moves across binds"), [this, StatementInfo]()
		{
			/** The header wraps the bind run following its form. Moving only the header produces no
			 * delta, so reconciliation redraws the boxes to the new run
			 * boundaries. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n; box\n(output Out A)\n(bind B (Sink))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink))\n; box\n(output Out A)\n"));
			FGraphDslEditPlan P = Plan(Base, New, StatementInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("no deltas"), P.Deltas.Num(), 0);
			TestEqual(TEXT("one reconcile"), P.Reconciles.Num(), 1);
			if (P.Reconciles.Num() == 1)
			{
				TestTrue(TEXT("reason names the move"), P.Reconciles[0].Reason.Contains(TEXT("moved")));
			}
		});
	});

	Describe(TEXT("PerEntryEscalation"), [this]()
	{
		// Entry-local ambiguity rebuilds only that entry; top-level ambiguity rebuilds the document.
		It(TEXT("keeps one entry granular while another escalates"), [this]()
		{
			/** Bar's changed positional string literal cannot be classified granularly, so Bar is
			 * rebuilt while Foo's keyword change remains a SetValue operation. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source :value 1)))\n(fn Bar (bind B (Sink \"x\")))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source :value 2)))\n(fn Bar (bind B (Sink \"y\")))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no whole-plan escalation"), P.bFullReLower);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
			const FGraphDslDelta* R = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::ReLowerEntry);
			if (TestNotNull(TEXT("one ReLowerEntry"), R))
			{
				TestEqual(TEXT("the escalated entry is Bar"), R->Entry, FString(TEXT("Bar")));
				TestTrue(TEXT("the delta carries the reason"), R->Text.Contains(TEXT("unclassifiable")));
			}
		});

		It(TEXT("emits nothing for an untouched entry holding unclassifiable content"), [this]()
		{
			/** Bar is byte-identical on both sides, so its unclassifiable positional value is never
			 * examined and does not force an unnecessary rebuild. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source :value 1)))\n(fn Bar (bind B (Sink \"x\")))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source :value 2)))\n(fn Bar (bind B (Sink \"x\")))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no whole-plan escalation"), P.bFullReLower);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
			TestEqual(TEXT("no ReLowerEntry"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ReLowerEntry), 0);
		});

		It(TEXT("short-circuits an untouched entry whose annotated baseline carries :!pos"), [this]()
		{
			// Hidden baseline positions must not make an untouched sibling appear edited.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source :value 1)))\n(fn Bar (bind B (Sink \"x\" :!pos [100 50])))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source :value 2)))\n(fn Bar (bind B (Sink \"x\")))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, /*bBaselineHadPositions*/ false);
			TestFalse(TEXT("no whole-plan escalation"), P.bFullReLower);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
			TestEqual(TEXT("no ReLowerEntry"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ReLowerEntry), 0);
		});

		It(TEXT("an authored :!pos still defeats the display-compare and diffs"), [this]()
		{
			/** The stripped comparison removes only the baseline's annotated :!pos; an edited-side
			 * :!pos the user authored makes the entry differ, and the survivor diff turns it
			 * into a SetPosition against the annotated baseline value. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source :value 1 :!pos [100 50])))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source :value 1 :!pos [5 5])))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, /*bBaselineHadPositions*/ false);
			TestFalse(TEXT("no whole-plan escalation"), P.bFullReLower);
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::SetPosition);
			if (TestNotNull(TEXT("one SetPosition"), D))
			{
				TestEqual(TEXT("x"), D->Position.X, 5);
				TestEqual(TEXT("y"), D->Position.Y, 5);
			}
		});

		It(TEXT("carries a determining-key reason on the entry's delta"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source :mode fast)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source :mode slow)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::ModeIsDetermining, false);
			TestFalse(TEXT("no whole-plan escalation"), P.bFullReLower);
			const FGraphDslDelta* R = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::ReLowerEntry);
			if (TestNotNull(TEXT("one ReLowerEntry"), R))
			{
				TestTrue(TEXT("the delta names the key"), R->Text.Contains(TEXT("determining key 'mode'")));
			}
		});

		It(TEXT("re-lowers a changed entry whose baseline shares a node with a sibling"), [this]()
		{
			// A node ID shared across entries cannot be mutated entry-locally.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source :value 1)))\n(fn Bar (bind A (Sink)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source :value 2)))\n(fn Bar (bind A (Sink)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no whole-plan escalation"), P.bFullReLower);
			TestEqual(TEXT("no SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 0);
			const FGraphDslDelta* R = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::ReLowerEntry);
			if (TestNotNull(TEXT("one ReLowerEntry"), R))
			{
				TestEqual(TEXT("the escalated entry is Foo"), R->Entry, FString(TEXT("Foo")));
				TestTrue(TEXT("the reason names the sharing"), R->Text.Contains(TEXT("shares a node")));
			}
		});

		It(TEXT("escalates an all-digit keyword key as sugar"), [this]()
		{
			/** ':0 5' binds by name in full Lower but is indistinguishable from positional
			 * index 0 to a granular op, so it can never be diffed. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source :0 5)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestEqual(TEXT("no SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 0);
			const FGraphDslDelta* R = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::ReLowerEntry);
			if (TestNotNull(TEXT("one ReLowerEntry"), R))
			{
				TestTrue(TEXT("classified as unclassifiable"), R->Text.Contains(TEXT("unclassifiable")));
			}
		});

		It(TEXT("PARAMS in a case-variant spelling escalates instead of diffing param defaults"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type Double :default 0.25)) (bind A (Source)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (PARAMS (P :type Double :default 0.75)) (bind A (Source)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestEqual(TEXT("no SetParamDefault"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetParamDefault), 0);
			TestEqual(TEXT("one ReLowerEntry"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ReLowerEntry), 1);
		});
	});

	Describe(TEXT("ExecStatementBodies"), [this]()
	{
		// Exec bodies combine exact binds with ordered opaque statements.
		auto ExecInfo = []()
		{
			FGraphDslDomainInfo Info;
			Info.DomainName = FName(TEXT("PlannerTestExec"));
			Info.ContainerHeads = { TEXT("event"), TEXT("fn") };
			Info.bExecStatementBodies = true;
			return Info;
		};

		It(TEXT("passes unknown-head statements through and keeps a bind tweak granular"), [this, ExecInfo]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(event E (PrintString \"hi\") (bind A (Source :value 1)) (PrintString A))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(event E (PrintString \"hi\") (bind A (Source :value 2)) (PrintString A))\n"));
			FGraphDslEditPlan P = Plan(Base, New, ExecInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no whole-plan escalation"), P.bFullReLower);
			TestEqual(TEXT("no ReLowerEntry"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ReLowerEntry), 0);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
		});

		It(TEXT("statements compare as displayed: an annotated :!pos nested in one does not escalate"), [this, ExecInfo]()
		{
			// Hidden positions on nested binds must not make an untouched statement differ.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(event E (bind A (Source :value 1)) (If c (bind X (Sink :!pos [10 20])) (PrintString X)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(event E (bind A (Source :value 2)) (If c (bind X (Sink)) (PrintString X)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, ExecInfo(), DiffPlannerTest::NoneDetermining, /*bBaselineHadPositions*/ false);
			TestFalse(TEXT("no whole-plan escalation"), P.bFullReLower);
			TestEqual(TEXT("no ReLowerEntry"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ReLowerEntry), 0);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);

			TArray<FDslForm> Authored = DiffPlannerTest::ParseAnnotated(TEXT("(event E (bind A (Source :value 1)) (If c (bind X (Sink :!pos [5 5])) (PrintString X)))\n"));
			FGraphDslEditPlan P2 = Plan(Base, Authored, ExecInfo(), DiffPlannerTest::NoneDetermining, /*bBaselineHadPositions*/ false);
			TestEqual(TEXT("an authored nested :!pos still escalates the entry"), DiffPlannerTest::CountKind(P2, EGraphDslDeltaKind::ReLowerEntry), 1);
		});

		It(TEXT("escalates the entry when a statement changes"), [this, ExecInfo]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(event E (PrintString \"hi\") (bind A (Source :value 1)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(event E (PrintString \"bye\") (bind A (Source :value 1)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, ExecInfo(), DiffPlannerTest::NoneDetermining, false);
			const FGraphDslDelta* R = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::ReLowerEntry);
			if (TestNotNull(TEXT("one ReLowerEntry"), R))
			{
				TestTrue(TEXT("the reason names the statement"), R->Text.Contains(TEXT("statement")));
			}
		});

		It(TEXT("treats a loose bind shape as an opaque statement"), [this, ExecInfo]()
		{
			/** An exec-continuation bind is not the exact (bind Name (node ...)) shape; identical on
			 * both sides it passes through, so the sibling bind still diffs granularly. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(event E (bind X (Cast :Obj o) (:Valid (Do))) (bind A (Source :value 1)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(event E (bind X (Cast :Obj o) (:Valid (Do))) (bind A (Source :value 2)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, ExecInfo(), DiffPlannerTest::NoneDetermining, false);
			TestEqual(TEXT("no ReLowerEntry"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ReLowerEntry), 0);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
		});

		It(TEXT("treats a tuple-named bind as an opaque statement"), [this, ExecInfo]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(event E (bind (a b) (Find m k)) (bind A (Source :value 1)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(event E (bind (a b) (Find m k)) (bind A (Source :value 2)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, ExecInfo(), DiffPlannerTest::NoneDetermining, false);
			TestEqual(TEXT("no ReLowerEntry"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ReLowerEntry), 0);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
		});

		It(TEXT("escalates instead of baking a reference to a tuple-bind target as a literal"), [this, ExecInfo]()
		{
			/** Tuple target `a` is a potential connection name but has no independently addressable
			 * node ID. The planner must rebuild rather than store `a` as a literal. D precedes the tuple
			 * statement so statement-order validation does not mask this classification check. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(event E (bind (a b) (Find m k)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(event E (bind D (Consume :Target a)) (bind (a b) (Find m k)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, ExecInfo(), DiffPlannerTest::NoneDetermining, false);
			TestEqual(TEXT("no SetValue baking 'a' as a literal"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 0);
			const FGraphDslDelta* R = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::ReLowerEntry);
			if (TestNotNull(TEXT("escalates instead"), R))
			{
				TestTrue(TEXT("the reason names the unresolved reference"), R->Text.Contains(TEXT("unknown node")));
			}
		});

		It(TEXT("treats an exact connect shape as an opaque statement"), [this, ExecInfo]()
		{
			/** The exec dialect has no top-level connect forms. Adding one changes the opaque
			 * statement sequence, so the entry must be rebuilt. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(event E (bind A (Source)) (bind B (Sink)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(event E (bind A (Source)) (bind B (Sink)) (connect A out B in))\n"));
			FGraphDslEditPlan P = Plan(Base, New, ExecInfo(), DiffPlannerTest::NoneDetermining, false);
			TestEqual(TEXT("no Connect delta"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Connect), 0);
			const FGraphDslDelta* R = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::ReLowerEntry);
			if (TestNotNull(TEXT("one ReLowerEntry"), R))
			{
				TestTrue(TEXT("the reason names the statement"), R->Text.Contains(TEXT("statement")));
			}
		});

		It(TEXT("escalates a bind moving across a statement even without comment groups"), [this, ExecInfo]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(event E (bind A (Source)) (PrintString \"x\"))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(event E (PrintString \"x\") (bind A (Source)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, ExecInfo(), DiffPlannerTest::NoneDetermining, false);
			const FGraphDslDelta* R = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::ReLowerEntry);
			if (TestNotNull(TEXT("one ReLowerEntry"), R))
			{
				TestTrue(TEXT("the reason names the move"), R->Text.Contains(TEXT("moved")));
			}
		});

		It(TEXT("escalates a created bind referencing a bind defined later"), [this, ExecInfo]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(event E (bind A (Source)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(event E (bind B (Sink :In A)) (bind A (Source)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, ExecInfo(), DiffPlannerTest::NoneDetermining, false);
			const FGraphDslDelta* R = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::ReLowerEntry);
			if (TestNotNull(TEXT("one ReLowerEntry"), R))
			{
				TestTrue(TEXT("the reason names the forward reference"), R->Text.Contains(TEXT("before it is defined")));
			}
		});

		It(TEXT("keeps a well-ordered created bind and its rewiring granular"), [this, ExecInfo]()
		{
			/** B inserted between its source and its consumer: create + companion connect, plus the
			 * consumer's disconnect/connect pair. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(event E (bind A (Source)) (bind C (Sink :In A)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(event E (bind A (Source)) (bind B (Filter :In A)) (bind C (Sink :In B)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, ExecInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no whole-plan escalation"), P.bFullReLower);
			TestEqual(TEXT("no ReLowerEntry"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ReLowerEntry), 0);
			TestEqual(TEXT("one Create"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::CreateNode), 1);
			TestEqual(TEXT("one Disconnect"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Disconnect), 1);
			TestEqual(TEXT("two Connects"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Connect), 2);
		});

		It(TEXT("plans a trailing-note change on a bind as a SetNote"), [this, ExecInfo]()
		{
			// Exact binds share one note-resolution rule across dialects.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(event E (bind A (Source)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(event E (bind A (Source)) ; hey\n)\n"));
			FGraphDslEditPlan P = Plan(Base, New, ExecInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no whole-plan escalation"), P.bFullReLower);
			TestEqual(TEXT("no ReLowerEntry"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ReLowerEntry), 0);
			TestEqual(TEXT("one SetNote"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetNote), 1);
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::SetNote);
			if (D) { TestEqual(TEXT("note text is the trailing comment"), D->Text, FString(TEXT("hey"))); }
		});

		It(TEXT("escalates a created bind placed among the statements"), [this, ExecInfo]()
		{
			// A bind created after an opaque statement may be unreachable during a full rebuild.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(event E (PrintString \"x\"))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(event E (PrintString \"x\") (bind A (Source)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, ExecInfo(), DiffPlannerTest::NoneDetermining, false);
			TestEqual(TEXT("no CreateNode"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::CreateNode), 0);
			const FGraphDslDelta* R = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::ReLowerEntry);
			if (TestNotNull(TEXT("one ReLowerEntry"), R))
			{
				TestTrue(TEXT("the reason names the placement"), R->Text.Contains(TEXT("among the statements")));
			}
		});

		It(TEXT("a changed statement ahead of the binds is body, not signature"), [this, ExecInfo]()
		{
			/** BodyStart stops at the first list form for exec dialects, so a leading statement can
			 * never hide in the signature compare (whose ReLowerEntry would carry no reason). */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(event E (PrintString \"a\") (bind A (Source :value 1)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(event E (PrintString \"b\") (bind A (Source :value 1)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, ExecInfo(), DiffPlannerTest::NoneDetermining, false);
			const FGraphDslDelta* R = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::ReLowerEntry);
			if (TestNotNull(TEXT("one ReLowerEntry"), R))
			{
				TestTrue(TEXT("the statement guard fired"), R->Text.Contains(TEXT("statement")));
			}
		});

		It(TEXT("a leading (params ...) is signature, and its :default tweak plans a param delta"), [this, ExecInfo]()
		{
			// Reserved signature sections stay outside opaque exec bodies so defaults remain diffable.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn F (params (P :type float :default 0.25)) (PrintString P))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn F (params (P :type float :default 0.75)) (PrintString P))\n"));
			FGraphDslEditPlan P = Plan(Base, New, ExecInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no whole-plan escalation"), P.bFullReLower);
			TestEqual(TEXT("no ReLowerEntry"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ReLowerEntry), 0);
			TestEqual(TEXT("one SetParamDefault"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetParamDefault), 1);

			/** A params-headed list after the first statement is body like any other list;
			 * changing it escalates through the statement guard, never the param diff. */
			TArray<FDslForm> StrayBase = DiffPlannerTest::ParseAnnotated(TEXT("(event E (PrintString \"a\") (params (P :default 1)))\n"));
			TArray<FDslForm> StrayNew = DiffPlannerTest::ParseAnnotated(TEXT("(event E (PrintString \"a\") (params (P :default 2)))\n"));
			FGraphDslEditPlan P2 = Plan(StrayBase, StrayNew, ExecInfo(), DiffPlannerTest::NoneDetermining, false);
			TestEqual(TEXT("stray section escalates"), DiffPlannerTest::CountKind(P2, EGraphDslDeltaKind::ReLowerEntry), 1);
			TestEqual(TEXT("no param delta from the body"), DiffPlannerTest::CountKind(P2, EGraphDslDeltaKind::SetParamDefault), 0);
		});
	});

	Describe(TEXT("TopLevelContainers"), [this]()
	{
		It(TEXT("full re-lowers when a top-level entry is added"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source)))\n(fn Bar (bind B (Sink)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});

		It(TEXT("diffs within a matched entry"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source :value 1)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source :value 9)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::SetValue);
			if (D) { TestEqual(TEXT("delta tagged with entry"), D->Entry, FString(TEXT("Foo"))); }
		});

		It(TEXT("emits ReLowerEntry when a matched entry's signature changes"), [this]()
		{
			// The entry's leading args (before the first bind) are its signature. Change one.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo :ret int (bind A (Source)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo :ret float (bind A (Source)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("one ReLowerEntry"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ReLowerEntry), 1);
		});

		It(TEXT("full re-lowers when a top-level entry is removed"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source)))\n(fn Bar (bind B (Sink)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the removal"), P.FallbackReason.Contains(TEXT("container/entry was removed")));
		});

		It(TEXT("full re-lowers when top-level entries are reordered"), [this]()
		{
			// Granular operations cannot reproduce entry order changes.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source)))\n(fn Bar (bind B (Sink)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Bar (bind B (Sink)))\n(fn Foo (bind A (Source)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the order"), P.FallbackReason.Contains(TEXT("structural order changed")));
			TestEqual(TEXT("escalation clears deltas"), P.Deltas.Num(), 0);
		});
	});

	Describe(TEXT("ParamDefaults"), [this]()
	{
		// Only parameter-default changes are granular within an entry signature.
		It(TEXT("plans a default-only change as SetParamDefault"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type Double :default 0.25)) (bind A (Source)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type Double :default 0.75)) (bind A (Source)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("no ReLowerEntry"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ReLowerEntry), 0);
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::SetParamDefault);
			if (TestNotNull(TEXT("one SetParamDefault"), D))
			{
				TestEqual(TEXT("entry"), D->Entry, FString(TEXT("Foo")));
				TestEqual(TEXT("param name"), D->Key, FString(TEXT("P")));
				TestTrue(TEXT("carries the new value"), D->Form.Kind == EDslFormKind::Float);
			}
		});

		It(TEXT("plans a removed default as ClearParamDefault and an added one as SetParamDefault"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type Double :default 0.25) (Q :type Int)) (bind A (Source)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type Double) (Q :type Int :default 7)) (bind A (Source)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("one ClearParamDefault"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ClearParamDefault), 1);
			TestEqual(TEXT("one SetParamDefault"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetParamDefault), 1);
		});

		It(TEXT("a comment on a declaration's name or keyword symbol escalates"), [this]()
		{
			// Comments outside compared values make the declaration undiffable.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type Double :default 0.25)) (bind A (Source)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P ; note\n :type Double :default 0.75)) (bind A (Source)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestEqual(TEXT("one ReLowerEntry"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ReLowerEntry), 1);
			TestEqual(TEXT("no SetParamDefault"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetParamDefault), 0);
		});

		It(TEXT("a type change still re-lowers the entry"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type Double :default 0.25)) (bind A (Source)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type Int :default 1)) (bind A (Source)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestEqual(TEXT("one ReLowerEntry"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ReLowerEntry), 1);
			TestEqual(TEXT("no SetParamDefault"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetParamDefault), 0);
		});

		It(TEXT("an added, removed, or reordered declaration still re-lowers the entry"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type Double) (Q :type Int)) (bind A (Source)))\n"));
			TArray<FDslForm> Added = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type Double) (Q :type Int) (R :type Bool)) (bind A (Source)))\n"));
			TArray<FDslForm> Reordered = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (Q :type Int) (P :type Double)) (bind A (Source)))\n"));
			TestEqual(TEXT("added declaration re-lowers"), DiffPlannerTest::CountKind(Plan(Base, Added, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false), EGraphDslDeltaKind::ReLowerEntry), 1);
			TestEqual(TEXT("reorder re-lowers"), DiffPlannerTest::CountKind(Plan(Base, Reordered, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false), EGraphDslDeltaKind::ReLowerEntry), 1);
		});

		It(TEXT("a default tweak beside another signature change still re-lowers"), [this]()
		{
			/** The exception must not leak: an inputs change alongside the default tweak keeps the
			 * whole signature escalation. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type Double :default 0.25)) (inputs (In :type Point)) (bind A (Source)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type Double :default 0.75)) (inputs (In :type Spline)) (bind A (Source)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestEqual(TEXT("one ReLowerEntry"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ReLowerEntry), 1);
			TestEqual(TEXT("no SetParamDefault"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetParamDefault), 0);
		});

		It(TEXT("a keyword-shaped default value escalates (coarse treats it as a flag)"), [this]()
		{
			// A keyword after :default is another flag, not its value.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type String :default \"hi\")) (bind A (Source)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type String :default :oops)) (bind A (Source)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestEqual(TEXT("one ReLowerEntry"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ReLowerEntry), 1);
			TestEqual(TEXT("no SetParamDefault"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetParamDefault), 0);
		});

		It(TEXT("a comment change nested inside a :type form still re-lowers the entry"), [this]()
		{
			// Declaration comparison must include nested comments ignored by Equals.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type (Array Float))) (bind A (Source)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type (Array\n\t; c\n\tFloat))) (bind A (Source)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestEqual(TEXT("one ReLowerEntry"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ReLowerEntry), 1);
			TestEqual(TEXT("no SetParamDefault"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetParamDefault), 0);
		});

		It(TEXT("a default tweak composes with granular body deltas"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type Double :default 0.25)) (bind A (Source :value 1)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type Double :default 0.75)) (bind A (Source :value 2)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("one SetParamDefault"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetParamDefault), 1);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
		});

		It(TEXT("a duplicated :default inside one declaration escalates"), [this]()
		{
			// The diff cannot pick a winner, so the signature exception is discarded.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type Double :default 0.25)) (bind A (Source)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (params (P :type Double :default 0.25 :default 0.75)) (bind A (Source)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("one ReLowerEntry"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::ReLowerEntry), 1);
			TestEqual(TEXT("no SetParamDefault"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetParamDefault), 0);
		});
	});

	Describe(TEXT("RenameNoChurn"), [this]()
	{
		It(TEXT("does not disconnect+connect a surviving edge whose source was only renamed"), [this]()
		{
			/** S is renamed to S2; K survives and its edge source changes from S to S2 (per the rename).
			 * This must be a single RenameNode, with no Disconnect/Connect churn on K's edge. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind S (Source))\n(bind K (Sink :in S))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind S2 (Source))\n(bind K (Sink :in S2))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("one rename"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::RenameNode), 1);
			TestEqual(TEXT("no disconnect"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Disconnect), 0);
			TestEqual(TEXT("no connect"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Connect), 0);
		});

		It(TEXT("does not churn a wire list whose source was only renamed"), [this]()
		{
			// S renamed to S2; the wire list's source name follows the rename. No churn.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind S (Source))\n(bind T (Source))\n(bind K (Sink :in (wire S T)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind S2 (Source))\n(bind T (Source))\n(bind K (Sink :in (wire S2 T)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("one rename"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::RenameNode), 1);
			TestEqual(TEXT("no disconnect"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Disconnect), 0);
			TestEqual(TEXT("no connect"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Connect), 0);
		});
	});

	Describe(TEXT("NewRefToRemovedNode"), [this]()
	{
		It(TEXT("escalates when a new-side reference names a removed baseline node"), [this]()
		{
			/** B is removed while A gains a reference to it. The dangling reference cannot be
			 * applied incrementally, so the document must be rebuilt. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Filter))\n(bind B (Source))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Filter :in B))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});
	});

	Describe(TEXT("DuplicateBindName"), [this]()
	{
		It(TEXT("escalates when a bind name is duplicated on one side"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind A (Sink))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names duplicate"), P.FallbackReason.Contains(TEXT("duplicate bind name")));
		});
	});

	Describe(TEXT("NodeTypeChange"), [this]()
	{
		It(TEXT("escalates when a surviving bind's node type changes"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Filter :value 1))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the type change"),
				P.FallbackReason.Contains(TEXT("bind 'A' changed node type")));
		});
	});

	Describe(TEXT("UnknownConnectEndpoint"), [this]()
	{
		It(TEXT("escalates a new wire list naming a source that is not a bind"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink :in (wire Ghost.out)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the non-bind sources"), P.FallbackReason.Contains(TEXT("sources other than binds")));
		});
	});

	Describe(TEXT("TrailingCommentNote"), [this]()
	{
		It(TEXT("detects a note change carried as a trailing comment on the node form"), [this]()
		{
			// A comment before the bind's closing parenthesis attaches to the node form.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1) ; old\n)\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1) ; new\n)\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("one SetNote"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetNote), 1);
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::SetNote);
			if (D) { TestEqual(TEXT("note text is the new comment"), D->Text, FString(TEXT("new"))); }
		});
	});

	Describe(TEXT("Ordering"), [this]()
	{
		It(TEXT("emits deltas in canonical order: creates, renames, values, disconnects, connects, comments, deletes"), [this]()
		{
			// Exercise every ordered delta bucket in one plan.
			const TCHAR* Baseline =
				TEXT("(bind A (Source :value 1))\n")
				TEXT("(bind R (Widget :w 3))\n")
				TEXT("(bind D (Dead))\n")
				TEXT("(bind S (Source))\n")
				TEXT("(bind K (Sink :in S))\n");
			const TCHAR* Target =
				TEXT("(bind A (Source :value 5))\n")
				TEXT("(bind R2 (Widget :w 3))\n")
				TEXT("(bind S (Source))\n")
				TEXT("(bind K (Sink :in S.out2))\n")
				TEXT("(bind N (Filter :in A))\n");

			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(Baseline);
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(Target);
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);

			// Map each delta to its bucket rank and assert the sequence is non-decreasing.
			auto Rank = [](EGraphDslDeltaKind K) -> int32
			{
				switch (K)
				{
				case EGraphDslDeltaKind::CreateNode:    return 0;
				case EGraphDslDeltaKind::RenameNode:     return 1;
				case EGraphDslDeltaKind::Disconnect:     return 2;
				case EGraphDslDeltaKind::SetValue:
				case EGraphDslDeltaKind::ClearValue:
				case EGraphDslDeltaKind::SetPosition:
				case EGraphDslDeltaKind::SetNote:
				case EGraphDslDeltaKind::SetNotePinned:  return 3;
				case EGraphDslDeltaKind::Connect:        return 4;
				case EGraphDslDeltaKind::DeleteNode:     return 5;
				default:                                 return 6;
				}
			};

			int32 Last = -1;
			bool bMonotonic = true;
			for (const FGraphDslDelta& D : P.Deltas)
			{
				const int32 R = Rank(D.Kind);
				if (R < Last) { bMonotonic = false; break; }
				Last = R;
			}
			TestTrue(TEXT("deltas in canonical bucket order"), bMonotonic);

			// Sanity: every bucket is represented.
			TestEqual(TEXT("create N"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::CreateNode), 1);
			TestEqual(TEXT("rename R"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::RenameNode), 1);
			TestEqual(TEXT("setvalue A"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
			TestEqual(TEXT("disconnect S->K"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Disconnect), 1);
			// Two connects: the reconnect (S out2 -> K in) and the new node's edge (A out -> N in).
			TestEqual(TEXT("two connects"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Connect), 2);
			TestEqual(TEXT("delete D"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::DeleteNode), 1);
		});
	});

	Describe(TEXT("QualifiedRefs"), [this]()
	{
		It(TEXT("a new node's dotted keyword ref emits a Connect carrying the source pin"), [this]()
		{
			/** C is new and references A's "Out" pin. `A.Out` is a plain ref (A is in scope): the planner
			 * must emit a Connect whose source pin is "Out", not bake "A.Out" as a literal. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind C (Filter :in A.Out))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("one Connect"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Connect), 1);
			const FGraphDslDelta* C = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::Connect);
			if (C)
			{
				TestEqual(TEXT("source is A's id"), C->Src.Value, DiffPlannerTest::TestId(TEXT("A")));
				TestEqual(TEXT("source pin from suffix"), C->SrcPin, FString(TEXT("Out")));
				TestEqual(TEXT("dest is created name C"), C->Dst.Value, FString(TEXT("C")));
				TestEqual(TEXT("dest pin is key name"), C->DstPin, FString(TEXT("in")));
			}
		});

		It(TEXT("changing :in A to :in A.Out on a surviving bind is a pin change (Disconnect+Connect, not SetValue)"), [this]()
		{
			/** K survives; its edge from A gains a source pin. The (node,pin) pair changed, so this is a
			 * Disconnect of the old edge and a Connect of the new one, never a SetValue. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind K (Sink :in A))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind K (Sink :in A.Out))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("no SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 0);
			TestEqual(TEXT("one Disconnect"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Disconnect), 1);
			TestEqual(TEXT("one Connect"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::Connect), 1);
			const FGraphDslDelta* Dis = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::Disconnect);
			const FGraphDslDelta* Con = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::Connect);
			if (Dis) { TestEqual(TEXT("old edge source pin empty"), Dis->SrcPin, FString()); }
			if (Con) { TestEqual(TEXT("new edge source pin Out"), Con->SrcPin, FString(TEXT("Out"))); }
		});

		It(TEXT("a dotted new-side ref to a removed node escalates (dangling node part)"), [this]()
		{
			/** B is removed while A gains a reference to B.Out. The missing node makes the reference
			 * unclassifiable, so the document requires a rebuild. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Filter))\n(bind B (Source))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Filter :in B.Out))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});
	});

	Describe(TEXT("LeadingComments"), [this]()
	{
		It(TEXT("plans a reconcile when a leading (own-line) comment above a bind changes"), [this]()
		{
			/** An own-line ';' comment is stored in LeadingCommentLines, which Equals ignores. Editing
			 * it must flag the box reconcile, not produce an empty plan that drops the edit. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("; group one\n(bind A (Source :value 1))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("; group TWO\n(bind A (Source :value 1))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("no deltas"), P.Deltas.Num(), 0);
			TestEqual(TEXT("one reconcile"), P.Reconciles.Num(), 1);
		});
	});

	Describe(TEXT("Reordering"), [this]()
	{
		It(TEXT("escalates when two binds are swapped"), [this]()
		{
			/** No content change, only order. An incremental plan cannot reproduce the reorder (maps discard
			 * order), so it escalates. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind B (Sink))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind B (Sink))\n(bind A (Source))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names order"), P.FallbackReason.Contains(TEXT("structural order")));
		});
	});

	Describe(TEXT("DuplicateIdentities"), [this]()
	{
		It(TEXT("escalates when one pin carries both a bare reference and a wire list"), [this]()
		{
			// Two edge spellings for one pin have ambiguous occurrence semantics.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind C (Source))\n(bind B (Sink :in A))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind C (Source))\n(bind B (Sink :in A :in (wire C)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});

		It(TEXT("escalates on a duplicate top-level entry"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source)))\n(fn Foo (bind B (Sink)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names duplicate entry"), P.FallbackReason.Contains(TEXT("duplicate top-level entry")));
		});
	});

	Describe(TEXT("NestedEntryIds"), [this]()
	{
		It(TEXT("stamps binds inside entry bodies so a SetValue targets the testid"), [this]()
		{
			/** The bind lives inside an fn body. DiffPlannerTest::ParseAnnotated stamps it recursively so SetValue
			 * carries A's opaque node ID rather than its visible name. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source :value 1)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source :value 2)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::SetValue);
			TestTrue(TEXT("a SetValue exists"), D != nullptr);
			if (D) { TestEqual(TEXT("node id is A's testid"), D->NodeId, DiffPlannerTest::TestId(TEXT("A"))); }
		});

		It(TEXT("escalates when a baseline bind lacks a node id"), [this]()
		{
			/** The baseline bind has no stamped node ID. Because the domain could not resolve the
			 * resulting SetValue operation, the planner rebuilds instead. */
			TArray<FDslForm> Base = GraphDslTest::ParseOk(TEXT("(bind A (Source :value 1))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 2))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names missing id"), P.FallbackReason.Contains(TEXT("lacks a node id")));
		});
	});

	Describe(TEXT("NestedEntryBinds"), [this]()
	{
		It(TEXT("tags an entry-body SetValue with the entry name and A's testid"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source :value 1)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(fn Foo (bind A (Source :value 9)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::EntryInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::SetValue);
			if (D)
			{
				TestEqual(TEXT("entry Foo"), D->Entry, FString(TEXT("Foo")));
				TestEqual(TEXT("node id testid_A"), D->NodeId, DiffPlannerTest::TestId(TEXT("A")));
			}
		});
	});

	Describe(TEXT("CaseSensitivity"), [this]()
	{
		It(TEXT("a case-only value change emits SetValue"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :label \"hello\"))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :label \"Hello\"))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("one SetValue"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetValue), 1);
		});

		It(TEXT("a case-only bind rename is a real rename"), [this]()
		{
			/** Exact FDslName keying makes 'foo' and 'Foo' different keys, so a case-only rename is a
			 * remove + add whose node forms match: an ordinary RenameNode delta, not a silent no-op. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind foo (Source :value 1))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind Foo (Source :value 1))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("one RenameNode"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::RenameNode), 1);
			const FGraphDslDelta* D = DiffPlannerTest::FirstOfKind(P, EGraphDslDeltaKind::RenameNode);
			if (D)
			{
				TestEqual(TEXT("targets foo's id"), D->NodeId, DiffPlannerTest::TestId(TEXT("foo")));
				TestEqual(TEXT("new name Foo"), D->BindName, FString(TEXT("Foo")));
			}
		});

		It(TEXT("a case-only note change emits SetNote"), [this]()
		{
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source)) ; todo\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source)) ; TODO\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no fallback"), P.bFullReLower);
			TestEqual(TEXT("one SetNote"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::SetNote), 1);
		});
	});

	Describe(TEXT("DuplicateKeys"), [this]()
	{
		It(TEXT("escalates on a duplicate keyword key within one node form"), [this]()
		{
			// A full rebuild processes every occurrence, while the planner's map retains one.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Src))\n(bind B (Src))\n(bind K (Sink))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Src))\n(bind B (Src))\n(bind K (Sink :in A :in B))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});

		It(TEXT("escalates when a positional index collides with a keyword named like it"), [this]()
		{
			// The positional edge at index 0 and an explicit :0 keyword collapse to the same map key.
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Src))\n(bind K (Sink))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Src))\n(bind K (Sink A :0 5))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});
	});

	Describe(TEXT("DeletedEndpoints"), [this]()
	{
		It(TEXT("escalates when a kept wire list references a deleted bind"), [this]()
		{
			/** B's wire list still names removed node A. A rebuild lets the domain report the
			 * dangling reference. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source))\n(bind C (Source))\n(bind B (Sink :in (wire A C)))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind C (Source))\n(bind B (Sink :in (wire A C)))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
		});

		It(TEXT("plans a delete plus the reconcile when a bind leaves a comment group's run"), [this]()
		{
			/** Membership is positional (the group wraps the binds that follow it): the delete
			 * applies and the reconcile redraws the box around the run's survivors. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("; grp\n(bind A (Source))\n(bind B (Sink))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("; grp\n(bind B (Sink))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, false);
			TestFalse(TEXT("no full re-lower"), P.bFullReLower);
			TestEqual(TEXT("one DeleteNode"), DiffPlannerTest::CountKind(P, EGraphDslDeltaKind::DeleteNode), 1);
			TestEqual(TEXT("one reconcile"), P.Reconciles.Num(), 1);
		});
	});

	Describe(TEXT("PositionRemoved"), [this]()
	{
		It(TEXT("escalates when a position is removed and the baseline text had positions"), [this]()
		{
			/** With bBaselineHadPositions true, dropping :!pos requests fresh layout, which granular
			 * operations cannot express. */
			TArray<FDslForm> Base = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1 :!pos [10 20]))\n"));
			TArray<FDslForm> New = DiffPlannerTest::ParseAnnotated(TEXT("(bind A (Source :value 1))\n"));
			FGraphDslEditPlan P = Plan(Base, New, DiffPlannerTest::HeadlessInfo(), DiffPlannerTest::NoneDetermining, /*bBaselineHadPositions*/ true);
			TestTrue(TEXT("full re-lower"), P.bFullReLower);
			TestTrue(TEXT("reason names the position"), P.FallbackReason.Contains(TEXT("position")));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
