// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimBlueprintDslTestKit.h"

#include "AnimStateConduitNode.h"
#include "AnimStateEntryNode.h"
#include "Curves/CurveFloat.h"
#include "EdGraphNode_Comment.h"
#include "Misc/AutomationTest.h"
#include "UObject/UnrealType.h"

namespace AnimBlueprintDslFailureTestScope
{
	using namespace AnimBlueprintDslTestKit;

	constexpr EAutomationTestFlags SpecFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// An AnimGraph holding the given binds and a Root fed by the bind named Out.
	FString AnimGraphDoc(const FString& Binds)
	{
		return FString::Printf(TEXT("(animgraph `AnimGraph`\n%s\t(bind Root_0 (`Root` :`Result` Out)))\n"), *Binds);
	}

	UAnimationStateMachineGraph* FindLocomotion(UAnimBlueprint* Blueprint)
	{
		const TArray<FEntry> Entries = CollectEntries(Blueprint);
		const FEntry* Machine = FindEntry(Entries, TEXT("Locomotion"));
		return Machine != nullptr ? Cast<UAnimationStateMachineGraph>(Machine->Graph) : nullptr;
	}

	template<typename NodeType>
	TArray<NodeType*> NodesOf(const UEdGraph* Graph)
	{
		TArray<NodeType*> Result;
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (NodeType* Typed = Cast<NodeType>(Node))
			{
				Result.Add(Typed);
			}
		}
		return Result;
	}

	// The text with the states and transitions of the Locomotion machine given by Body, after its entry.
	FString LocomotionWith(const FString& Body)
	{
		return FString(TEXT(
			"(animgraph `AnimGraph`\n"
			"\t(bind Locomotion (`StateMachine` :`Machine` `Locomotion`))\n"
			"\t(bind Root_0 (`Root` :`Result` Locomotion)))\n"
			"(statemachine `Locomotion`\n")) + Body + TEXT(")\n");
	}

	constexpr const TCHAR* IdleState = TEXT(
		"\t(state `Idle`\n"
		"\t\t(bind Pose (`IdentityPose`))\n"
		"\t\t(bind StateResult_0 (`StateResult` :`Result` Pose)))\n");
	constexpr const TCHAR* WalkState = TEXT(
		"\t(state `Walk`\n"
		"\t\t(bind Pose (`IdentityPose`))\n"
		"\t\t(bind StateResult_0 (`StateResult` :`Result` Pose)))\n");
}

BEGIN_DEFINE_SPEC(FAnimBlueprintDslFailureSpec, "GraphDsl.AnimBlueprint.Failures", AnimBlueprintDslFailureTestScope::SpecFlags)
	TUniquePtr<AnimBlueprintDslTestKit::FAnimBlueprintFixture> Fixture;
END_DEFINE_SPEC(FAnimBlueprintDslFailureSpec)

void FAnimBlueprintDslFailureSpec::Define()
{
	using namespace AnimBlueprintDslFailureTestScope;

	BeforeEach([this]()
	{
		Fixture = MakeUnique<FAnimBlueprintFixture>(UniquePackageName(TEXT("AnimBlueprintDslFailureTest")));
	});
	AfterEach([this]()
	{
		Fixture.Reset();
	});

	// Failures that belong to the domain.

	It("refuses an asset that is not an Animation Blueprint", [this]()
	{
		TestKit::TGraphDslAssetFixture<UCurveFloat> Curve(*UniquePackageName(TEXT("AnimBlueprintDslCurveTest")), TEXT("Curve"));
		Curve.Package->ClearFlags(RF_Transient);
		ExpectCode(*this, FGraphDslService::Get().Read(Domain(), Curve.Path, FString(), false), Codes::WrongAssetClass, "a read of a curve");
		ExpectCode(*this, FGraphDslService::Get().Write(Domain(), Curve.Path, TEXT("(animgraph `AnimGraph`)\n"), FString()), Codes::WrongAssetClass, "a write to a curve");
	});

	It("names the entries when the scope names none", [this]()
	{
		FMachineFixture Machine(UniquePackageName(TEXT("AnimBlueprintDslScopeTest")));
		const TValueOrError<FGraphDslResult, FGraphDslError> Read = FGraphDslService::Get().Read(Domain(), Machine.Path, TEXT("Nope"), false);
		if (ExpectCode(*this, Read, Codes::UnknownScopeSegment, "a scope that names no entry"))
		{
			const FString Rendered = ErrorText(Read);
			TestTrue(TEXT("the refusal lists the AnimGraph"), Rendered.Contains(TEXT("AnimGraph")));
			TestTrue(TEXT("the refusal lists the state machine"), Rendered.Contains(Machine.MachineName()));
		}
	});

	It("refuses an AnimGraph entry that does not exist", [this]()
	{
		ExpectRefusedUnchanged(*this, Fixture->Path, TEXT("(animgraph `Nope`)\n"), Codes::UnknownEntry, "an AnimGraph that does not exist");
	});

	It("refuses a state machine entry that no node creates", [this]()
	{
		ExpectRefusedUnchanged(*this, Fixture->Path, TEXT("(statemachine `Ghost`\n\t(entry `A`)\n\t(state `A`))\n"), Codes::UnknownStateMachine, "a state machine that no node creates");
	});

	It("describes a node type the asset knows and refuses one it does not", [this]()
	{
		const TValueOrError<FString, FGraphDslError> Known = FGraphDslService::Get().NodeSchema(Domain(), Fixture->Path, TEXT("TwoWayBlend"));
		if (TestFalse(TEXT("the schema of a known type is returned"), Known.HasError()))
		{
			TestTrue(TEXT("it names the node type"), Known.GetValue().Contains(TEXT("TwoWayBlend")));
			TestTrue(TEXT("it lists a property"), Known.GetValue().Contains(TEXT("bResetChildOnActivation")));
			TestTrue(TEXT("and the pin a property can show"), Known.GetValue().Contains(TEXT("Alpha")));
		}
		const TValueOrError<FString, FGraphDslError> Unknown = FGraphDslService::Get().NodeSchema(Domain(), Fixture->Path, TEXT("NoSuchNodeType"));
		if (TestTrue(TEXT("the schema of an unknown type is refused"), Unknown.HasError()))
		{
			const FString Rendered = Unknown.GetError().FormatForModel();
			TestTrue(*FString::Printf(TEXT("with [unknown-node-type] (got: %s)"), *Rendered), TestKit::HasErrorCode(Rendered, Codes::UnknownNodeType));
		}
	});

	It("warns when a whole write leaves an entry out", [this]()
	{
		FMachineFixture Machine(UniquePackageName(TEXT("AnimBlueprintDslOmitTest")));
		const FString AnimGraphOnly = RaisedText(*this, Machine.Path, TEXT("AnimGraph"));
		const TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Machine.Path, AnimGraphOnly, FString());
		if (!TestFalse(*FString::Printf(TEXT("the write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		int32 KeptWarnings = 0;
		for (const FString& Warning : Write.GetValue().Warnings)
		{
			KeptWarnings += Warning.Contains(Machine.MachineName()) ? 1 : 0;
		}
		TestEqual(TEXT("one warning names the entry that was kept"), KeptWarnings, 1);
		TestTrue(TEXT("the machine is still there"), RaisedText(*this, Machine.Path).Contains(TEXT("(statemachine `") + Machine.MachineName() + TEXT("`")));
	});

	// Failures in an AnimGraph.

	It("refuses a bind that is not (bind Name (call))", [this]()
	{
		ExpectRefusedUnchanged(*this, Fixture->Path, AnimGraphDoc(TEXT("\t(bind Out)\n")), Codes::MalformedBind, "a bind with no call");
	});

	It("refuses the same bind name twice", [this]()
	{
		ExpectRefusedUnchanged(*this, Fixture->Path, AnimGraphDoc(TEXT("\t(bind Out (`IdentityPose`))\n\t(bind Out (`IdentityPose`))\n")), Codes::DuplicateBindName, "a bind name used twice");
	});

	It("refuses a pose link to a bind that does not exist", [this]()
	{
		ExpectRefusedUnchanged(*this, Fixture->Path, AnimGraphDoc(TEXT("\t(bind Out (`TwoWayBlend` :`A` Missing))\n")), Codes::UnknownReference, "a pose link to an unknown bind");
	});

	It("refuses a keyword written twice on one node", [this]()
	{
		ExpectRefusedUnchanged(*this, Fixture->Path, AnimGraphDoc(TEXT("\t(bind Out (`TwoWayBlend` :`Alpha` 0.1 :`Alpha` 0.2))\n")), Codes::DuplicateKeyword, "a keyword written twice");
	});

	It("refuses a keyword that is neither a pose input nor a property", [this]()
	{
		ExpectRefusedUnchanged(*this, Fixture->Path, AnimGraphDoc(TEXT("\t(bind Out (`IdentityPose` :`NoSuchProperty` 1))\n")), Codes::UnknownProperty, "a keyword the node does not have");
	});

	It("refuses an expression on a pin the node does not have", [this]()
	{
		ExpectRefusedUnchanged(*this, Fixture->Path, AnimGraphDoc(TEXT("\t(bind Out (`IdentityPose` :`Alpha` (* (`self.Speed`) 0.1)))\n")), Codes::UnknownProperty, "an expression on a pin the node lacks");
	});

	It("refuses a pose link from a node that has no pose output", [this]()
	{
		// The Root node has no pose output, so it cannot feed the blend.
		const FString Doc = FString(
			TEXT("(animgraph `AnimGraph`\n")
			TEXT("\t(bind Out (`TwoWayBlend` :`A` Root_0))\n")
			TEXT("\t(bind Root_0 (`Root` :`Result` Out)))\n"));
		ExpectRefusedUnchanged(*this, Fixture->Path, Doc, Codes::ConnectFailed, "a pose link from a node with no pose output");
	});

	It("refuses one pose bind that feeds two pose inputs", [this]()
	{
		// A pose output feeds one input, so the schema would drop the first link and leave an input empty.
		const FString Doc = AnimGraphDoc(TEXT("\t(bind Pose (`IdentityPose`))\n\t(bind Out (`TwoWayBlend` :`A` Pose :`B` Pose))\n"));
		ExpectRefusedUnchanged(*this, Fixture->Path, Doc, Codes::ConnectFailed, "a pose bind that feeds two inputs");
	});

	It("refuses to overwrite a data pin it cannot spell, and a marker that no longer matches", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, BlendDoc))
		{
			return;
		}
		UAnimGraphNode_Base* Blend = FindAnimNode(Fixture->Asset, TEXT("Blend"));
		if (!TestNotNull(TEXT("the blend node"), Blend) || !TestNotNull(TEXT("a getter on its alpha pin"), WireUnspellableGetter(*Blend, TEXT("Alpha"))))
		{
			return;
		}
		const FString Marked = RaisedText(*this, Fixture->Path);
		if (!TestTrue(TEXT("the pin reads as a marker"), Marked.Contains(TEXT(":`Alpha` (opaque unspellable "))))
		{
			return;
		}
		// The text spells the pin as an expression, which would delete the nodes the marker stands for.
		ExpectCode(*this, FGraphDslService::Get().Write(Domain(), Fixture->Path, BlendDoc, FString()), Codes::UnsupportedRule, "an expression over a pin that cannot be spelled");
		TestEqual(TEXT("the asset text is unchanged"), RaisedText(*this, Fixture->Path), Marked);
		const UEdGraphPin* Alpha = FindAnimNode(Fixture->Asset, TEXT("Blend"))->FindPin(TEXT("Alpha"), EGPD_Input);
		TestTrue(TEXT("and the pin is still wired"), Alpha != nullptr && !Alpha->LinkedTo.IsEmpty());
	});

	It("refuses a marker on a data pin whose expression can be spelled", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, BlendDoc))
		{
			return;
		}
		const FString Stale = FString(BlendDoc).Replace(TEXT("(* (`self.Speed`) 0.1)"), TEXT("(opaque unspellable \"gone\")"));
		TestFalse(TEXT("the marker text differs from the base text"), Stale == BlendDoc);
		ExpectRefusedUnchanged(*this, Fixture->Path, Stale, Codes::StaleRule, "a marker on a pin that reads as an expression");
	});

	// Failures and paths of state machines.

	It("refuses two states whose names differ only in case", [this]()
	{
		const FString Doc = LocomotionWith(FString(TEXT("\t(entry `Idle`)\n")) + IdleState + WalkState + TEXT("\t(state `idle`\n\t\t(bind Pose (`IdentityPose`))\n\t\t(bind StateResult_0 (`StateResult` :`Result` Pose)))\n"));
		ExpectRefusedUnchanged(*this, Fixture->Path, Doc, Codes::DuplicateState, "two states named alike");
	});

	It("refuses a transition without a rule", [this]()
	{
		const FString Doc = LocomotionWith(FString(TEXT("\t(entry `Idle`)\n")) + IdleState + WalkState + TEXT("\t(transition `Idle` `Walk`)\n"));
		ExpectRefusedUnchanged(*this, Fixture->Path, Doc, Codes::MissingRule, "a transition with no rule");
	});

	It("refuses a conduit without a rule", [this]()
	{
		const FString Doc = LocomotionWith(FString(TEXT("\t(entry `Idle`)\n")) + IdleState + TEXT("\t(conduit `Gate`)\n"));
		ExpectRefusedUnchanged(*this, Fixture->Path, Doc, Codes::MissingRule, "a conduit with no rule");
	});

	It("refuses a transition rule that is a number or a string", [this]()
	{
		const TCHAR* Literals[] = { TEXT("1"), TEXT("3.5"), TEXT("\"yes\"") };
		for (const TCHAR* Literal : Literals)
		{
			const FString Doc = LocomotionWith(FString(TEXT("\t(entry `Idle`)\n")) + IdleState + WalkState + FString::Printf(TEXT("\t(transition `Idle` `Walk` (rule %s))\n"), Literal));
			ExpectRefusedUnchanged(*this, Fixture->Path, Doc, Codes::MalformedForm, *FString::Printf(TEXT("the rule %s"), Literal));
		}
	});

	It("removes the transitions of a state the text drops", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, LocomotionDoc))
		{
			return;
		}
		UAnimationStateMachineGraph* Machine = FindLocomotion(Fixture->Asset);
		if (!TestNotNull(TEXT("the Locomotion machine"), Machine) || !TestEqual(TEXT("two states to begin with"), NodesOf<UAnimStateNode>(Machine).Num(), 2))
		{
			return;
		}
		TestEqual(TEXT("two transitions to begin with"), NodesOf<UAnimStateTransitionNode>(Machine).Num(), 2);

		if (WriteOk(*this, Fixture->Path, LocomotionWith(FString(TEXT("\t(entry `Idle`)\n")) + IdleState)))
		{
			Machine = FindLocomotion(Fixture->Asset);
			if (TestNotNull(TEXT("the Locomotion machine"), Machine))
			{
				const TArray<UAnimStateNode*> States = NodesOf<UAnimStateNode>(Machine);
				if (TestEqual(TEXT("one state is left"), States.Num(), 1))
				{
					TestEqual(TEXT("it is Idle"), States[0]->GetStateName(), FString(TEXT("Idle")));
				}
				TestEqual(TEXT("no transition is left"), NodesOf<UAnimStateTransitionNode>(Machine).Num(), 0);
			}
		}
	});

	It("keeps transitions between one pair of states in the order of their priority", [this]()
	{
		const FString Doc = LocomotionWith(FString(TEXT("\t(entry `Idle`)\n")) + IdleState + WalkState
			+ TEXT("\t(transition `Idle` `Walk` :`PriorityOrder` 5 (rule (> (`self.Speed`) 5.0)))\n")
			+ TEXT("\t(transition `Idle` `Walk` :`PriorityOrder` 3 (rule (< (`self.Speed`) 1.0)))\n"));
		if (!WriteOk(*this, Fixture->Path, Doc))
		{
			return;
		}
		UAnimationStateMachineGraph* Machine = FindLocomotion(Fixture->Asset);
		if (!TestNotNull(TEXT("the Locomotion machine"), Machine))
		{
			return;
		}
		const TArray<UAnimStateTransitionNode*> Written = NodesOf<UAnimStateTransitionNode>(Machine);
		TestEqual(TEXT("both transitions exist"), Written.Num(), 2);

		const FString Text = RaisedText(*this, Fixture->Path);
		const int32 Low = Text.Find(TEXT(":`PriorityOrder` 3"), ESearchCase::CaseSensitive);
		const int32 High = Text.Find(TEXT(":`PriorityOrder` 5"), ESearchCase::CaseSensitive);
		if (TestTrue(TEXT("both priorities read back"), Low != INDEX_NONE && High != INDEX_NONE))
		{
			TestTrue(TEXT("the lower priority number reads first"), Low < High);
			const int32 LowRule = Text.Find(TEXT("(< (`self.Speed`) 1.0)"), ESearchCase::CaseSensitive);
			const int32 HighRule = Text.Find(TEXT("(> (`self.Speed`) 5.0)"), ESearchCase::CaseSensitive);
			TestTrue(TEXT("each rule stays with its priority"), LowRule > Low && LowRule < High && HighRule > High);
		}

		// Writing the text that was read matches each transition to the node it came from.
		if (WriteOk(*this, Fixture->Path, Text))
		{
			const TArray<UAnimStateTransitionNode*> Again = NodesOf<UAnimStateTransitionNode>(FindLocomotion(Fixture->Asset));
			TestTrue(TEXT("the same two nodes are still there"), TSet<UAnimStateTransitionNode*>(Again).Includes(TSet<UAnimStateTransitionNode*>(Written)) && Again.Num() == Written.Num());
			TestEqual(TEXT("and the text is stable"), RaisedText(*this, Fixture->Path), Text);
		}
	});

	It("changes the state the machine starts in", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, LocomotionDoc))
		{
			return;
		}
		const FString Moved = FString(LocomotionDoc).Replace(TEXT("(entry `Idle`)"), TEXT("(entry `Walk`)"));
		TestFalse(TEXT("the entry text differs"), Moved == LocomotionDoc);
		if (!WriteOk(*this, Fixture->Path, Moved))
		{
			return;
		}
		TestTrue(TEXT("the entry reads back"), RaisedText(*this, Fixture->Path).Contains(TEXT("(entry `Walk`)")));
		const UAnimationStateMachineGraph* Machine = FindLocomotion(Fixture->Asset);
		if (TestNotNull(TEXT("the Locomotion machine"), Machine) && TestNotNull(TEXT("its entry node"), Machine->EntryNode.Get()))
		{
			const UEdGraphPin* Output = Machine->EntryNode->GetOutputPin();
			if (TestTrue(TEXT("the entry node has one link"), Output != nullptr && Output->LinkedTo.Num() == 1) && Output != nullptr)
			{
				const UAnimStateNodeBase* Start = Cast<UAnimStateNodeBase>(Output->LinkedTo[0]->GetOwningNode());
				if (TestNotNull(TEXT("it leads to a state"), Start))
				{
					TestEqual(TEXT("the state is Walk"), Start->GetStateName(), FString(TEXT("Walk")));
				}
			}
		}
	});

	It("keeps the comment boxes of a conduit's rule graph, and removes one the text drops", [this]()
	{
		const FString Gate = TEXT("\t(conduit `Gate` (rule (> (`self.Speed`) 1.0)) (comment \"Gate note\" :`Width` 500 :`Height` 200))\n");
		const FString GateWithoutBox = TEXT("\t(conduit `Gate` (rule (> (`self.Speed`) 1.0)))\n");
		const FString Base = FString(TEXT("\t(entry `Idle`)\n")) + IdleState + TEXT("\t(transition `Idle` `Gate` (rule true))\n");
		if (!WriteOk(*this, Fixture->Path, LocomotionWith(Base + Gate)))
		{
			return;
		}
		const auto GateBoxes = [this]() -> TArray<UEdGraphNode_Comment*>
		{
			const TArray<UAnimStateConduitNode*> Conduits = NodesOf<UAnimStateConduitNode>(FindLocomotion(Fixture->Asset));
			return Conduits.IsEmpty() ? TArray<UEdGraphNode_Comment*>() : NodesOf<UEdGraphNode_Comment>(Conduits[0]->BoundGraph);
		};
		const TArray<UEdGraphNode_Comment*> Boxes = GateBoxes();
		if (!TestEqual(TEXT("the conduit's rule graph holds one box"), Boxes.Num(), 1))
		{
			return;
		}
		TestEqual(TEXT("the box holds its text"), Boxes[0]->NodeComment, FString(TEXT("Gate note")));
		TestEqual(TEXT("and its width"), Boxes[0]->NodeWidth, 500);
		TestEqual(TEXT("and its height"), Boxes[0]->NodeHeight, 200);

		const FString Text = RaisedText(*this, Fixture->Path);
		TestTrue(TEXT("the box reads back inside the conduit"), Text.Contains(TEXT("(comment \"Gate note\"")));
		if (WriteOk(*this, Fixture->Path, Text))
		{
			const TArray<UEdGraphNode_Comment*> Again = GateBoxes();
			TestTrue(TEXT("the same box is kept"), Again.Num() == 1 && Again[0] == Boxes[0]);
		}
		if (WriteOk(*this, Fixture->Path, LocomotionWith(Base + GateWithoutBox)))
		{
			TestEqual(TEXT("a box the text drops is removed"), GateBoxes().Num(), 0);
		}
	});

	It("reads the rule of a transition with a custom blend like any other rule", [this]()
	{
		FMachineFixture Machine(UniquePackageName(TEXT("AnimBlueprintDslCustomBlendTest")));
		UAnimStateTransitionNode* Forward = Machine.Transition(TEXT("Idle"), TEXT("Walk"));
		if (!TestNotNull(TEXT("the transition"), Forward))
		{
			return;
		}
		// The editor makes the blend graph when the logic type is changed to custom.
		Forward->LogicType = ETransitionLogicType::TLT_Custom;
		FPropertyChangedEvent Changed(UAnimStateTransitionNode::StaticClass()->FindPropertyByName(TEXT("LogicType")));
		Forward->PostEditChangeProperty(Changed);
		UEdGraph* BlendGraph = Forward->GetCustomTransitionGraph();
		if (!TestNotNull(TEXT("the transition has a blend graph"), BlendGraph))
		{
			return;
		}
		const FString Text = RaisedText(*this, Machine.Path);
		TestFalse(TEXT("no rule reads as a marker"), Text.Contains(TEXT("(opaque")));
		TestTrue(TEXT("the rule reads"), Text.Contains(TEXT("(transition `Idle` `Walk`")) && Text.Contains(TEXT("(rule false)")));
		if (WriteOk(*this, Machine.Path, Text))
		{
			TestTrue(TEXT("the blend graph is kept"), Forward->GetCustomTransitionGraph() == BlendGraph);
		}
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
