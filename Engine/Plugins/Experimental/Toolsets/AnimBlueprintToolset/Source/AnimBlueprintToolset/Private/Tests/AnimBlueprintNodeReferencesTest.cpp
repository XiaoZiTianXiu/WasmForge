// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGraphNode_SequencePlayer.h"
#include "AnimGraphNode_StateMachine.h"
#include "AnimStateNode.h"
#include "AnimStateTransitionNode.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimBlueprintGeneratedClass.h"
#include "Animation/AnimInstance.h"
#include "AnimationStateMachineGraph.h"
#include "BlueprintEditorLibrary/BlueprintReferences.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "GameFramework/Actor.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_AnimGetter.h"
#include "K2Node_AnimNodeReference.h"
#include "K2Node_TransitionRuleGetter.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

// The Animation Blueprint nodes name and make themselves through the Blueprint Editor Library.
namespace AnimBlueprintNodeReferencesTestScope
{
	template<typename NodeType>
	NodeType* SpawnNode(UEdGraph& Graph)
	{
		FGraphNodeCreator<NodeType> Creator(Graph);
		NodeType* Node = Creator.CreateNode();
		Creator.Finalize();
		return Node;
	}

	UAnimBlueprint* MakeAnimBlueprint(const TCHAR* Name)
	{
		UAnimBlueprint* Blueprint = Cast<UAnimBlueprint>(FKismetEditorUtilities::CreateBlueprint(
			UAnimInstance::StaticClass(),
			GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UAnimBlueprint::StaticClass(), FName(Name)),
			BPTYPE_Normal,
			UAnimBlueprint::StaticClass(),
			UAnimBlueprintGeneratedClass::StaticClass(),
			NAME_None));
		if (Blueprint != nullptr)
		{
			// A template anim blueprint needs no skeleton.
			Blueprint->bIsTemplate = true;
			Blueprint->TargetSkeleton = nullptr;
		}
		return Blueprint;
	}

	UEdGraphNode* CreateFromReference(UEdGraph& Graph, const FString& Reference, FString& OutError)
	{
		return UE::BlueprintReferences::CreateNodeFromReference(Graph, Reference, FVector2D(-300.0, 0.0), OutError);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimBlueprintAnimNodeReferenceTest, "GraphDsl.AnimBlueprint.NodeReferences.AnimNodeReference",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimBlueprintAnimNodeReferenceTest::RunTest(const FString& Parameters)
{
	using namespace AnimBlueprintNodeReferencesTestScope;
	UAnimBlueprint* Blueprint = MakeAnimBlueprint(TEXT("BP_NodeReferenceForm"));
	if (!TestNotNull(TEXT("the anim blueprint"), Blueprint))
	{
		return false;
	}
	ON_SCOPE_EXIT { Blueprint->ClearFlags(RF_Standalone); };
	UEdGraph* EventGraph = Blueprint->UbergraphPages.IsEmpty() ? nullptr : Blueprint->UbergraphPages[0].Get();
	if (!TestNotNull(TEXT("the event graph"), EventGraph))
	{
		return false;
	}
	check(EventGraph);

	FString Error;
	UEdGraphNode* Node = CreateFromReference(*EventGraph, TEXT("AnimNodeReference|RootOffset"), Error);
	if (TestNotNull(*FString::Printf(TEXT("a node reference is made (%s)"), *Error), Node))
	{
		const UK2Node_AnimNodeReference* Reference = Cast<UK2Node_AnimNodeReference>(Node);
		if (TestNotNull(TEXT("and is a node reference"), Reference))
		{
			TestEqual(TEXT("it holds the tag"), Reference->GetTag(), FName(TEXT("RootOffset")));
		}
		TestEqual(TEXT("it reads back"), UE::BlueprintReferences::GetNodeReference(*Node), FString(TEXT("AnimNodeReference|RootOffset")));
	}

	Error.Reset();
	TestNull(TEXT("a node reference with no tag is refused"), CreateFromReference(*EventGraph, TEXT("AnimNodeReference|"), Error));
	TestFalse(TEXT("with a reason"), Error.IsEmpty());
	Error.Reset();
	TestNull(TEXT("a node reference to None is refused"), CreateFromReference(*EventGraph, TEXT("AnimNodeReference|None"), Error));
	TestFalse(TEXT("with a reason as well"), Error.IsEmpty());

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimBlueprintNodesInPlainBlueprintTest, "GraphDsl.AnimBlueprint.NodeReferences.PlainBlueprint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimBlueprintNodesInPlainBlueprintTest::RunTest(const FString& Parameters)
{
	using namespace AnimBlueprintNodeReferencesTestScope;
	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(
		AActor::StaticClass(),
		GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), FName(TEXT("BP_PlainBlueprintReferences"))),
		BPTYPE_Normal,
		UBlueprint::StaticClass(),
		UBlueprintGeneratedClass::StaticClass(),
		NAME_None);
	if (!TestNotNull(TEXT("the plain Blueprint"), Blueprint))
	{
		return false;
	}
	ON_SCOPE_EXIT { Blueprint->ClearFlags(RF_Standalone); };
	UEdGraph* EventGraph = Blueprint->UbergraphPages.IsEmpty() ? nullptr : Blueprint->UbergraphPages[0].Get();
	if (!TestNotNull(TEXT("the event graph"), EventGraph))
	{
		return false;
	}
	check(EventGraph);

	// Animation nodes belong in an Animation Blueprint, so a plain Blueprint refuses each of them and does not place half a node.
	const int32 NodesBefore = EventGraph->Nodes.Num();
	for (const FString& Reference : { FString(TEXT("AnimGetter|GetInstanceMachineWeight@Machine")), FString(TEXT("AnimNodeReference|RootOffset")), FString(TEXT("TransitionGetter|ElapsedStateTime")) })
	{
		FString Error;
		TestNull(*FString::Printf(TEXT("%s is refused"), *Reference), CreateFromReference(*EventGraph, Reference, Error));
		TestFalse(*FString::Printf(TEXT("%s says why"), *Reference), Error.IsEmpty());
	}
	TestEqual(TEXT("the graph keeps its nodes"), EventGraph->Nodes.Num(), NodesBefore);

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimBlueprintPropertyAccessReferenceTest, "GraphDsl.AnimBlueprint.NodeReferences.PropertyAccess",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimBlueprintPropertyAccessReferenceTest::RunTest(const FString& Parameters)
{
	using namespace AnimBlueprintNodeReferencesTestScope;
	UAnimBlueprint* Blueprint = MakeAnimBlueprint(TEXT("BP_PropertyAccessReference"));
	if (!TestNotNull(TEXT("the anim blueprint"), Blueprint))
	{
		return false;
	}
	ON_SCOPE_EXIT { Blueprint->ClearFlags(RF_Standalone); };
	UEdGraph* EventGraph = Blueprint->UbergraphPages.IsEmpty() ? nullptr : Blueprint->UbergraphPages[0].Get();
	if (!TestNotNull(TEXT("the event graph"), EventGraph))
	{
		return false;
	}
	check(EventGraph);

	for (const FString& Reference : { FString(TEXT("PropertyAccess|Speed")), FString(TEXT("PropertyAccess|Owner.Velocity")), FString(TEXT("PropertyAccess|Owner.Velocity@Update")) })
	{
		FString Error;
		UEdGraphNode* Node = CreateFromReference(*EventGraph, Reference, Error);
		if (TestNotNull(*FString::Printf(TEXT("%s is made (%s)"), *Reference, *Error), Node))
		{
			TestEqual(TEXT("and is a property access"), Node->GetClass()->GetName(), FString(TEXT("K2Node_PropertyAccess")));
			TestEqual(*FString::Printf(TEXT("%s reads back"), *Reference), UE::BlueprintReferences::GetNodeReference(*Node), Reference);
		}
	}

	FString Error;
	TestNull(TEXT("an empty segment is refused"), CreateFromReference(*EventGraph, TEXT("PropertyAccess|Owner..Velocity"), Error));
	TestFalse(TEXT("with a reason"), Error.IsEmpty());

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimBlueprintAnimGetterReferenceTest, "GraphDsl.AnimBlueprint.NodeReferences.AnimGetter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimBlueprintAnimGetterReferenceTest::RunTest(const FString& Parameters)
{
	using namespace AnimBlueprintNodeReferencesTestScope;
	UAnimBlueprint* Blueprint = MakeAnimBlueprint(TEXT("BP_RefAnimGetter"));
	if (!TestNotNull(TEXT("the anim blueprint"), Blueprint))
	{
		return false;
	}
	ON_SCOPE_EXIT { Blueprint->ClearFlags(RF_Standalone); };

	UEdGraph* AnimGraph = nullptr;
	for (UEdGraph* Graph : Blueprint->FunctionGraphs)
	{
		if (Graph && Graph->GetFName() == UEdGraphSchema_K2::GN_AnimGraph)
		{
			AnimGraph = Graph;
		}
	}
	if (!TestNotNull(TEXT("the AnimGraph"), AnimGraph))
	{
		return false;
	}
	check(AnimGraph);
	UAnimGraphNode_StateMachine* Machine = SpawnNode<UAnimGraphNode_StateMachine>(*AnimGraph);
	UEdGraph* MachineGraph = Machine ? Cast<UEdGraph>(Machine->EditorStateMachineGraph) : nullptr;
	if (!TestNotNull(TEXT("the state machine graph"), MachineGraph))
	{
		return false;
	}
	check(MachineGraph);
	UAnimStateNode* Idle = SpawnNode<UAnimStateNode>(*MachineGraph);
	UAnimStateNode* Walk = SpawnNode<UAnimStateNode>(*MachineGraph);
	UAnimStateTransitionNode* Transition = SpawnNode<UAnimStateTransitionNode>(*MachineGraph);
	if (!TestTrue(TEXT("two states and a transition"), Idle && Walk && Transition && Idle->BoundGraph && Walk->BoundGraph))
	{
		return false;
	}
	check(Idle && Walk && Transition);
	Idle->OnRenameNode(TEXT("Idle"));
	Walk->OnRenameNode(TEXT("Walk"));
	Transition->CreateConnections(Idle, Walk);
	UEdGraph* RuleGraph = Transition->BoundGraph;
	UAnimGraphNode_SequencePlayer* Player = SpawnNode<UAnimGraphNode_SequencePlayer>(*Idle->BoundGraph);
	if (!TestTrue(TEXT("a rule graph and a source state player"), RuleGraph && Player))
	{
		return false;
	}
	check(RuleGraph && Player);

	// The getters the Animation Blueprint's native class declares read a machine, a state or an asset player, named by where they are.
	const FString MachineName = MachineGraph->GetName();
	const FString PlayerSpelling = FString::Printf(TEXT("%s/%s"), *Idle->BoundGraph->GetName(), *Player->GetName().Replace(TEXT("AnimGraphNode_"), TEXT("")));
	const TArray<FString> GetterReferences = {
		TEXT("AnimGetter|GetInstanceCurrentStateElapsedTime@") + MachineName,
		TEXT("AnimGetter|GetInstanceMachineWeight@") + MachineName,
		TEXT("AnimGetter|GetInstanceStateWeight@") + MachineName + TEXT("/Idle"),
		TEXT("AnimGetter|GetInstanceAssetPlayerTime@") + PlayerSpelling,
	};
	for (const FString& Reference : GetterReferences)
	{
		FString Error;
		UEdGraphNode* Node = CreateFromReference(*RuleGraph, Reference, Error);
		if (TestNotNull(*FString::Printf(TEXT("%s is made (%s)"), *Reference, *Error), Node))
		{
			TestTrue(TEXT("and is a getter"), Cast<UK2Node_AnimGetter>(Node) != nullptr);
			TestEqual(*FString::Printf(TEXT("%s reads back"), *Reference), UE::BlueprintReferences::GetNodeReference(*Node), Reference);
		}
	}

	{
		FString Error;
		TestNull(TEXT("a getter that is not one is refused"), CreateFromReference(*RuleGraph, TEXT("AnimGetter|NoSuchGetter"), Error));
		TestFalse(TEXT("with a reason"), Error.IsEmpty());
		Error.Reset();
		TestNull(TEXT("a getter of a state needs its state"), CreateFromReference(*RuleGraph, TEXT("AnimGetter|GetInstanceStateWeight@") + MachineName, Error));
		TestFalse(TEXT("and says so"), Error.IsEmpty());
		Error.Reset();
		TestNull(TEXT("a getter of a machine refuses a state as its target"), CreateFromReference(*RuleGraph, TEXT("AnimGetter|GetCurrentStateName@") + MachineName + TEXT("/Idle"), Error));
		TestFalse(TEXT("and says so"), Error.IsEmpty());
		Error.Reset();
		TestNull(TEXT("a getter that reads no node takes no target"), CreateFromReference(*RuleGraph, TEXT("AnimGetter|WasAnimNotifyNameTriggeredInAnyState@") + MachineName, Error));
		TestTrue(*FString::Printf(TEXT("and says that (%s)"), *Error), Error.Contains(TEXT("takes no target")));
		Error.Reset();
		TestNull(TEXT("a getter of a transition has no name to find it by"),
			CreateFromReference(*RuleGraph, TEXT("AnimGetter|GetInstanceTransitionCrossfadeDuration@") + MachineName, Error));
		TestFalse(TEXT("and says why"), Error.IsEmpty());
		Error.Reset();
		TestNull(TEXT("a machine that does not exist is refused"), CreateFromReference(*RuleGraph, TEXT("AnimGetter|GetInstanceMachineWeight@NoSuchMachine"), Error));
		TestFalse(TEXT("and says which"), Error.IsEmpty());
	}

	// The getters of a transition rule read the transition, an asset player of its source state, or a state.
	{
		const FString PlayerName = Player->GetName().Replace(TEXT("AnimGraphNode_"), TEXT(""));
		struct FCase
		{
			UEdGraph* Graph;
			FString Reference;
			ETransitionGetter::Type Type;
		};
		const TArray<FCase> Cases = {
			{ RuleGraph, TEXT("TransitionGetter|ElapsedStateTime"), ETransitionGetter::CurrentState_ElapsedTime },
			{ RuleGraph, TEXT("TransitionGetter|CrossfadeDuration"), ETransitionGetter::CurrentTransitionDuration },
			{ RuleGraph, TEXT("TransitionGetter|CurrentTime@") + PlayerName, ETransitionGetter::AnimationAsset_GetCurrentTime },
			{ RuleGraph, TEXT("TransitionGetter|TimeRemainingRatio@") + PlayerName, ETransitionGetter::AnimationAsset_GetTimeFromEndFraction },
			{ Walk->BoundGraph, FString::Printf(TEXT("TransitionGetter|ArbitraryStateBlendWeight@%s/Idle"), *MachineGraph->GetName()), ETransitionGetter::ArbitraryState_GetBlendWeight },
		};
		for (const FCase& Case : Cases)
		{
			FString Error;
			UEdGraphNode* Node = CreateFromReference(*Case.Graph, Case.Reference, Error);
			if (TestNotNull(*FString::Printf(TEXT("%s is made (%s)"), *Case.Reference, *Error), Node))
			{
				const UK2Node_TransitionRuleGetter* Getter = Cast<UK2Node_TransitionRuleGetter>(Node);
				if (TestNotNull(TEXT("and is a rule getter"), Getter))
				{
					TestEqual(*FString::Printf(TEXT("%s holds its getter type"), *Case.Reference), (int32)Getter->GetterType, (int32)Case.Type);
				}
				TestEqual(*FString::Printf(TEXT("%s reads back"), *Case.Reference), UE::BlueprintReferences::GetNodeReference(*Node), Case.Reference);
			}
		}
		FString Error;
		TestNull(TEXT("an unknown getter is refused"), CreateFromReference(*RuleGraph, TEXT("TransitionGetter|NoSuchGetter"), Error));
		TestFalse(TEXT("with a reason"), Error.IsEmpty());
		Error.Reset();
		TestNull(TEXT("an unknown player is refused"), CreateFromReference(*RuleGraph, TEXT("TransitionGetter|TimeRemaining@NoSuchPlayer"), Error));
		TestFalse(TEXT("and says which"), Error.IsEmpty());
		Error.Reset();
		TestNull(TEXT("a state getter in a transition rule graph is refused"),
			CreateFromReference(*RuleGraph, FString::Printf(TEXT("TransitionGetter|ArbitraryStateBlendWeight@%s/Idle"), *MachineGraph->GetName()), Error));
		TestFalse(TEXT("and says why"), Error.IsEmpty());
	}

	return !HasAnyErrors();
}

#endif // WITH_DEV_AUTOMATION_TESTS
