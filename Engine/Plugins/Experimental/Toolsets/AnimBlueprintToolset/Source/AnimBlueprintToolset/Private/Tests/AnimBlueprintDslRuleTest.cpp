// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimBlueprintDslTestKit.h"
#include "Animation/AnimNode_TransitionResult.h"
#include "AnimGraphEditorUtils.h"

#include "AnimGraphNode_SequencePlayer.h"
#include "AnimGraphNode_StateMachine.h"
#include "AnimGraphNode_TransitionResult.h"
#include "EdGraphNode_Comment.h"
#include "K2Node_VariableGet.h"
#include "AnimStateNode.h"
#include "AnimStateTransitionNode.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimInstance.h"
#include "AnimationStateMachineGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "GraphDsl/DslTextEdits.h"
#include "GraphDsl/GraphDslService.h"
#include "GraphDsl/GraphDslTestKit.h"
#include "GraphDsl/GraphDslVocabulary.h"
#include "K2Node_TransitionRuleGetter.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"

namespace AnimBlueprintDslRuleTestScope
{
	using namespace AnimBlueprintDslTestKit;

	constexpr EAutomationTestFlags SpecFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// The text with the (rule ...) of the transition From to To replaced by (rule Body).
	FString ReplaceRule(const FString& Text, const FString& From, const FString& To, const FString& Body)
	{
		const FString Head = FString::Printf(TEXT("(transition `%s` `%s`"), *From, *To);
		const int32 At = Text.Find(Head, ESearchCase::CaseSensitive);
		if (At == INDEX_NONE)
		{
			return Text;
		}
		const int32 RuleAt = Text.Find(TEXT("(rule"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At);
		int32 Depth = 0;
		int32 End = RuleAt;
		for (; End < Text.Len(); ++End)
		{
			if (Text[End] == TEXT('('))
			{
				++Depth;
			}
			else if (Text[End] == TEXT(')') && --Depth == 0)
			{
				break;
			}
		}
		return Text.Left(RuleAt) + TEXT("(rule ") + Body + TEXT(")") + Text.Mid(End + 1);
	}

	// What Read gives now with the two rules of the fixture's machine replaced.
	FString WithRules(FAutomationSpecBase& Spec, const FMachineFixture& Fixture, const FString& Forward, const FString& Back)
	{
		return ReplaceRule(ReplaceRule(RaisedText(Spec, Fixture.Path, FString()), TEXT("Idle"), TEXT("Walk"), Forward), TEXT("Walk"), TEXT("Idle"), Back);
	}
}

BEGIN_DEFINE_SPEC(FAnimBlueprintDslRuleSpec, "GraphDsl.AnimBlueprint.Rules", AnimBlueprintDslRuleTestScope::SpecFlags)
	TUniquePtr<AnimBlueprintDslTestKit::FMachineFixture> Fixture;
END_DEFINE_SPEC(FAnimBlueprintDslRuleSpec)

void FAnimBlueprintDslRuleSpec::Define()
{
	using namespace AnimBlueprintDslRuleTestScope;

	BeforeEach([this]()
	{
		Fixture = MakeUnique<FMachineFixture>(
			FString::Printf(TEXT("/Temp/AnimBlueprintDslRuleTest_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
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

	It("reads each transition of a new state machine as a rule that never fires", [this]()
	{
		const FString Text = RaisedText(*this, Fixture->Path, FString());
		TestTrue(TEXT("the machine is an entry"), Text.Contains(FString::Printf(TEXT("(statemachine `%s`"), *Fixture->MachineName())));
		TestTrue(TEXT("the states read"), Text.Contains(TEXT("(state `Idle`")) && Text.Contains(TEXT("(state `Walk`")));
		TestTrue(TEXT("the forward transition reads"), Text.Contains(TEXT("(transition `Idle` `Walk`")));
		TestTrue(TEXT("the back transition reads"), Text.Contains(TEXT("(transition `Walk` `Idle`")));
		int32 FalseRules = 0;
		for (int32 At = Text.Find(TEXT("(rule false)")); At != INDEX_NONE; At = Text.Find(TEXT("(rule false)"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At + 1))
		{
			++FalseRules;
		}
		TestEqual(TEXT("both rules never fire"), FalseRules, 2);
	});

	It("writes rules and reads back the same canonical text", [this]()
	{
		const FString Doc = WithRules(*this, *Fixture,
			TEXT("(and (> (`self.Speed`) 5.0) (not (`self.bIsFalling`)))"), TEXT("(< (`self.Speed`) 1.0)"));
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (!TestFalse(*FString::Printf(TEXT("write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		const FString Canonical = Write.GetValue().Dsl.IsEmpty() ? Doc : Write.GetValue().Dsl;
		TestEqual(TEXT("read equals the write result"), RaisedText(*this, Fixture->Path, FString()), Canonical);

		TValueOrError<FGraphDslResult, FGraphDslError> Second = FGraphDslService::Get().Write(Domain(), Fixture->Path, Canonical, FString());
		if (TestFalse(*FString::Printf(TEXT("rewrite succeeds (%s)"), *ErrorText(Second)), Second.HasError()))
		{
			TestEqual(TEXT("canonical text is stable under a second write"), Second.GetValue().Dsl.IsEmpty() ? Canonical : Second.GetValue().Dsl, Canonical);
		}

		UAnimStateTransitionNode* Forward = Fixture->Transition(TEXT("Idle"), TEXT("Walk"));
		if (TestNotNull(TEXT("the forward transition"), Forward))
		{
			TestNotNull(TEXT("the rule graph resolves its Animation Blueprint through the outer chain"), OwningAnimBlueprint(Forward->BoundGraph));
			for (UEdGraphNode* Node : Forward->BoundGraph->Nodes)
			{
				if (const UAnimGraphNode_TransitionResult* Result = Cast<UAnimGraphNode_TransitionResult>(Node))
				{
					const UEdGraphPin* Pin = Result->FindPin(TEXT("bCanEnterTransition"), EGPD_Input);
					TestTrue(TEXT("the result node's pin is wired to the expression"), Pin && !Pin->LinkedTo.IsEmpty());
				}
			}
		}
		TestTrue(TEXT("the blueprint still compiles without errors"), HasNoCompileError(Fixture->Asset));
	});

	It("writes a shared sub-expression as a bind and reads it back as one", [this]()
	{
		const FString Doc = WithRules(*this, *Fixture, TEXT("(bind fast (> (`self.Speed`) 5.0)) (and fast (not fast))"), TEXT("false"));
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (TestFalse(*FString::Printf(TEXT("write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			const FString Text = RaisedText(*this, Fixture->Path, FString());
			TestTrue(TEXT("the shared comparison reads back as a bind"), Text.Contains(TEXT("(rule (bind ")));
		}
	});

	It("reads and writes the transition getters, naming the player by its bind", [this]()
	{
		const UAnimGraphNode_SequencePlayer* Player = Fixture->Player();
		if (!TestNotNull(TEXT("a player in the first state"), Player))
		{
			return;
		}
		const FString Bind = BindNameFor(Player);
		const FString Doc = WithRules(*this, *Fixture,
			FString::Printf(TEXT("(and (< (`TransitionGetter|TimeRemaining@%s`) 0.2) (> (`TransitionGetter|ElapsedStateTime`) 0.5))"), *Bind), TEXT("false"));
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		if (TestFalse(*FString::Printf(TEXT("write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			const FString Text = RaisedText(*this, Fixture->Path, FString());
			TestTrue(TEXT("the player getter reads back under its bind name"), Text.Contains(FString::Printf(TEXT("TransitionGetter|TimeRemaining@%s`"), *Bind)));
			TestTrue(TEXT("the state getter reads back"), Text.Contains(TEXT("TransitionGetter|ElapsedStateTime")));
			TestFalse(TEXT("the object name prefix is not spelled"), Text.Contains(TEXT("@AnimGraphNode_")));
			TestTrue(TEXT("the blueprint compiles without errors"), HasNoCompileError(Fixture->Asset));
		}
	});

	It("keeps the nodes of a rule the text leaves as it is", [this]()
	{
		const FString Doc = WithRules(*this, *Fixture, TEXT("(> (`self.Speed`) 5.0)"), TEXT("(< (`self.Speed`) 1.0)"));
		if (!TestFalse(TEXT("the base write succeeds"), FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString()).HasError()))
		{
			return;
		}
		UAnimStateTransitionNode* Forward = Fixture->Transition(TEXT("Idle"), TEXT("Walk"));
		UAnimStateTransitionNode* Back = Fixture->Transition(TEXT("Walk"), TEXT("Idle"));
		const TSet<UEdGraphNode*> ForwardNodes(Forward->BoundGraph->Nodes);
		const TSet<UEdGraphNode*> BackNodes(Back->BoundGraph->Nodes);
		const FString Changed = WithRules(*this, *Fixture, TEXT("(> (`self.Speed`) 5.0)"), TEXT("(< (`self.Speed`) 2.0)"));
		if (TestFalse(TEXT("the rewrite succeeds"), FGraphDslService::Get().Write(Domain(), Fixture->Path, Changed, FString()).HasError()))
		{
			const TSet<UEdGraphNode*> ForwardAfter(Forward->BoundGraph->Nodes);
			const TSet<UEdGraphNode*> BackAfter(Back->BoundGraph->Nodes);
			TestTrue(TEXT("the unchanged rule keeps its nodes"), ForwardAfter.Includes(ForwardNodes) && ForwardNodes.Includes(ForwardAfter));
			TestFalse(TEXT("the changed rule is rebuilt"), BackAfter.Includes(BackNodes) && BackNodes.Includes(BackAfter));
		}
	});

	It("reads the rule of an automatic transition as an expression and writes it back unchanged", [this]()
	{
		UAnimStateTransitionNode* Forward = Fixture->Transition(TEXT("Idle"), TEXT("Walk"));
		Forward->bAutomaticRuleBasedOnSequencePlayerInState = true;
		const TSet<UEdGraphNode*> ForwardNodes(Forward->BoundGraph->Nodes);

		const FString Text = RaisedText(*this, Fixture->Path, FString());
		TestFalse(TEXT("no rule reads as a marker"), Text.Contains(TEXT("(opaque")));
		TestTrue(TEXT("the transition carries its automatic property"), Text.Contains(TEXT(":`bAutomaticRuleBasedOnSequencePlayerInState` true")));
		TValueOrError<FGraphDslResult, FGraphDslError> Same = FGraphDslService::Get().Write(Domain(), Fixture->Path, Text, FString());
		if (TestFalse(*FString::Printf(TEXT("the text writes back (%s)"), *ErrorText(Same)), Same.HasError()))
		{
			TestTrue(TEXT("and the rule's nodes are untouched"), TSet<UEdGraphNode*>(Forward->BoundGraph->Nodes).Includes(ForwardNodes));
		}
	});

	It("reads and edits a rule that transitions share, through the name they share it under", [this]()
	{
		UAnimStateTransitionNode* Forward = Fixture->Transition(TEXT("Idle"), TEXT("Walk"));
		UAnimStateTransitionNode* Back = Fixture->Transition(TEXT("Walk"), TEXT("Idle"));
		if (!TestTrue(TEXT("two transitions"), Forward && Back) || Forward == nullptr || Back == nullptr)
		{
			return;
		}
		// One rule graph for both, as the editor makes it.
		Forward->MakeRulesShareable(TEXT("Moves"));
		Back->UseSharedRules(Forward);
		TestTrue(TEXT("they hold one graph"), Forward->BoundGraph == Back->BoundGraph);

		const FString Text = RaisedText(*this, Fixture->Path, FString());
		TestFalse(TEXT("the shared rule is not a marker"), Text.Contains(TEXT("(opaque")));
		int32 Names = 0;
		for (int32 At = Text.Find(TEXT(":`SharedRules` \"Moves\""), ESearchCase::CaseSensitive); At != INDEX_NONE;
			At = Text.Find(TEXT(":`SharedRules` \"Moves\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, At + 1))
		{
			++Names;
		}
		TestEqual(TEXT("both transitions name the share"), Names, 2);
		TestTrue(TEXT("the text writes back"), !FGraphDslService::Get().Write(Domain(), Fixture->Path, Text, FString()).HasError());
		TestTrue(TEXT("and they still share"), Forward->BoundGraph == Back->BoundGraph && Forward->bSharedRules);

		// The same new rule in both changes the one graph.
		const FString Changed = WithRules(*this, *Fixture, TEXT("(< (`self.Speed`) 2.0)"), TEXT("(< (`self.Speed`) 2.0)"));
		if (TestFalse(TEXT("an edit spelled the same in both succeeds"), FGraphDslService::Get().Write(Domain(), Fixture->Path, Changed, FString()).HasError()))
		{
			TestTrue(TEXT("and the graph both hold reads the new rule"), RaisedText(*this, Fixture->Path, FString()).Contains(TEXT("(rule (< (`self.Speed`) 2.0))")));
			TestTrue(TEXT("still one graph"), Forward->BoundGraph == Back->BoundGraph);
		}

		// Spelled two ways, they are not one rule.
		const FString TwoWays = WithRules(*this, *Fixture, TEXT("(< (`self.Speed`) 2.0)"), TEXT("(> (`self.Speed`) 9.0)"));
		TValueOrError<FGraphDslResult, FGraphDslError> Refused = FGraphDslService::Get().Write(Domain(), Fixture->Path, TwoWays, FString());
		ExpectCode(*this, Refused, Codes::MalformedForm, "a shared rule spelled two ways");

		// Leaving the name off one of them ends the sharing for it, and the text gives it its own rule.
		const FString Apart = ReplaceRule(Text, TEXT("Walk"), TEXT("Idle"), TEXT("true")).Replace(TEXT(" :`SharedRules` \"Moves\""), TEXT(""), ESearchCase::CaseSensitive);
		if (TestFalse(TEXT("unsharing one succeeds"), FGraphDslService::Get().Write(Domain(), Fixture->Path, Apart, FString()).HasError()))
		{
			TestTrue(TEXT("the two no longer hold one graph"), Forward->BoundGraph != Back->BoundGraph);
		}
	});

	It("refuses a write of the logic type, which the editor changes with the blend graph it needs", [this]()
	{
		const FString Text = RaisedText(*this, Fixture->Path, FString());
		const FString Custom = Text.Replace(TEXT("(transition `Idle` `Walk`"), TEXT("(transition `Idle` `Walk` :`LogicType` TLT_Custom"), ESearchCase::CaseSensitive);
		ExpectCode(*this, FGraphDslService::Get().Write(Domain(), Fixture->Path, Custom, FString()), Codes::UnknownProperty, "the logic type of a transition");
	});

	It("keeps a shared rule in the Blueprint when the transition that made it is removed", [this]()
	{
		UAnimStateTransitionNode* Forward = Fixture->Transition(TEXT("Idle"), TEXT("Walk"));
		UAnimStateTransitionNode* Back = Fixture->Transition(TEXT("Walk"), TEXT("Idle"));
		if (!TestTrue(TEXT("two transitions"), Forward && Back) || Forward == nullptr || Back == nullptr)
		{
			return;
		}
		Forward->MakeRulesShareable(TEXT("Moves"));
		Back->UseSharedRules(Forward);
		TestTrue(TEXT("the first transition made the graph"), Forward->BoundGraph != nullptr && Forward->BoundGraph->GetOuter() == Forward);

		// The text drops the transition that owns the graph and keeps the other.
		const FString Text = RaisedText(*this, Fixture->Path, FString());
		const int32 At = Text.Find(TEXT("(transition `Idle` `Walk`"), ESearchCase::CaseSensitive);
		if (!TestTrue(TEXT("the first transition is in the text"), At != INDEX_NONE))
		{
			return;
		}
		int32 Depth = 0;
		int32 End = At;
		for (; End < Text.Len(); ++End)
		{
			Depth += Text[End] == TEXT('(') ? 1 : Text[End] == TEXT(')') ? -1 : 0;
			if (Depth == 0)
			{
				break;
			}
		}
		const FString Without = Text.Left(At) + Text.Mid(End + 1);
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Without, FString());
		if (!TestFalse(*FString::Printf(TEXT("the write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		const UAnimStateTransitionNode* Kept = Fixture->Transition(TEXT("Walk"), TEXT("Idle"));
		if (TestNotNull(TEXT("the other transition is still there"), Kept) && Kept != nullptr && TestNotNull(TEXT("with a rule graph"), Kept->BoundGraph.Get()))
		{
			TestNotNull(TEXT("that still belongs to the Blueprint"), Kept->BoundGraph->GetTypedOuter<UBlueprint>());
		}
	});

	It("still reads a rule it cannot spell as an opaque marker, and refuses to overwrite or to trust a stale one", [this]()
	{
		const UAnimGraphNode_SequencePlayer* Player = Fixture->Player();
		UAnimStateTransitionNode* Forward = Fixture->Transition(TEXT("Idle"), TEXT("Walk"));
		if (!TestTrue(TEXT("a transition and a player"), Player && Forward) || Player == nullptr || Forward == nullptr)
		{
			return;
		}
		const FString WithGetter = WithRules(*this, *Fixture, FString::Printf(TEXT("(< (`TransitionGetter|TimeRemaining@%s`) 0.2)"), *BindNameFor(Player)), TEXT("false"));
		if (!TestFalse(TEXT("the getter rule writes"), FGraphDslService::Get().Write(Domain(), Fixture->Path, WithGetter, FString()).HasError()))
		{
			return;
		}
		for (UEdGraphNode* Node : Forward->BoundGraph->Nodes)
		{
			if (UK2Node_TransitionRuleGetter* Getter = Cast<UK2Node_TransitionRuleGetter>(Node))
			{
				Getter->AssociatedAnimAssetPlayerNode = nullptr;
			}
		}
		const TSet<UEdGraphNode*> ForwardNodes(Forward->BoundGraph->Nodes);
		const FString Text = RaisedText(*this, Fixture->Path, FString());
		TestTrue(TEXT("the rule reads as a marker"), Text.Contains(TEXT("(rule (opaque unspellable ")));
		TValueOrError<FGraphDslResult, FGraphDslError> Same = FGraphDslService::Get().Write(Domain(), Fixture->Path, Text, FString());
		if (TestFalse(*FString::Printf(TEXT("the text writes back (%s)"), *ErrorText(Same)), Same.HasError()))
		{
			TestTrue(TEXT("and the rule's nodes are untouched"), TSet<UEdGraphNode*>(Forward->BoundGraph->Nodes).Includes(ForwardNodes));
		}
		const FString Stale = Text.Replace(TEXT("(opaque unspellable"), TEXT("(opaque bound"));
		TValueOrError<FGraphDslResult, FGraphDslError> StaleWrite = FGraphDslService::Get().Write(Domain(), Fixture->Path, Stale, FString());
		ExpectCode(*this, StaleWrite, Codes::StaleRule, "a marker of another kind");
	});

	It("reads a rule bound to a property as a property access, and binds and unbinds it from the text", [this]()
	{
		UAnimStateTransitionNode* Forward = Fixture->Transition(TEXT("Idle"), TEXT("Walk"));
		if (!TestNotNull(TEXT("a transition"), Forward))
		{
			return;
		}
		UAnimGraphNode_TransitionResult* Result = nullptr;
		for (UEdGraphNode* Node : Forward->BoundGraph->Nodes)
		{
			Result = Cast<UAnimGraphNode_TransitionResult>(Node) ? Cast<UAnimGraphNode_TransitionResult>(Node) : Result;
		}
		if (!TestNotNull(TEXT("its result node"), Result))
		{
			return;
		}
		check(Result);
		const FName Pin = GET_MEMBER_NAME_CHECKED(FAnimNode_TransitionResult, bCanEnterTransition);

		// What the editor does when the pin is bound in the details panel.
		FString BindError;
		if (!TestTrue(*FString::Printf(TEXT("the pin binds to a variable (%s)"), *BindError), FAnimGraphEditorUtils::SetPropertyBinding(*Result, Pin, { TEXT("bIsFalling") }, NAME_None, BindError)))
		{
			return;
		}
		TestTrue(TEXT("and is bound"), Result->HasBinding(Pin));

		const FString Text = RaisedText(*this, Fixture->Path, FString());
		TestTrue(TEXT("the rule reads as the property access"), Text.Contains(TEXT("(rule (`PropertyAccess|bIsFalling`))")));
		TestFalse(TEXT("and not as a marker"), Text.Contains(TEXT("(opaque")));
		TValueOrError<FGraphDslResult, FGraphDslError> Same = FGraphDslService::Get().Write(Domain(), Fixture->Path, Text, FString());
		TestFalse(*FString::Printf(TEXT("the text writes back (%s)"), *ErrorText(Same)), Same.HasError());
		TestTrue(TEXT("and the pin is still bound"), Result->HasBinding(Pin));

		// A property of another type is refused, and so is one that is not there.
		TValueOrError<FGraphDslResult, FGraphDslError> WrongType = FGraphDslService::Get().Write(Domain(), Fixture->Path, ReplaceRule(Text, TEXT("Idle"), TEXT("Walk"), TEXT("(`PropertyAccess|Speed`)")), FString());
		if (TestTrue(TEXT("a real cannot be the condition"), WrongType.HasError()))
		{
			TestTrue(TEXT("and the refusal says why"), ErrorText(WrongType).Contains(TEXT("not compatible")));
		}
		TValueOrError<FGraphDslResult, FGraphDslError> Missing = FGraphDslService::Get().Write(Domain(), Fixture->Path, ReplaceRule(Text, TEXT("Idle"), TEXT("Walk"), TEXT("(`PropertyAccess|NoSuchName`)")), FString());
		TestTrue(TEXT("a name that is not there is refused"), Missing.HasError());
		TestTrue(TEXT("and the binding is as it was"), Result->HasBinding(Pin));

		// Any other rule is nodes, and the pin gives up its binding.
		TValueOrError<FGraphDslResult, FGraphDslError> ToNodes = FGraphDslService::Get().Write(Domain(), Fixture->Path, ReplaceRule(Text, TEXT("Idle"), TEXT("Walk"), TEXT("(< (`self.Speed`) 1.0)")), FString());
		if (TestFalse(*FString::Printf(TEXT("a rule of nodes writes (%s)"), *ErrorText(ToNodes)), ToNodes.HasError()))
		{
			TestFalse(TEXT("and the pin is no longer bound"), Result->HasBinding(Pin));
			const FString AsNodes = RaisedText(*this, Fixture->Path, FString());
			TestTrue(TEXT("the rule reads as the expression"), AsNodes.Contains(TEXT("(rule (< (`self.Speed`) 1.0))")));

			// And a bare property access binds it again.
			TValueOrError<FGraphDslResult, FGraphDslError> ToBound = FGraphDslService::Get().Write(Domain(), Fixture->Path, ReplaceRule(AsNodes, TEXT("Idle"), TEXT("Walk"), TEXT("(`PropertyAccess|bIsFalling`)")), FString());
			TestFalse(*FString::Printf(TEXT("the binding is written (%s)"), *ErrorText(ToBound)), ToBound.HasError());
			TestTrue(TEXT("and the pin is bound again"), Result->HasBinding(Pin));
		}
	});

	It("keeps where the nodes of a rule sit when only part of the rule changes", [this]()
	{
		UAnimStateTransitionNode* Forward = Fixture->Transition(TEXT("Idle"), TEXT("Walk"));
		if (!TestNotNull(TEXT("a transition"), Forward))
		{
			return;
		}
		const FString First = WithRules(*this, *Fixture, TEXT("(> (`self.Speed`) 5.0)"), TEXT("false"));
		if (!TestFalse(TEXT("the first write succeeds"), FGraphDslService::Get().Write(Domain(), Fixture->Path, First, FString()).HasError()))
		{
			return;
		}
		UK2Node_VariableGet* Getter = nullptr;
		for (UEdGraphNode* Node : Forward->BoundGraph->Nodes)
		{
			Getter = Cast<UK2Node_VariableGet>(Node) ? Cast<UK2Node_VariableGet>(Node) : Getter;
		}
		if (!TestNotNull(TEXT("the rule reads the variable with a node"), Getter))
		{
			return;
		}
		check(Getter);
		Getter->NodePosX = -777;
		Getter->NodePosY = 333;

		const FString Second = WithRules(*this, *Fixture, TEXT("(> (`self.Speed`) 6.0)"), TEXT("false"));
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Second, FString());
		if (!TestFalse(*FString::Printf(TEXT("the edit writes (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			return;
		}
		UK2Node_VariableGet* GetterAfter = nullptr;
		for (UEdGraphNode* Node : Forward->BoundGraph->Nodes)
		{
			AddInfo(FString::Printf(TEXT("%s at (%d,%d)"), *Node->GetClass()->GetName(), Node->NodePosX, Node->NodePosY));
			GetterAfter = Cast<UK2Node_VariableGet>(Node) ? Cast<UK2Node_VariableGet>(Node) : GetterAfter;
		}
		if (TestNotNull(TEXT("the variable is still read by a node"), GetterAfter) && GetterAfter)
		{
			TestTrue(TEXT("and it sits where it did"), GetterAfter->NodePosX == -777 && GetterAfter->NodePosY == 333);
		}
	});

	It("reads, keeps, renames, creates and removes the comment boxes of a rule graph", [this]()
	{
		UAnimStateTransitionNode* Forward = Fixture->Transition(TEXT("Idle"), TEXT("Walk"));
		UAnimStateTransitionNode* Back = Fixture->Transition(TEXT("Walk"), TEXT("Idle"));
		if (!TestTrue(TEXT("two transitions"), Forward && Back) || Forward == nullptr || Back == nullptr)
		{
			return;
		}
		const auto BoxesIn = [](const UEdGraph* Graph)
		{
			TArray<UEdGraphNode_Comment*> Boxes;
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				if (UEdGraphNode_Comment* Box = Cast<UEdGraphNode_Comment>(Node))
				{
					Boxes.Add(Box);
				}
			}
			return Boxes;
		};
		// A box as the editor makes one round the nodes of a rule.
		UEdGraphNode_Comment* Made = NewObject<UEdGraphNode_Comment>(Forward->BoundGraph, NAME_None, RF_Transactional);
		Made->NodeComment = TEXT("Speed gate");
		Made->NodePosX = -800;
		Made->NodePosY = -100;
		Made->NodeWidth = 500;
		Made->NodeHeight = 200;
		Made->CreateNewGuid();
		Forward->BoundGraph->AddNode(Made, false, false);

		const FString Text = RaisedText(*this, Fixture->Path, FString());
		TestTrue(TEXT("the box reads with the rule"), Text.Contains(TEXT("(comment \"Speed gate\" :`Width` 500 :`Height` 200")));
		TestFalse(TEXT("and no other transition has one"), Text.Replace(TEXT("(comment \"Speed gate\""), TEXT("")).Contains(TEXT("(comment")));

		TValueOrError<FGraphDslResult, FGraphDslError> Same = FGraphDslService::Get().Write(Domain(), Fixture->Path, Text, FString());
		TestFalse(*FString::Printf(TEXT("the text writes back (%s)"), *ErrorText(Same)), Same.HasError());
		if (TestEqual(TEXT("one box is left"), BoxesIn(Forward->BoundGraph).Num(), 1))
		{
			TestTrue(TEXT("and it is the same one"), BoxesIn(Forward->BoundGraph)[0] == Made);
		}

		// The box stays while the rule changes.
		TValueOrError<FGraphDslResult, FGraphDslError> Edited = FGraphDslService::Get().Write(Domain(), Fixture->Path, WithRules(*this, *Fixture, TEXT("(< (`self.Speed`) 2.0)"), TEXT("false")), FString());
		TestFalse(*FString::Printf(TEXT("a rule edit writes (%s)"), *ErrorText(Edited)), Edited.HasError());
		if (TestEqual(TEXT("the box is kept"), BoxesIn(Forward->BoundGraph).Num(), 1))
		{
			TestTrue(TEXT("where it was"), BoxesIn(Forward->BoundGraph)[0]->NodePosX == -800 && BoxesIn(Forward->BoundGraph)[0]->NodePosY == -100);
		}

		// Another text names another box, and keeps the geometry the text gives it.
		const FString Renamed = RaisedText(*this, Fixture->Path, FString()).Replace(TEXT("\"Speed gate\""), TEXT("\"Gate\""));
		TValueOrError<FGraphDslResult, FGraphDslError> Rename = FGraphDslService::Get().Write(Domain(), Fixture->Path, Renamed, FString());
		TestFalse(*FString::Printf(TEXT("a renamed box writes (%s)"), *ErrorText(Rename)), Rename.HasError());
		if (TestEqual(TEXT("still one box"), BoxesIn(Forward->BoundGraph).Num(), 1))
		{
			const UEdGraphNode_Comment* Box = BoxesIn(Forward->BoundGraph)[0];
			TestEqual(TEXT("with the new text"), Box->NodeComment, FString(TEXT("Gate")));
			TestTrue(TEXT("in the same place and size"), Box->NodePosX == -800 && Box->NodePosY == -100 && Box->NodeWidth == 500 && Box->NodeHeight == 200);
		}

		// A box the text adds is made, in the graph of the transition it is written in.
		const FString Added = ReplaceRule(RaisedText(*this, Fixture->Path, FString()), TEXT("Walk"), TEXT("Idle"),
			TEXT("true) (comment \"Back\" :!pos [-600 40] :`Width` 300 :`Height` 100"));
		TValueOrError<FGraphDslResult, FGraphDslError> Add = FGraphDslService::Get().Write(Domain(), Fixture->Path, Added, FString());
		TestFalse(*FString::Printf(TEXT("a new box writes (%s)"), *ErrorText(Add)), Add.HasError());
		if (TestEqual(TEXT("the other transition has a box"), BoxesIn(Back->BoundGraph).Num(), 1))
		{
			TestEqual(TEXT("with its text"), BoxesIn(Back->BoundGraph)[0]->NodeComment, FString(TEXT("Back")));
			TestEqual(TEXT("at its width"), BoxesIn(Back->BoundGraph)[0]->NodeWidth, 300);
		}
		TestEqual(TEXT("and the first still has its own"), BoxesIn(Forward->BoundGraph).Num(), 1);

		// A box the text leaves out is removed.
		FString Without = RaisedText(*this, Fixture->Path, FString());
		const int32 BoxAt = Without.Find(TEXT("(comment \"Back\""), ESearchCase::CaseSensitive);
		if (TestTrue(TEXT("the box is in the text"), BoxAt != INDEX_NONE))
		{
			int32 End = BoxAt;
			for (int32 Depth = 0; End < Without.Len(); ++End)
			{
				Depth += Without[End] == TEXT('(') ? 1 : Without[End] == TEXT(')') ? -1 : 0;
				if (Depth == 0)
				{
					break;
				}
			}
			Without = Without.Left(BoxAt) + Without.Mid(End + 1);
			TValueOrError<FGraphDslResult, FGraphDslError> Remove = FGraphDslService::Get().Write(Domain(), Fixture->Path, Without, FString());
			TestFalse(*FString::Printf(TEXT("the text without it writes (%s)"), *ErrorText(Remove)), Remove.HasError());
			TestEqual(TEXT("the box is gone"), BoxesIn(Back->BoundGraph).Num(), 0);
			TestEqual(TEXT("the other is not"), BoxesIn(Forward->BoundGraph).Num(), 1);
		}
	});

	It("refuses to overwrite a rule it cannot read", [this]()
	{
		const UAnimGraphNode_SequencePlayer* Player = Fixture->Player();
		UAnimStateTransitionNode* Forward = Fixture->Transition(TEXT("Idle"), TEXT("Walk"));
		if (!TestTrue(TEXT("a transition and a player"), Player && Forward) || Player == nullptr || Forward == nullptr)
		{
			return;
		}
		const FString WithGetter = WithRules(*this, *Fixture, FString::Printf(TEXT("(< (`TransitionGetter|TimeRemaining@%s`) 0.2)"), *BindNameFor(Player)), TEXT("false"));
		if (!TestFalse(TEXT("the getter rule writes"), FGraphDslService::Get().Write(Domain(), Fixture->Path, WithGetter, FString()).HasError()))
		{
			return;
		}
		// A getter whose player is gone has no spelling, as a rule edited by hand in the editor can hold.
		for (UEdGraphNode* Node : Forward->BoundGraph->Nodes)
		{
			if (UK2Node_TransitionRuleGetter* Getter = Cast<UK2Node_TransitionRuleGetter>(Node))
			{
				Getter->AssociatedAnimAssetPlayerNode = nullptr;
			}
		}
		const int32 NodesBefore = Forward->BoundGraph->Nodes.Num();
		const FString Text = RaisedText(*this, Fixture->Path, FString());
		TestTrue(TEXT("the unreadable rule reads as a marker"), Text.Contains(TEXT("(opaque unspellable")));
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, ReplaceRule(Text, TEXT("Idle"), TEXT("Walk"), TEXT("true")), FString());
		ExpectCode(*this, Write, Codes::UnsupportedRule, "an overwrite of a rule that cannot be read");
		TestEqual(TEXT("the rule graph keeps its nodes"), Forward->BoundGraph->Nodes.Num(), NodesBefore);
	});

	It("refuses an unknown transition target and an unknown variable, leaving the asset unchanged", [this]()
	{
		const FString Before = RaisedText(*this, Fixture->Path, FString());
		const FString NoState = Before.LeftChop(Before.EndsWith(TEXT("\n")) ? 2 : 1) + TEXT("\n  (transition `Idle` `Nowhere` (rule true)))\n");
		TValueOrError<FGraphDslResult, FGraphDslError> Refused = FGraphDslService::Get().Write(Domain(), Fixture->Path, NoState, FString());
		if (ExpectCode(*this, Refused, Codes::UnknownState, "a transition to a missing state"))
		{
			TestTrue(TEXT("and the refusal names it"), ErrorText(Refused).Contains(TEXT("Nowhere")));
		}
		TValueOrError<FGraphDslResult, FGraphDslError> BadVariable = FGraphDslService::Get().Write(Domain(), Fixture->Path,
			WithRules(*this, *Fixture, TEXT("(> (`self.Nope`) 5.0)"), TEXT("false")), FString());
		if (TestTrue(TEXT("an unknown variable is refused"), BadVariable.HasError()))
		{
			TestTrue(TEXT("and the refusal names it"), ErrorText(BadVariable).Contains(TEXT("Nope")));
		}
		TestEqual(TEXT("the asset text is unchanged"), RaisedText(*this, Fixture->Path, FString()), Before);
	});

	It("names a nested state machine by its path, even when it reuses the outer name", [this]()
	{
		UAnimationStateMachineGraph* Outer = Fixture->Machine();
		const FString OuterName = Fixture->MachineName();
		UAnimStateNode* Walk = nullptr;
		for (UEdGraphNode* Node : Outer->Nodes)
		{
			UAnimStateNode* State = Cast<UAnimStateNode>(Node);
			if (State && State->GetStateName() == TEXT("Walk"))
			{
				Walk = State;
			}
		}
		if (!TestNotNull(TEXT("the Walk state"), Walk))
		{
			return;
		}
		check(Walk);
		UAnimGraphNode_StateMachine* Inner = SpawnNode<UAnimGraphNode_StateMachine>(*Walk->BoundGraph);
		Inner->OnRenameNode(OuterName);
		UAnimStateNode* Up = SpawnNode<UAnimStateNode>(*Inner->EditorStateMachineGraph);
		UAnimStateNode* Down = SpawnNode<UAnimStateNode>(*Inner->EditorStateMachineGraph);
		Up->OnRenameNode(TEXT("Up"));
		Down->OnRenameNode(TEXT("Down"));
		SpawnNode<UAnimStateTransitionNode>(*Inner->EditorStateMachineGraph)->CreateConnections(Up, Down);

		const FString InnerPath = FString::Printf(TEXT("%s/Walk/%s"), *OuterName, *OuterName);
		const FString Text = RaisedText(*this, Fixture->Path, FString());
		TestTrue(TEXT("the nested machine reads under its path"), Text.Contains(FString::Printf(TEXT("(statemachine `%s`"), *InnerPath)));
		TestTrue(TEXT("the outer machine reads under its own name"), Text.Contains(FString::Printf(TEXT("(statemachine `%s`"), *OuterName)));

		// The path is the scope too, one backtick-quoted segment at a time.
		const FString Scope = FString::Printf(TEXT("`%s`/Walk/`%s`"), *OuterName, *OuterName);
		const FString Scoped = RaisedText(*this, Fixture->Path, Scope);
		TestTrue(TEXT("the scope reads the nested machine"), Scoped.Contains(TEXT("(transition `Up` `Down`")));
		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, ReplaceRule(Scoped, TEXT("Up"), TEXT("Down"), TEXT("true")), Scope);
		if (TestFalse(*FString::Printf(TEXT("the scoped write succeeds (%s)"), *ErrorText(Write)), Write.HasError()))
		{
			TestTrue(TEXT("the nested rule changed"), RaisedText(*this, Fixture->Path, Scope).Contains(TEXT("(rule true)")));
			TestFalse(TEXT("the outer machine's rules are untouched"), RaisedText(*this, Fixture->Path, FString::Printf(TEXT("`%s`"), *OuterName)).Contains(TEXT("(rule true)")));
		}
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
