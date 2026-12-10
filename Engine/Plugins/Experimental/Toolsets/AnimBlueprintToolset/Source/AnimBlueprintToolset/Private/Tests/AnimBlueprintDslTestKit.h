// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimBlueprintDslDomain.h"
#include "AnimBlueprintDslErrorCodes.h"
#include "AnimBlueprintDslShared.h"

#include "AnimGraphNode_Base.h"
#include "AnimGraphNode_SequencePlayer.h"
#include "AnimGraphNode_StateMachine.h"
#include "AnimStateNode.h"
#include "AnimStateTransitionNode.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimInstance.h"
#include "AnimationStateMachineGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "GraphDsl/GraphDslService.h"
#include "GraphDsl/GraphDslTestKit.h"
#include "K2Node_TransitionRuleGetter.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/Guid.h"

// Fixtures, documents and helpers the Animation Blueprint DSL specs share.
namespace AnimBlueprintDslTestKit
{
	using namespace UE::GraphDsl;
	using namespace UE::GraphDsl::AnimBlueprintDsl;

	// The error codes of this dialect, which include the shared ones.
	// A bare ErrorCodes would be ambiguous between the two sets.
	namespace Codes = UE::GraphDsl::AnimBlueprintDsl::ErrorCodes;

	// A skeleton-less template Animation Blueprint with two variables rules can read.
	inline UAnimBlueprint* CreateScratchAnimBlueprint(UPackage* Package, const TCHAR* Name)
	{
		UAnimBlueprint* Blueprint = CastChecked<UAnimBlueprint>(FKismetEditorUtilities::CreateBlueprint(
			UAnimInstance::StaticClass(), Package, FName(Name), BPTYPE_Normal,
			UAnimBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass()));
		Blueprint->bIsTemplate = true;
		Blueprint->TargetSkeleton = nullptr;

		FEdGraphPinType RealType;
		RealType.PinCategory = UEdGraphSchema_K2::PC_Real;
		RealType.PinSubCategory = UEdGraphSchema_K2::PC_Double;
		FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("Speed"), RealType);
		FEdGraphPinType BoolType;
		BoolType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
		FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("bIsFalling"), BoolType);
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		return Blueprint;
	}

	template<typename NodeType>
	NodeType* SpawnNode(UEdGraph& Graph)
	{
		FGraphNodeCreator<NodeType> Creator(Graph);
		NodeType* Node = Creator.CreateNode();
		Creator.Finalize();
		return Node;
	}

	// A skeleton-less template Animation Blueprint with two variables, and a state machine of two states, a player in
	// the first, and one transition each way, made the way the editor makes them.
	inline UAnimBlueprint* CreateMachineAnimBlueprint(UPackage* Package, const TCHAR* Name)
	{
		UAnimBlueprint* Blueprint = CreateScratchAnimBlueprint(Package, Name);

		UEdGraph* AnimGraph = nullptr;
		for (UEdGraph* Graph : Blueprint->FunctionGraphs)
		{
			if (Graph && Graph->GetFName() == UEdGraphSchema_K2::GN_AnimGraph)
			{
				AnimGraph = Graph;
			}
		}
		if (!ensureMsgf(AnimGraph != nullptr, TEXT("a new Animation Blueprint has an AnimGraph")))
		{
			return Blueprint;
		}
		UAnimGraphNode_StateMachine* Machine = SpawnNode<UAnimGraphNode_StateMachine>(*AnimGraph);
		UEdGraph* MachineGraph = Machine->EditorStateMachineGraph;
		UAnimStateNode* Idle = SpawnNode<UAnimStateNode>(*MachineGraph);
		UAnimStateNode* Walk = SpawnNode<UAnimStateNode>(*MachineGraph);
		Idle->OnRenameNode(TEXT("Idle"));
		Walk->OnRenameNode(TEXT("Walk"));
		SpawnNode<UAnimGraphNode_SequencePlayer>(*Idle->BoundGraph);
		UAnimStateTransitionNode* Forward = SpawnNode<UAnimStateTransitionNode>(*MachineGraph);
		Forward->CreateConnections(Idle, Walk);
		UAnimStateTransitionNode* Back = SpawnNode<UAnimStateTransitionNode>(*MachineGraph);
		Back->CreateConnections(Walk, Idle);
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		return Blueprint;
	}

	using FBlueprintFactory = UAnimBlueprint* (*)(UPackage*, const TCHAR*);

	struct FAnimBlueprintFixture : TestKit::TGraphDslAssetFixture<UAnimBlueprint>
	{
		explicit FAnimBlueprintFixture(const FString& PackageName, FBlueprintFactory Factory = &CreateScratchAnimBlueprint)
			: TGraphDslAssetFixture<UAnimBlueprint>(*PackageName, TEXT("ABP_DslTest"), Factory)
		{
			Package->ClearFlags(RF_Transient);
		}

		const FEntry* MachineEntry() const
		{
			static TArray<FEntry> Entries;
			Entries = CollectEntries(Asset);
			return Entries.FindByPredicate([](const FEntry& Entry) { return Entry.Kind == EEntryKind::StateMachine; });
		}

		UAnimationStateMachineGraph* Machine() const
		{
			const FEntry* Entry = MachineEntry();
			return Entry ? Cast<UAnimationStateMachineGraph>(Entry->Graph) : nullptr;
		}

		FString MachineName() const
		{
			const FEntry* Entry = MachineEntry();
			return Entry ? Entry->Name : FString();
		}

		UAnimStateTransitionNode* Transition(const TCHAR* From, const TCHAR* To) const
		{
			if (UAnimationStateMachineGraph* Graph = Machine())
			{
				for (UEdGraphNode* Node : Graph->Nodes)
				{
					if (UAnimStateTransitionNode* Candidate = Cast<UAnimStateTransitionNode>(Node))
					{
						if (Candidate->GetPreviousState()->GetStateName() == From && Candidate->GetNextState()->GetStateName() == To)
						{
							return Candidate;
						}
					}
				}
			}
			return nullptr;
		}

		const UAnimGraphNode_SequencePlayer* Player() const
		{
			if (UAnimationStateMachineGraph* Graph = Machine())
			{
				for (UEdGraphNode* Node : Graph->Nodes)
				{
					if (const UAnimStateNode* State = Cast<UAnimStateNode>(Node))
					{
						if (State->GetStateName() == TEXT("Idle"))
						{
							for (UEdGraphNode* Inner : State->BoundGraph->Nodes)
							{
								if (const UAnimGraphNode_SequencePlayer* Found = Cast<UAnimGraphNode_SequencePlayer>(Inner))
								{
									return Found;
								}
							}
						}
					}
				}
			}
			return nullptr;
		}
	};

	// The fixture with a state machine of two states, as CreateMachineAnimBlueprint makes it.
	struct FMachineFixture : FAnimBlueprintFixture
	{
		explicit FMachineFixture(const FString& PackageName)
			: FAnimBlueprintFixture(PackageName, &CreateMachineAnimBlueprint)
		{
		}
	};

	inline FAnimBlueprintDslDomain& Domain()
	{
		return FAnimBlueprintDslDomain::Get();
	}

	// The default AnimGraph's root node, a state machine, and rules that read variables.
	inline constexpr const TCHAR* LocomotionDoc = TEXT(
		"(animgraph `AnimGraph`\n"
		"\t(bind Locomotion (`StateMachine` :`Machine` `Locomotion`))\n"
		"\t(bind Root_0 (`Root` :`Result` Locomotion)))\n"
		"(statemachine `Locomotion`\n"
		"\t(entry `Idle`)\n"
		"\t(state `Idle`\n"
		"\t\t(bind Pose (`IdentityPose`))\n"
		"\t\t(bind StateResult_0 (`StateResult` :`Result` Pose)))\n"
		"\t(state `Walk`\n"
		"\t\t(bind Pose (`IdentityPose`))\n"
		"\t\t(bind StateResult_0 (`StateResult` :`Result` Pose)))\n"
		"\t(transition `Idle` `Walk` :`CrossfadeDuration` 0.4\n"
		"\t\t(rule (and (> (`self.Speed`) 5.0) (not (`self.bIsFalling`)))))\n"
		"\t(transition `Walk` `Idle`\n"
		"\t\t(rule (or (< (`self.Speed`) 1.0) (> (`self.Speed`) 600.0)))))\n");

	// Two poses blended by an alpha that a data pin takes from an expression.
	inline constexpr const TCHAR* BlendDoc = TEXT(
		"(animgraph `AnimGraph`\n"
		"\t(bind A (`IdentityPose`))\n"
		"\t(bind B (`IdentityPose`))\n"
		"\t(bind Blend (`TwoWayBlend` :`A` A :`B` B :`Alpha` (* (`self.Speed`) 0.1)))\n"
		"\t(bind Root_0 (`Root` :`Result` Blend)))\n");

	// Two poses blended by a node that carries the given keyword arguments after its pose inputs.
	inline FString BlendDocWith(const FString& BlendArguments)
	{
		return FString::Printf(TEXT(
			"(animgraph `AnimGraph`\n"
			"\t(bind A (`IdentityPose`))\n"
			"\t(bind B (`IdentityPose`))\n"
			"\t(bind Blend (`TwoWayBlend` :`A` A :`B` B%s))\n"
			"\t(bind Root_0 (`Root` :`Result` Blend)))\n"), *BlendArguments);
	}

	// A fresh package name, so every spec writes to an asset of its own.
	inline FString UniquePackageName(const TCHAR* Prefix)
	{
		return FString::Printf(TEXT("/Temp/%s_%s"), Prefix, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	}

	inline FString ErrorText(const TValueOrError<FGraphDslResult, FGraphDslError>& Result)
	{
		return Result.HasError() ? Result.GetError().FormatForModel() : FString();
	}

	inline FString RaisedText(FAutomationTestBase& Test, const FString& Path, const FString& Scope = FString(), bool bIncludePositions = false)
	{
		TValueOrError<FGraphDslResult, FGraphDslError> Read = FGraphDslService::Get().Read(Domain(), Path, Scope, bIncludePositions);
		if (Read.HasError())
		{
			Test.AddError(FString::Printf(TEXT("read failed: %s"), *Read.GetError().FormatForModel()));
			return FString();
		}
		return Read.GetValue().Dsl;
	}

	inline UAnimGraphNode_Base* FindAnimNode(UAnimBlueprint* Blueprint, const FString& Bind)
	{
		for (const FEntry& Entry : CollectEntries(Blueprint))
		{
			for (UEdGraphNode* Node : Entry.Graph->Nodes)
			{
				if (UAnimGraphNode_Base* Candidate = Cast<UAnimGraphNode_Base>(Node))
				{
					if (BindNameFor(Candidate) == Bind)
					{
						return Candidate;
					}
				}
			}
		}
		return nullptr;
	}

	// Writes Doc and reports a failure with the error text; true when the write succeeded.
	inline bool WriteOk(FAutomationTestBase& Test, const FString& Path, const FString& Doc, const FString& Scope = FString())
	{
		const TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain(), Path, Doc, Scope);
		return Test.TestFalse(*FString::Printf(TEXT("the write succeeds (%s)"), *ErrorText(Write)), Write.HasError());
	}

	// True when the result is an error that carries Code.
	inline bool ExpectCode(FAutomationTestBase& Test, const TValueOrError<FGraphDslResult, FGraphDslError>& Result, FName Code, const TCHAR* What)
	{
		if (!Test.TestTrue(*FString::Printf(TEXT("%s is refused"), What), Result.HasError()))
		{
			return false;
		}
		const FString Rendered = ErrorText(Result);
		return Test.TestTrue(*FString::Printf(TEXT("%s is refused with [%s] (got: %s)"), What, *Code.ToString(), *Rendered), TestKit::HasErrorCode(Rendered, Code));
	}

	inline bool ExpectCode(FAutomationTestBase& Test, const TValueOrError<FGraphDslResult, FGraphDslError>& Result, FName Code, const ANSICHAR* What)
	{
		return ExpectCode(Test, Result, Code, *FString(What));
	}

	// Writes Doc, requires the refusal Code, and requires that the asset still reads as it did.
	inline bool ExpectRefusedUnchanged(FAutomationTestBase& Test, const FString& Path, const FString& Doc, FName Code, const TCHAR* What, const FString& Scope = FString())
	{
		const FString Before = RaisedText(Test, Path, Scope);
		const bool bCode = ExpectCode(Test, FGraphDslService::Get().Write(Domain(), Path, Doc, Scope), Code, What);
		const bool bSame = Test.TestEqual(*FString::Printf(TEXT("%s leaves the asset text unchanged"), What), RaisedText(Test, Path, Scope), Before);
		return bCode && bSame;
	}

	inline bool ExpectRefusedUnchanged(FAutomationTestBase& Test, const FString& Path, const FString& Doc, FName Code, const ANSICHAR* What, const FString& Scope = FString())
	{
		return ExpectRefusedUnchanged(Test, Path, Doc, Code, *FString(What), Scope);
	}

	// True unless the blueprint is in the error status.
	// A write leaves the blueprint dirty, so the up to date statuses cannot be required.
	inline bool HasNoCompileError(const UBlueprint* Blueprint)
	{
		return Blueprint->Status != BS_Error;
	}

	// Feeds a pin of the node from a transition getter that names no state. It has no spelling, so the pin reads as a marker.
	inline UK2Node_TransitionRuleGetter* WireUnspellableGetter(UAnimGraphNode_Base& Node, const TCHAR* PinName)
	{
		UEdGraph* Graph = Node.GetGraph();
		UEdGraphPin* Pin = Node.FindPin(PinName, EGPD_Input);
		if (Pin == nullptr)
		{
			return nullptr;
		}
		UK2Node_TransitionRuleGetter* Getter = NewObject<UK2Node_TransitionRuleGetter>(Graph);
		Getter->GetterType = ETransitionGetter::ArbitraryState_GetBlendWeight;
		Graph->AddNode(Getter, false, false);
		Getter->CreateNewGuid();
		Getter->PostPlacedNewNode();
		Getter->AllocateDefaultPins();
		Pin->BreakAllPinLinks();
		Graph->GetSchema()->TryCreateConnection(Getter->GetOutputPin(), Pin);
		return Getter;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
