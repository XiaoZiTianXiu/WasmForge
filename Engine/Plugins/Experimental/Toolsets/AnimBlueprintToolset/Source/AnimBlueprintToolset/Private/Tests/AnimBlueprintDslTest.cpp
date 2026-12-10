// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimBlueprintDslTestKit.h"

#include "AnimGraphNode_TwoWayBlend.h"
#include "AnimStateAliasNode.h"
#include "AnimStateConduitNode.h"
#include "K2Node_TransitionRuleGetter.h"
#include "GraphDsl/DslTextEdits.h"
#include "GraphDsl/GraphDslVocabulary.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"

namespace AnimBlueprintDslTestScope
{
	using namespace AnimBlueprintDslTestKit;

	constexpr EAutomationTestFlags SpecFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
}

BEGIN_DEFINE_SPEC(FAnimBlueprintDslSpec, "GraphDsl.AnimBlueprint.Domain", AnimBlueprintDslTestScope::SpecFlags)
	TUniquePtr<AnimBlueprintDslTestScope::FAnimBlueprintFixture> Fixture;
END_DEFINE_SPEC(FAnimBlueprintDslSpec)

void FAnimBlueprintDslSpec::Define()
{
	using namespace AnimBlueprintDslTestScope;

	BeforeEach([this]()
	{
		Fixture = MakeUnique<FAnimBlueprintFixture>(
			FString::Printf(TEXT("/Temp/AnimBlueprintDslTest_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	});
	AfterEach([this]()
	{
		Fixture.Reset();
	});

	It("declares a vocabulary the core accepts", [this]()
	{
		FString Error;
		TestTrue(*FString::Printf(TEXT("vocabulary validates (%s)"), *Error), ValidateDomainVocabulary(Domain().GetInfo(), Error));
	});

	It("reads a new Animation Blueprint as its AnimGraph with a Root node", [this]()
	{
		const FString Text = RaisedText(*this, Fixture->Path, FString());
		TestTrue(TEXT("has an animgraph entry"), Text.Contains(TEXT("(animgraph `AnimGraph`")));
		TestTrue(TEXT("has a Root node"), Text.Contains(TEXT("`Root`")));
	});

	It("writes a state machine with rule graphs and reads back the same canonical text", [this]()
	{
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, LocomotionDoc, FString());
		if (!TestFalse(*FString::Printf(TEXT("write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		const FString Canonical = Write.GetValue().Dsl;
		AddInfo(Canonical);
		// The input uses tabs and the canonical text uses two spaces, so the service returns the canonical text.
		const FString ExpectedCanonical =
			TEXT("(animgraph `AnimGraph`\n")
			TEXT("  (bind Locomotion (`StateMachine` :`Machine` `Locomotion`))\n")
			TEXT("  (bind Root_0 (`Root` :`Result` Locomotion)))\n")
			TEXT("\n")
			TEXT("(statemachine `Locomotion`\n")
			TEXT("  (entry `Idle`)\n")
			TEXT("  (state `Idle`\n")
			TEXT("    (bind Pose (`IdentityPose`))\n")
			TEXT("    (bind StateResult_0 (`StateResult` :`Result` Pose)))\n")
			TEXT("  (state `Walk`\n")
			TEXT("    (bind Pose (`IdentityPose`))\n")
			TEXT("    (bind StateResult_0 (`StateResult` :`Result` Pose)))\n")
			TEXT("  (transition `Idle` `Walk` :`CrossfadeDuration` 0.4 (rule (and (> (`self.Speed`) 5.0) (not (`self.bIsFalling`)))))\n")
			TEXT("  (transition `Walk` `Idle` (rule (or (< (`self.Speed`) 1.0) (> (`self.Speed`) 600.0)))))\n");
		TestEqual(TEXT("the canonical text is the pinned form"), Canonical, ExpectedCanonical);
		TestEqual(TEXT("read equals the write result"), RaisedText(*this, Fixture->Path, FString()), Canonical);

		TValueOrError<FGraphDslResult, FGraphDslError> Second = FGraphDslService::Get().Write(Domain(), Fixture->Path, Canonical, FString());
		if (TestFalse(*FString::Printf(TEXT("rewrite succeeds (%s)"), *ErrorText(Second)), Second.HasError()))
		{
			TestEqual(TEXT("canonical text is stable under a second write"), Second.GetValue().Dsl.IsEmpty() ? Canonical : Second.GetValue().Dsl, Canonical);
			TestTrue(TEXT("the service reports the canonical input as canonical"), Second.GetValue().bDslMatchesInput);
		}
	});

	It("builds the states, transitions and rule graphs the text describes", [this]()
	{
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, LocomotionDoc, FString());
		if (!TestFalse(*FString::Printf(TEXT("write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		const TArray<FEntry> Entries = CollectEntries(Fixture->Asset);
		const FEntry* Machine = FindEntry(Entries, TEXT("Locomotion"));
		if (!TestNotNull(TEXT("the Locomotion machine exists"), Machine))
		{
			return;
		}
		int32 Transitions = 0;
		for (UEdGraphNode* Node : Machine->Graph->Nodes)
		{
			if (UAnimStateTransitionNode* Transition = Cast<UAnimStateTransitionNode>(Node))
			{
				++Transitions;
				// A rule graph is owned by its transition node, never directly by the Blueprint.
				TestNotNull(TEXT("the rule graph resolves its Animation Blueprint through the outer chain"), OwningAnimBlueprint(Transition->BoundGraph));
				TestTrue(TEXT("the rule graph's outer is the transition node"), Transition->BoundGraph->GetOuter() == Transition);
			}
		}
		TestEqual(TEXT("two transitions"), Transitions, 2);
		TestTrue(TEXT("the blueprint still compiles without errors"), HasNoCompileError(Fixture->Asset));
	});

	It("writes a transition's properties and reads them back", [this]()
	{
		if (!TestFalse(TEXT("write succeeds"), FGraphDslService::Get().Write(Domain(), Fixture->Path, LocomotionDoc, FString()).HasError()))
		{
			return;
		}
		const FString Text = RaisedText(*this, Fixture->Path, FString());
		TestTrue(TEXT("the crossfade duration reads back"), Text.Contains(TEXT(":`CrossfadeDuration` 0.4")));
	});

	It("writes a conduit with a rule and the transitions through it", [this]()
	{
		const FString Doc = FString(LocomotionDoc).Replace(TEXT("\t(transition `Idle` `Walk`"),
			TEXT("\t(conduit `Gate` (rule (> (`self.Speed`) 1.0)))\n\t(transition `Idle` `Gate` (rule true))\n\t(transition `Idle` `Walk`"));
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (TestFalse(*FString::Printf(TEXT("write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			const FString Text = RaisedText(*this, Fixture->Path, FString());
			TestTrue(TEXT("the conduit reads back with its rule"), Text.Contains(TEXT("(conduit `Gate`")) && Text.Contains(TEXT("(> (`self.Speed`) 1.0)")));
			TestTrue(TEXT("the transition into the conduit reads back"), Text.Contains(TEXT("(transition `Idle` `Gate`")));
		}
	});

	It("refuses a transition to an unknown state and leaves the asset unchanged", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, LocomotionDoc))
		{
			return;
		}
		const FString Before = RaisedText(*this, Fixture->Path, FString());
		const FString Bad = FString(LocomotionDoc).Replace(TEXT("(transition `Walk` `Idle`"), TEXT("(transition `Walk` `Nowhere`"));
		TestFalse(TEXT("the bad text differs from the good text"), Bad == LocomotionDoc);
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Bad, FString());
		if (ExpectCode(*this, Write, Codes::UnknownState, "a transition to a missing state"))
		{
			TestTrue(TEXT("the refusal names the missing state"), ErrorText(Write).Contains(TEXT("Nowhere")));
		}
		TestEqual(TEXT("the asset text is unchanged"), RaisedText(*this, Fixture->Path, FString()), Before);
	});

	It("refuses a rule that reads an unknown variable", [this]()
	{
		const FString Doc = FString(LocomotionDoc).Replace(TEXT("(`self.Speed`) 5.0"), TEXT("(`self.Nope`) 5.0"));
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (TestTrue(TEXT("the write is refused"), Write.HasError()))
		{
			TestTrue(TEXT("the error names the missing variable"), ErrorText(Write).Contains(TEXT("Nope")));
		}
	});

	It("edits one rule through the shared edit path and matches a full write", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, LocomotionDoc))
		{
			return;
		}
		TValueOrError<FGraphDslResult, FGraphDslError> Read = FGraphDslService::Get().Read(Domain(), Fixture->Path, FString(), false);
		if (Read.HasError())
		{
			AddError(Read.GetError().FormatForModel());
			return;
		}
		TArray<UE::GraphDsl::FDslTextEdit> Edits;
		Edits.Add(UE::GraphDsl::FDslTextEdit{ TEXT("5.0"), TEXT("7.5"), false });
		TValueOrError<FGraphDslResult, FGraphDslError> Edited = FGraphDslService::Get().Edit(Domain(), Fixture->Path, Edits, Read.GetValue().Revision, FString());
		if (!TestFalse(*FString::Printf(TEXT("edit succeeds (%s)"), *ErrorText(Edited)), Edited.HasError()))
		{
			return;
		}

		// The same change written in full to a second asset must leave the same text behind.
		FAnimBlueprintFixture Twin(UniquePackageName(TEXT("AnimBlueprintDslTwin")));
		const FString FullText = FString(LocomotionDoc).Replace(TEXT("5.0"), TEXT("7.5"));
		TestFalse(TEXT("the full text differs from the base text"), FullText == LocomotionDoc);
		if (!WriteOk(*this, Twin.Path, FullText))
		{
			return;
		}
		const FString After = RaisedText(*this, Fixture->Path, FString());
		TestEqual(TEXT("the edited asset reads like a full write of the edited text"), After, RaisedText(*this, Twin.Path, FString()));
		TestEqual(TEXT("the edit result is the text the asset reads as"), Edited.GetValue().Dsl, After);
		TestTrue(TEXT("the edited threshold is in the rule"), After.Contains(TEXT("(> (`self.Speed`) 7.5)")));
		TestFalse(TEXT("the old threshold is gone"), After.Contains(TEXT("(> (`self.Speed`) 5.0)")));
	});

	It("refuses an edit against a revision that is out of date", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, LocomotionDoc))
		{
			return;
		}
		TValueOrError<FGraphDslResult, FGraphDslError> FirstRead = FGraphDslService::Get().Read(Domain(), Fixture->Path, FString(), false);
		if (FirstRead.HasError())
		{
			AddError(FirstRead.GetError().FormatForModel());
			return;
		}
		const FString OldRevision = FirstRead.GetValue().Revision;
		// A second write moves the revision on.
		if (!WriteOk(*this, Fixture->Path, FString(LocomotionDoc).Replace(TEXT("5.0"), TEXT("6.0"))))
		{
			return;
		}
		const FString Before = RaisedText(*this, Fixture->Path, FString());
		TArray<UE::GraphDsl::FDslTextEdit> Edits;
		Edits.Add(UE::GraphDsl::FDslTextEdit{ TEXT("6.0"), TEXT("6.5"), false });
		ExpectCode(*this, FGraphDslService::Get().Edit(Domain(), Fixture->Path, Edits, OldRevision, FString()), UE::GraphDsl::ErrorCodes::RevisionMismatch, "an edit with an old revision");
		TestEqual(TEXT("the asset text is unchanged"), RaisedText(*this, Fixture->Path, FString()), Before);
	});

	It("refuses an edit when the asset changed after it was read", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, LocomotionDoc))
		{
			return;
		}
		TValueOrError<FGraphDslResult, FGraphDslError> Read = FGraphDslService::Get().Read(Domain(), Fixture->Path, FString(), false);
		if (Read.HasError())
		{
			AddError(Read.GetError().FormatForModel());
			return;
		}
		// A change made in the editor behind the session.
		const TArray<FEntry> Entries = CollectEntries(Fixture->Asset);
		const FEntry* Machine = FindEntry(Entries, TEXT("Locomotion"));
		if (!TestNotNull(TEXT("the Locomotion machine"), Machine))
		{
			return;
		}
		bool bChanged = false;
		for (UEdGraphNode* Node : Machine->Graph->Nodes)
		{
			if (UAnimStateTransitionNode* Transition = Cast<UAnimStateTransitionNode>(Node))
			{
				Transition->CrossfadeDuration = 0.9f;
				bChanged = true;
			}
		}
		if (!TestTrue(TEXT("a transition was changed"), bChanged))
		{
			return;
		}
		TArray<UE::GraphDsl::FDslTextEdit> Edits;
		Edits.Add(UE::GraphDsl::FDslTextEdit{ TEXT("5.0"), TEXT("7.5"), false });
		ExpectCode(*this, FGraphDslService::Get().Edit(Domain(), Fixture->Path, Edits, Read.GetValue().Revision, FString()), UE::GraphDsl::ErrorCodes::StaleRevision, "an edit after the asset changed");
	});

	It("refuses an edit whose old string is missing or not unique, and keeps the session usable", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, LocomotionDoc))
		{
			return;
		}
		TValueOrError<FGraphDslResult, FGraphDslError> Read = FGraphDslService::Get().Read(Domain(), Fixture->Path, FString(), false);
		if (Read.HasError())
		{
			AddError(Read.GetError().FormatForModel());
			return;
		}
		const FString Revision = Read.GetValue().Revision;
		const FString Before = Read.GetValue().Dsl;

		TArray<UE::GraphDsl::FDslTextEdit> NotUnique;
		NotUnique.Add(UE::GraphDsl::FDslTextEdit{ TEXT("(`self.Speed`)"), TEXT("(`self.bIsFalling`)"), false });
		ExpectCode(*this, FGraphDslService::Get().Edit(Domain(), Fixture->Path, NotUnique, Revision, FString()), UE::GraphDsl::ErrorCodes::EditAnchorAmbiguous, "an old string that occurs more than once");
		TestEqual(TEXT("the asset text is unchanged after the ambiguous edit"), RaisedText(*this, Fixture->Path, FString()), Before);

		TArray<UE::GraphDsl::FDslTextEdit> Missing;
		Missing.Add(UE::GraphDsl::FDslTextEdit{ TEXT("(`self.NoSuchVariable`)"), TEXT("(`self.Speed`)"), false });
		ExpectCode(*this, FGraphDslService::Get().Edit(Domain(), Fixture->Path, Missing, Revision, FString()), UE::GraphDsl::ErrorCodes::EditAnchorMissing, "an old string that is not in the text");
		TestEqual(TEXT("the asset text is unchanged after the missing edit"), RaisedText(*this, Fixture->Path, FString()), Before);

		// The refusals left the revision valid, so a good edit with it still applies.
		TArray<UE::GraphDsl::FDslTextEdit> Good;
		Good.Add(UE::GraphDsl::FDslTextEdit{ TEXT("5.0"), TEXT("7.5"), false });
		TValueOrError<FGraphDslResult, FGraphDslError> Edited = FGraphDslService::Get().Edit(Domain(), Fixture->Path, Good, Revision, FString());
		TestFalse(*FString::Printf(TEXT("a good edit with the same revision succeeds (%s)"), *ErrorText(Edited)), Edited.HasError());
	});

	It("wires a data pin from an expression and reads it back", [this]()
	{
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, BlendDoc, FString());
		if (!TestFalse(*FString::Printf(TEXT("write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		UAnimGraphNode_Base* Blend = FindAnimNode(Fixture->Asset, TEXT("Blend"));
		if (!TestNotNull(TEXT("the blend node"), Blend))
		{
			return;
		}
		const UEdGraphPin* Alpha = Blend->FindPin(TEXT("Alpha"), EGPD_Input);
		TestTrue(TEXT("the alpha pin is wired"), Alpha && !Alpha->LinkedTo.IsEmpty());
		const FString Text = RaisedText(*this, Fixture->Path, FString());
		AddInfo(Text);
		TestTrue(TEXT("the expression reads back on the pin"), Text.Contains(TEXT(":`Alpha` (* (`self.Speed`) 0.1)")));
		TestTrue(TEXT("the blueprint compiles without errors"), HasNoCompileError(Fixture->Asset));

		// The same text writes again without touching the expression's nodes.
		const TSet<UEdGraphNode*> Before(Blend->GetGraph()->Nodes);
		TValueOrError<FGraphDslResult, FGraphDslError> Again = FGraphDslService::Get().Write(Domain(), Fixture->Path, Text, FString());
		if (TestFalse(*FString::Printf(TEXT("the read text writes back (%s)"), *ErrorText(Again)), Again.HasError()))
		{
			const TSet<UEdGraphNode*> After(Blend->GetGraph()->Nodes);
			TestTrue(TEXT("and leaves the graph as it was"), After.Includes(Before) && Before.Includes(After));
		}

		// Taking the expression out of the text clears the pin and deletes the nodes that fed it.
		const FString Without = Text.Replace(TEXT(" :`Alpha` (* (`self.Speed`) 0.1)"), TEXT(""));
		TestFalse(TEXT("the pin is dropped from the text"), Without == Text);
		if (TestFalse(TEXT("the text without it writes"), FGraphDslService::Get().Write(Domain(), Fixture->Path, Without, FString()).HasError()))
		{
			const UEdGraphPin* Cleared = FindAnimNode(Fixture->Asset, TEXT("Blend"))->FindPin(TEXT("Alpha"), EGPD_Input);
			TestTrue(TEXT("the alpha pin is no longer wired"), Cleared && Cleared->LinkedTo.IsEmpty());
			int32 PureNodes = 0;
			for (UEdGraphNode* Node : Blend->GetGraph()->Nodes)
			{
				PureNodes += Node->IsA<UAnimGraphNode_Base>() ? 0 : 1;
			}
			TestEqual(TEXT("no expression node is left"), PureNodes, 0);
		}
	});

	It("wires a pin that a property of the same node shows, in one write", [this]()
	{
		// The alpha pin of an offset node stays hidden until the alpha input type is Bool, and the text sets both.
		const FString Doc = TEXT(
			"(animgraph `AnimGraph`\n"
			"\t(bind A (`IdentityPose`))\n"
			"\t(bind Offset (`RotationOffsetBlendSpace` :`BasePose` A :`AlphaInputType` Bool :`bAlphaBoolEnabled` (not (`self.bIsFalling`))))\n"
			"\t(bind Root_0 (`Root` :`Result` Offset)))\n");
		const TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (!TestFalse(*FString::Printf(TEXT("write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		UAnimGraphNode_Base* Offset = FindAnimNode(Fixture->Asset, TEXT("Offset"));
		if (!TestNotNull(TEXT("the offset node"), Offset))
		{
			return;
		}
		const UEdGraphPin* Enabled = Offset->FindPin(TEXT("bAlphaBoolEnabled"), EGPD_Input);
		TestTrue(TEXT("the pin is shown and wired"), Enabled && !Enabled->bHidden && !Enabled->LinkedTo.IsEmpty());
		const FString Text = RaisedText(*this, Fixture->Path, FString());
		TestTrue(TEXT("the alpha input type reads back as Bool"), Text.Contains(TEXT(":`AlphaInputType` Bool")));
		TestTrue(TEXT("the expression reads back on the pin"), Text.Contains(TEXT(":`bAlphaBoolEnabled` (not (`self.bIsFalling`))")));
		const UEdGraphPin* BasePose = Offset->FindPin(TEXT("BasePose"), EGPD_Input);
		TestTrue(TEXT("the base pose is still linked"), BasePose && !BasePose->LinkedTo.IsEmpty());
		// The read text writes again without touching the graph or hiding the pin.
		const TSet<UEdGraphNode*> Before(Offset->GetGraph()->Nodes);
		const TValueOrError<FGraphDslResult, FGraphDslError> Again = FGraphDslService::Get().Write(Domain(), Fixture->Path, Text, FString());
		if (TestFalse(*FString::Printf(TEXT("the read text writes back (%s)"), *ErrorText(Again)), Again.HasError()))
		{
			const TSet<UEdGraphNode*> After(Offset->GetGraph()->Nodes);
			TestTrue(TEXT("and leaves the graph as it was"), After.Includes(Before) && Before.Includes(After));
			const UEdGraphPin* EnabledAgain = Offset->FindPin(TEXT("bAlphaBoolEnabled"), EGPD_Input);
			TestTrue(TEXT("and the pin is still shown and wired"), EnabledAgain && !EnabledAgain->bHidden && !EnabledAgain->LinkedTo.IsEmpty());
		}
	});

	It("wires a pin that a property of the same node shows, whatever the keyword order", [this]()
	{
		const FString Doc = TEXT(
			"(animgraph `AnimGraph`\n"
			"\t(bind A (`IdentityPose`))\n"
			"\t(bind Offset (`RotationOffsetBlendSpace` :`BasePose` A :`bAlphaBoolEnabled` (not (`self.bIsFalling`)) :`AlphaInputType` Bool))\n"
			"\t(bind Root_0 (`Root` :`Result` Offset)))\n");
		const TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (!TestFalse(*FString::Printf(TEXT("write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		const UAnimGraphNode_Base* Offset = FindAnimNode(Fixture->Asset, TEXT("Offset"));
		const UEdGraphPin* Enabled = Offset != nullptr ? Offset->FindPin(TEXT("bAlphaBoolEnabled"), EGPD_Input) : nullptr;
		TestTrue(TEXT("the pin is shown and wired"), Enabled && !Enabled->bHidden && !Enabled->LinkedTo.IsEmpty());
	});

	It("clears what fed a pin that the same write hides", [this]()
	{
		// The alpha pin is fed first. Switching the alpha input type to Bool hides it, and the new text does not feed it any more.
		const FString Fed = TEXT(
			"(animgraph `AnimGraph`\n"
			"\t(bind A (`IdentityPose`))\n"
			"\t(bind Offset (`RotationOffsetBlendSpace` :`BasePose` A :`Alpha` (* (`self.Speed`) 0.1)))\n"
			"\t(bind Root_0 (`Root` :`Result` Offset)))\n");
		const TValueOrError<FGraphDslResult, FGraphDslError> First = FGraphDslService::Get().Write(Domain(), Fixture->Path, Fed, FString());
		if (!TestFalse(*FString::Printf(TEXT("the fed pin writes (%s)"), *ErrorText(First)), First.HasError()))
		{
			return;
		}
		const FString Switched = TEXT(
			"(animgraph `AnimGraph`\n"
			"\t(bind A (`IdentityPose`))\n"
			"\t(bind Offset (`RotationOffsetBlendSpace` :`BasePose` A :`AlphaInputType` Bool :`bAlphaBoolEnabled` (not (`self.bIsFalling`))))\n"
			"\t(bind Root_0 (`Root` :`Result` Offset)))\n");
		const TValueOrError<FGraphDslResult, FGraphDslError> Second = FGraphDslService::Get().Write(Domain(), Fixture->Path, Switched, FString());
		if (!TestFalse(*FString::Printf(TEXT("the switch writes (%s)"), *ErrorText(Second)), Second.HasError()))
		{
			return;
		}
		UAnimGraphNode_Base* Offset = FindAnimNode(Fixture->Asset, TEXT("Offset"));
		if (TestNotNull(TEXT("the offset node"), Offset))
		{
			const UEdGraphPin* Alpha = Offset->FindPin(TEXT("Alpha"), EGPD_Input);
			TestTrue(TEXT("the alpha pin is hidden"), Alpha && Alpha->bHidden);
			TestTrue(TEXT("and nothing feeds it"), Alpha && Alpha->LinkedTo.IsEmpty());
			int32 PureNodes = 0;
			for (UEdGraphNode* Node : Offset->GetGraph()->Nodes)
			{
				PureNodes += Node->IsA<UAnimGraphNode_Base>() ? 0 : 1;
			}
			// The nodes of the bool expression are the only ones left: the multiply and the read of Speed went with the old wire.
			TestEqual(TEXT("no node of the old expression is left"), PureNodes, 2);
		}
	});

	It("refuses an expression for a hidden pin that no property of the node shows", [this]()
	{
		// The alpha input type stays at its default, so the bool alpha pin stays hidden.
		const FString Doc = TEXT(
			"(animgraph `AnimGraph`\n"
			"\t(bind A (`IdentityPose`))\n"
			"\t(bind Offset (`RotationOffsetBlendSpace` :`BasePose` A :`bAlphaBoolEnabled` (not (`self.bIsFalling`))))\n"
			"\t(bind Root_0 (`Root` :`Result` Offset)))\n");
		ExpectRefusedUnchanged(*this, Fixture->Path, Doc, Codes::PinValueRejected, "an expression for a hidden pin");
		const TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (TestTrue(TEXT("the write is refused again"), Write.HasError()))
		{
			TestTrue(*FString::Printf(TEXT("naming the hidden pin (%s)"), *ErrorText(Write)), ErrorText(Write).Contains(TEXT("is hidden on this node")));
		}
	});

	It("refuses a hidden pin whose enabling property cannot be written", [this]()
	{
		const FString Doc = TEXT(
			"(animgraph `AnimGraph`\n"
			"\t(bind A (`IdentityPose`))\n"
			"\t(bind Offset (`RotationOffsetBlendSpace` :`BasePose` A :`AlphaInputType` Bogus :`bAlphaBoolEnabled` (not (`self.bIsFalling`))))\n"
			"\t(bind Root_0 (`Root` :`Result` Offset)))\n");
		ExpectRefusedUnchanged(*this, Fixture->Path, Doc, Codes::PinValueRejected, "an alpha input type that does not exist");
	});

	It("shares a sub-expression between data pins as one node", [this]()
	{
		const FString Doc = FString(TEXT(
			"(animgraph `AnimGraph`\n"
			"\t(bind A (`IdentityPose`))\n"
			"\t(bind B (`IdentityPose`))\n"
			"\t(bind C (`IdentityPose`))\n"
			"\t(bind Fast (* (`self.Speed`) 0.1))\n"
			"\t(bind Blend1 (`TwoWayBlend` :`A` A :`B` B :`Alpha` Fast))\n"
			"\t(bind Blend2 (`TwoWayBlend` :`A` Blend1 :`B` C :`Alpha` Fast))\n"
			"\t(bind Root_0 (`Root` :`Result` Blend2)))\n"));
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (TestFalse(*FString::Printf(TEXT("write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			const UEdGraphPin* First = FindAnimNode(Fixture->Asset, TEXT("Blend1"))->FindPin(TEXT("Alpha"), EGPD_Input);
			const UEdGraphPin* Second = FindAnimNode(Fixture->Asset, TEXT("Blend2"))->FindPin(TEXT("Alpha"), EGPD_Input);
			TestTrue(TEXT("both pins read the same node"), First && Second && !First->LinkedTo.IsEmpty() && !Second->LinkedTo.IsEmpty()
				&& First->LinkedTo[0]->GetOwningNode() == Second->LinkedTo[0]->GetOwningNode());
			const FString Text = RaisedText(*this, Fixture->Path, FString());
			AddInfo(Text);
			TestTrue(TEXT("the shared expression reads back as a bind"), Text.Contains(TEXT("(bind _")));
		}
	});

	It("reads a pin whose expression it cannot spell as a marker and leaves it wired", [this]()
	{
		if (!TestFalse(TEXT("base write succeeds"), FGraphDslService::Get().Write(Domain(), Fixture->Path, BlendDoc, FString()).HasError()))
		{
			return;
		}
		UAnimGraphNode_Base* Blend = FindAnimNode(Fixture->Asset, TEXT("Blend"));
		UEdGraph* Graph = Blend->GetGraph();
		// A transition getter that names no state has no spelling; the editor allows it only as a blank node.
		UK2Node_TransitionRuleGetter* Getter = NewObject<UK2Node_TransitionRuleGetter>(Graph);
		Getter->GetterType = ETransitionGetter::ArbitraryState_GetBlendWeight;
		Graph->AddNode(Getter, false, false);
		Getter->CreateNewGuid();
		Getter->PostPlacedNewNode();
		Getter->AllocateDefaultPins();
		UEdGraphPin* Alpha = Blend->FindPin(TEXT("Alpha"), EGPD_Input);
		Alpha->BreakAllPinLinks();
		Graph->GetSchema()->TryCreateConnection(Getter->GetOutputPin(), Alpha);

		const FString Text = RaisedText(*this, Fixture->Path, FString());
		TestTrue(TEXT("the pin reads as a marker"), Text.Contains(TEXT(":`Alpha` (opaque unspellable ")));
		if (TestFalse(TEXT("the text writes back"), FGraphDslService::Get().Write(Domain(), Fixture->Path, Text, FString()).HasError()))
		{
			const UEdGraphPin* Still = FindAnimNode(Fixture->Asset, TEXT("Blend"))->FindPin(TEXT("Alpha"), EGPD_Input);
			TestTrue(TEXT("and the pin is still wired to the getter"), Still && !Still->LinkedTo.IsEmpty() && Still->LinkedTo[0]->GetOwningNode() == Getter);
		}
	});

	It("gives each data pin its own result when one pin of the graph cannot be spelled", [this]()
	{
		const FString Doc = TEXT(
			"(animgraph `AnimGraph`\n"
			"\t(bind A (`IdentityPose`))\n"
			"\t(bind B (`IdentityPose`))\n"
			"\t(bind C (`IdentityPose`))\n"
			"\t(bind Blend1 (`TwoWayBlend` :`A` A :`B` B :`Alpha` (* (`self.Speed`) 0.1)))\n"
			"\t(bind Blend2 (`TwoWayBlend` :`A` Blend1 :`B` C :`Alpha` 0.5))\n"
			"\t(bind Root_0 (`Root` :`Result` Blend2)))\n");
		if (!TestFalse(TEXT("the base write succeeds"), FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString()).HasError()))
		{
			return;
		}
		UAnimGraphNode_Base* Blend2 = FindAnimNode(Fixture->Asset, TEXT("Blend2"));
		UEdGraph* Graph = Blend2->GetGraph();
		// A getter that names no state has no spelling, and it feeds the second blend only.
		UK2Node_TransitionRuleGetter* Getter = NewObject<UK2Node_TransitionRuleGetter>(Graph);
		Getter->GetterType = ETransitionGetter::ArbitraryState_GetBlendWeight;
		Graph->AddNode(Getter, false, false);
		Getter->CreateNewGuid();
		Getter->PostPlacedNewNode();
		Getter->AllocateDefaultPins();
		Graph->GetSchema()->TryCreateConnection(Getter->GetOutputPin(), Blend2->FindPin(TEXT("Alpha"), EGPD_Input));

		const FString Text = RaisedText(*this, Fixture->Path, FString());
		TestTrue(TEXT("the pin that cannot be spelled reads as a marker"), Text.Contains(TEXT(":`Alpha` (opaque unspellable ")));
		TestTrue(TEXT("and the other pin still reads as its expression"), Text.Contains(TEXT("(* (`self.Speed`) 0.1)")));
		TestEqual(TEXT("only one marker"), Text.Len() - Text.Replace(TEXT("(opaque"), TEXT("")).Len(), FString(TEXT("(opaque")).Len());
		if (TestFalse(TEXT("the text writes back"), FGraphDslService::Get().Write(Domain(), Fixture->Path, Text, FString()).HasError()))
		{
			const UEdGraphPin* Marked = FindAnimNode(Fixture->Asset, TEXT("Blend2"))->FindPin(TEXT("Alpha"), EGPD_Input);
			TestTrue(TEXT("the marked pin is still wired to the getter"), Marked && !Marked->LinkedTo.IsEmpty() && Marked->LinkedTo[0]->GetOwningNode() == Getter);
			const UEdGraphPin* Spelled = FindAnimNode(Fixture->Asset, TEXT("Blend1"))->FindPin(TEXT("Alpha"), EGPD_Input);
			TestTrue(TEXT("and the spelled pin is still wired"), Spelled && !Spelled->LinkedTo.IsEmpty());
		}
	});

	It("writes a state alias and a transition from it", [this]()
	{
		const FString Doc = FString(LocomotionDoc).Replace(TEXT("\t(transition `Idle` `Walk`"),
			TEXT("\t(alias `AnyMove` :`bGlobalAlias` false (of `Idle` `Walk`))\n\t(transition `AnyMove` `Idle` (rule false))\n\t(transition `Idle` `Walk`"));
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (TestFalse(*FString::Printf(TEXT("write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			const FString Text = RaisedText(*this, Fixture->Path, FString());
			AddInfo(Text);
			TestTrue(TEXT("the alias reads back with its states"), Text.Contains(TEXT("(alias `AnyMove`")) && Text.Contains(TEXT("(of `Idle` `Walk`)")));
			TestTrue(TEXT("the transition from the alias reads back"), Text.Contains(TEXT("(transition `AnyMove` `Idle`")));
			TestTrue(TEXT("the blueprint compiles without errors"), HasNoCompileError(Fixture->Asset));
		}
	});
	It("describes an anim graph node type's schema", [this]()
	{
		TValueOrError<FString, FGraphDslError> Schema = FGraphDslService::Get().NodeSchema(Domain(), Fixture->Path, TEXT("SequencePlayer"));
		if (TestFalse(TEXT("the schema is returned"), Schema.HasError()))
		{
			TestTrue(TEXT("it names the node type"), Schema.GetValue().Contains(TEXT("SequencePlayer")));
		}
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
