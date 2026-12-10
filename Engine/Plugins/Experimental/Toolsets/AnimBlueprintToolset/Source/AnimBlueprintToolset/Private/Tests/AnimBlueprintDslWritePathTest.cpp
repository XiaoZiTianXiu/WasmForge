// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimBlueprintDslTestKit.h"

#include "AnimGraphEditorUtils.h"
#include "AnimGraphNode_SaveCachedPose.h"
#include "AnimGraphNode_TransitionResult.h"
#include "AnimGraphNode_TwoWayBlend.h"
#include "AnimGraphNode_UseCachedPose.h"
#include "EdGraphNode_Comment.h"
#include "Misc/AutomationTest.h"

namespace AnimBlueprintDslWritePathTestScope
{
	using namespace AnimBlueprintDslTestKit;

	constexpr EAutomationTestFlags SpecFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// The nodes of a graph that are not anim nodes and not comment boxes, such as the nodes of a pin's expression.
	int32 CountExpressionNodes(const UEdGraph* Graph)
	{
		int32 Count = 0;
		for (const UEdGraphNode* Node : Graph->Nodes)
		{
			Count += (Node->IsA<UAnimGraphNode_Base>() || Node->IsA<UEdGraphNode_Comment>()) ? 0 : 1;
		}
		return Count;
	}

	// Text that makes an AnimGraph of one pose and a Root fed by it.
	FString SingleBindDoc(const FString& BindName)
	{
		return FString::Printf(TEXT("(animgraph `AnimGraph`\n\t(bind %s (`IdentityPose`))\n\t(bind Root_0 (`Root` :`Result` %s)))\n"), *BindName, *BindName);
	}

	// Text that makes an AnimGraph of one state machine, whose only state holds StateBinds.
	FString OneStateDoc(const FString& StateBinds)
	{
		return FString(TEXT("(animgraph `AnimGraph`\n\t(bind Locomotion (`StateMachine` :`Machine` `Locomotion`))\n\t(bind Root_0 (`Root` :`Result` Locomotion)))\n"))
			+ TEXT("(statemachine `Locomotion`\n\t(entry `Idle`)\n\t(state `Idle`\n") + StateBinds + TEXT("))\n");
	}
}

// These specs hold the behaviours of the write path that guard against crashes, wrong graphs and lost data. Each is named for the behaviour.
BEGIN_DEFINE_SPEC(FAnimBlueprintDslWritePathSpec, "GraphDsl.AnimBlueprint.WritePath", AnimBlueprintDslWritePathTestScope::SpecFlags)
	TUniquePtr<AnimBlueprintDslTestKit::FAnimBlueprintFixture> Fixture;
END_DEFINE_SPEC(FAnimBlueprintDslWritePathSpec)

void FAnimBlueprintDslWritePathSpec::Define()
{
	using namespace AnimBlueprintDslWritePathTestScope;

	BeforeEach([this]()
	{
		Fixture = MakeUnique<FAnimBlueprintFixture>(UniquePackageName(TEXT("AnimBlueprintDslWritePathTest")));
	});
	AfterEach([this]()
	{
		Fixture.Reset();
	});

	It("refuses a bind name that is too long for an FName", [this]()
	{
		const FString Long = FString::ChrN(1100, TEXT('a'));
		const FString Before = RaisedText(*this, Fixture->Path);
		const TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, SingleBindDoc(Long), FString());
		TestTrue(TEXT("a bind name of 1100 characters is refused"), Write.HasError());
		TestTrue(*FString::Printf(TEXT("with the name-too-long code (%s)"), *ErrorText(Write).Left(300)), TestKit::HasErrorCode(ErrorText(Write), Codes::NameTooLong));
		TestEqual(TEXT("and the asset text is unchanged"), RaisedText(*this, Fixture->Path), Before);
	});

	It("refuses a keyword that is too long for an FName", [this]()
	{
		const FString Long = FString::ChrN(1100, TEXT('a'));
		const FString Doc = FString::Printf(TEXT("(animgraph `AnimGraph`\n\t(bind Out (`IdentityPose` :`%s` 1))\n\t(bind Root_0 (`Root` :`Result` Out)))\n"), *Long);
		const FString Before = RaisedText(*this, Fixture->Path);
		const TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		TestTrue(TEXT("a keyword of 1100 characters is refused"), Write.HasError());
		TestTrue(*FString::Printf(TEXT("with the name-too-long code (%s)"), *ErrorText(Write).Left(300)), TestKit::HasErrorCode(ErrorText(Write), Codes::NameTooLong));
		TestEqual(TEXT("and the asset text is unchanged"), RaisedText(*this, Fixture->Path), Before);
	});

	It("refuses a state machine name that is too long for an FName", [this]()
	{
		const FString Long = FString::ChrN(1100, TEXT('a'));
		const FString Doc = FString::Printf(TEXT("(animgraph `AnimGraph`\n\t(bind Out (`StateMachine` :`Machine` `%s`))\n\t(bind Root_0 (`Root` :`Result` Out)))\n"), *Long);
		const FString Before = RaisedText(*this, Fixture->Path);
		const TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Fixture->Path, Doc, FString());
		TestTrue(TEXT("a machine name of 1100 characters is refused"), Write.HasError());
		TestTrue(*FString::Printf(TEXT("with the name-too-long code (%s)"), *ErrorText(Write).Left(300)), TestKit::HasErrorCode(ErrorText(Write), Codes::NameTooLong));
		TestEqual(TEXT("and the asset text is unchanged"), RaisedText(*this, Fixture->Path), Before);
	});

	It("refuses a node class the graph cannot hold", [this]()
	{
		// A cached pose node cannot be placed in a state's graph.
		const FString InState =
			TEXT("(animgraph `AnimGraph`\n")
			TEXT("\t(bind Locomotion (`StateMachine` :`Machine` `Locomotion`))\n")
			TEXT("\t(bind Root_0 (`Root` :`Result` Locomotion)))\n")
			TEXT("(statemachine `Locomotion`\n")
			TEXT("\t(entry `Idle`)\n")
			TEXT("\t(state `Idle`\n")
			TEXT("\t\t(bind Pose (`IdentityPose`))\n")
			TEXT("\t\t(bind Saved (`SaveCachedPose` :`CacheName` \"Saved\" :`Pose` Pose))\n")
			TEXT("\t\t(bind StateResult_0 (`StateResult` :`Result` Pose))))\n");
		ExpectRefusedUnchanged(*this, Fixture->Path, InState, Codes::UnsupportedNode, "a cached pose node in a state");
	});

	It("refuses a linked input pose in a state graph, where placing it would crash", [this]()
	{
		const FString Doc = OneStateDoc(TEXT("\t\t(bind In (`LinkedInputPose`))\n\t\t(bind StateResult_0 (`StateResult` :`Result` In))\n"));
		ExpectRefusedUnchanged(*this, Fixture->Path, Doc, Codes::UnsupportedNode, "a linked input pose in a state");
	});

	It("refuses a root in a state graph", [this]()
	{
		const FString Doc = OneStateDoc(TEXT("\t\t(bind Pose (`IdentityPose`))\n\t\t(bind Root_1 (`Root` :`Result` Pose))\n\t\t(bind StateResult_0 (`StateResult` :`Result` Pose))\n"));
		ExpectRefusedUnchanged(*this, Fixture->Path, Doc, Codes::UnsupportedNode, "a root in a state");
	});

	It("refuses a state result in the AnimGraph", [this]()
	{
		const FString Doc = TEXT("(animgraph `AnimGraph`\n\t(bind Pose (`IdentityPose`))\n\t(bind StateResult_0 (`StateResult` :`Result` Pose))\n\t(bind Root_0 (`Root` :`Result` Pose)))\n");
		ExpectRefusedUnchanged(*this, Fixture->Path, Doc, Codes::UnsupportedNode, "a state result in the AnimGraph");
	});

	It("still writes a linked input pose into the AnimGraph", [this]()
	{
		if (WriteOk(*this, Fixture->Path, TEXT("(animgraph `AnimGraph`\n\t(bind In (`LinkedInputPose`))\n\t(bind Root_0 (`Root` :`Result` In)))\n")))
		{
			TestNotNull(TEXT("the linked input pose node"), FindAnimNode(Fixture->Asset, TEXT("In")));
		}
	});

	It("gives a pin that stops being fed by an expression the value the text gives it", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, BlendDocWith(TEXT(" :`Alpha` 0.25"))) || !WriteOk(*this, Fixture->Path, BlendDoc))
		{
			return;
		}
		UAnimGraphNode_TwoWayBlend* Blend = Cast<UAnimGraphNode_TwoWayBlend>(FindAnimNode(Fixture->Asset, TEXT("Blend")));
		if (!TestNotNull(TEXT("the blend node"), Blend))
		{
			return;
		}
		const UEdGraphPin* Alpha = Blend->FindPin(TEXT("Alpha"), EGPD_Input);
		TestTrue(TEXT("the alpha pin is fed by the expression"), Alpha != nullptr && !Alpha->LinkedTo.IsEmpty());

		// A literal replaces the expression.
		if (WriteOk(*this, Fixture->Path, BlendDocWith(TEXT(" :`Alpha` 0.5"))))
		{
			Alpha = FindAnimNode(Fixture->Asset, TEXT("Blend"))->FindPin(TEXT("Alpha"), EGPD_Input);
			TestTrue(TEXT("the alpha pin is no longer fed"), Alpha != nullptr && Alpha->LinkedTo.IsEmpty());
			TestEqual(TEXT("the struct holds the literal"), Cast<UAnimGraphNode_TwoWayBlend>(FindAnimNode(Fixture->Asset, TEXT("Blend")))->BlendNode.Alpha, 0.5f);
			TestTrue(TEXT("and the text reads the literal, not the value the pin had before it was fed"), RaisedText(*this, Fixture->Path).Contains(TEXT(":`Alpha` 0.5")));
		}

		// Leaving the keyword out returns the pin to its default, not to the value it had before the expression.
		if (WriteOk(*this, Fixture->Path, BlendDoc) && WriteOk(*this, Fixture->Path, BlendDocWith(FString())))
		{
			TestFalse(TEXT("an omitted keyword reads as the default"), RaisedText(*this, Fixture->Path).Contains(TEXT(":`Alpha`")));
		}
	});

	It("deletes the nodes of an expression when its pin is bound to a property", [this]()
	{
		if (!WriteOk(*this, Fixture->Path, BlendDoc))
		{
			return;
		}
		UAnimGraphNode_Base* Blend = FindAnimNode(Fixture->Asset, TEXT("Blend"));
		if (!TestNotNull(TEXT("the blend node"), Blend))
		{
			return;
		}
		UEdGraph* Graph = Blend->GetGraph();
		TestTrue(TEXT("the expression has nodes before the binding"), CountExpressionNodes(Graph) > 0);
		if (WriteOk(*this, Fixture->Path, BlendDocWith(TEXT(" :`Alpha` (`PropertyAccess|Speed`)"))))
		{
			FAnimGraphNodePropertyBinding Stored;
			TestTrue(TEXT("the pin is bound"), FAnimGraphEditorUtils::GetPropertyBinding(*FindAnimNode(Fixture->Asset, TEXT("Blend")), TEXT("Alpha"), Stored));
			TestEqual(TEXT("no expression node is left in the graph"), CountExpressionNodes(Graph), 0);
		}
	});

	It("deletes the nodes of a rule when it is bound to a property", [this]()
	{
		FMachineFixture Machine(UniquePackageName(TEXT("AnimBlueprintDslRuleBindTest")));
		const FString Base = RaisedText(*this, Machine.Path);
		const FString Nodes = Base.Replace(TEXT("(rule false)"), TEXT("(rule (> (`self.Speed`) 5.0))"));
		TestFalse(TEXT("the rule text differs"), Nodes == Base);
		if (!WriteOk(*this, Machine.Path, Nodes))
		{
			return;
		}
		UAnimStateTransitionNode* Forward = Machine.Transition(TEXT("Idle"), TEXT("Walk"));
		if (!TestNotNull(TEXT("the transition"), Forward))
		{
			return;
		}
		TestTrue(TEXT("the rule has nodes before the binding"), CountExpressionNodes(Forward->BoundGraph) > 0);
		const FString Bound = Nodes.Replace(TEXT("(rule (> (`self.Speed`) 5.0))"), TEXT("(rule (`PropertyAccess|bIsFalling`))"));
		if (WriteOk(*this, Machine.Path, Bound))
		{
			TestTrue(TEXT("the rule reads as the property access"), RaisedText(*this, Machine.Path).Contains(TEXT("(rule (`PropertyAccess|bIsFalling`))")));
			TestEqual(TEXT("no expression node is left in the rule graph"), CountExpressionNodes(Forward->BoundGraph), 0);
		}
	});

	It("links a cached pose to a save node that the same text defines after it", [this]()
	{
		const FString Doc =
			TEXT("(animgraph `AnimGraph`\n")
			TEXT("\t(bind Use (`UseCachedPose` :`Cache` \"Fresh\"))\n")
			TEXT("\t(bind A (`IdentityPose`))\n")
			TEXT("\t(bind Saved (`SaveCachedPose` :`Pose` A :`CacheName` \"Fresh\"))\n")
			TEXT("\t(bind Root_0 (`Root` :`Result` Use)))\n");
		if (!WriteOk(*this, Fixture->Path, Doc))
		{
			return;
		}
		const UAnimGraphNode_UseCachedPose* Use = Cast<UAnimGraphNode_UseCachedPose>(FindAnimNode(Fixture->Asset, TEXT("Use")));
		const UAnimGraphNode_SaveCachedPose* Saved = Cast<UAnimGraphNode_SaveCachedPose>(FindAnimNode(Fixture->Asset, TEXT("Saved")));
		if (TestNotNull(TEXT("the use node"), Use) && TestNotNull(TEXT("the save node"), Saved))
		{
			TestTrue(TEXT("the use node is linked to the save node"), Use->SaveCachedPoseNode.Get() == Saved);
			TestEqual(TEXT("the save node holds the name"), Saved->CacheName, FString(TEXT("Fresh")));
		}
		TestTrue(TEXT("the cache reads back by its name"), RaisedText(*this, Fixture->Path).Contains(TEXT("(`UseCachedPose` :`Cache` \"Fresh\"")));
	});

	It("separates a transition from the rule it shared when only that transition is renamed", [this]()
	{
		FMachineFixture Machine(UniquePackageName(TEXT("AnimBlueprintDslShareRenameTest")));
		UAnimStateTransitionNode* Forward = Machine.Transition(TEXT("Idle"), TEXT("Walk"));
		UAnimStateTransitionNode* Back = Machine.Transition(TEXT("Walk"), TEXT("Idle"));
		if (!TestTrue(TEXT("two transitions"), Forward && Back) || Forward == nullptr || Back == nullptr)
		{
			return;
		}
		// One rule graph for both, as the editor makes it.
		Forward->MakeRulesShareable(TEXT("Moves"));
		Back->UseSharedRules(Forward);
		TestTrue(TEXT("they hold one graph"), Forward->BoundGraph == Back->BoundGraph);

		// The transition of Idle comes first in the text, so the first name is its name.
		const FString Text = RaisedText(*this, Machine.Path);
		const FString Name = TEXT(":`SharedRules` \"Moves\"");
		const int32 At = Text.Find(Name, ESearchCase::CaseSensitive);
		if (!TestTrue(TEXT("the transitions name the share"), At != INDEX_NONE))
		{
			return;
		}
		const FString Renamed = Text.Left(At) + TEXT(":`SharedRules` \"Moved\"") + Text.Mid(At + Name.Len());
		if (!WriteOk(*this, Machine.Path, Renamed))
		{
			return;
		}
		TestTrue(TEXT("the renamed transition no longer holds the graph of the other"), Forward->BoundGraph != Back->BoundGraph);
		TestEqual(TEXT("it has the new name"), Forward->SharedRulesName, FString(TEXT("Moved")));
		TestEqual(TEXT("the other keeps its name"), Back->SharedRulesName, FString(TEXT("Moves")));
	});

	It("reads a transition that shares its crossfade, writes it back, and refuses a change to the sharing", [this]()
	{
		FMachineFixture Machine(UniquePackageName(TEXT("AnimBlueprintDslSharedCrossfadeTest")));
		UAnimStateTransitionNode* Forward = Machine.Transition(TEXT("Idle"), TEXT("Walk"));
		if (!TestNotNull(TEXT("the transition"), Forward))
		{
			return;
		}
		Forward->bSharedCrossfade = true;
		Forward->SharedCrossfadeName = TEXT("Fades");

		const FString Text = RaisedText(*this, Machine.Path);
		const FString Name = TEXT(":`SharedCrossfade` \"Fades\"");
		if (!TestTrue(TEXT("the transition names the share"), Text.Contains(Name, ESearchCase::CaseSensitive)))
		{
			return;
		}
		if (WriteOk(*this, Machine.Path, Text))
		{
			TestTrue(TEXT("the sharing is as it was"), Forward->bSharedCrossfade && Forward->SharedCrossfadeName == TEXT("Fades"));
		}
		ExpectRefusedUnchanged(*this, Machine.Path, Text.Replace(*Name, TEXT(":`SharedCrossfade` \"Other\""), ESearchCase::CaseSensitive), Codes::UnsupportedNode, "another share name");
		ExpectRefusedUnchanged(*this, Machine.Path, Text.Replace(*Name, TEXT(""), ESearchCase::CaseSensitive), Codes::UnsupportedNode, "a transition that no longer names its share");
	});

	It("refuses two binds whose names differ only in case", [this]()
	{
		const FString Doc =
			TEXT("(animgraph `AnimGraph`\n")
			TEXT("\t(bind A (`IdentityPose`))\n")
			TEXT("\t(bind a (`IdentityPose`))\n")
			TEXT("\t(bind Out (`TwoWayBlend` :`A` A :`B` a))\n")
			TEXT("\t(bind Root_0 (`Root` :`Result` Out)))\n");
		ExpectRefusedUnchanged(*this, Fixture->Path, Doc, Codes::DuplicateBindName, "two binds named alike");
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
