// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIGraphTypes.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/Composites/BTComposite_Selector.h"
#include "BehaviorTree/Composites/BTComposite_Sequence.h"
#include "BehaviorTree/Decorators/BTDecorator_Cooldown.h"
#include "BehaviorTree/Decorators/BTDecorator_TimeLimit.h"
#include "BehaviorTree/Tasks/BTTask_RunBehavior.h"
#include "BehaviorTreeGraph.h"
#include "BehaviorTreeGraphNode.h"
#include "BehaviorTreeGraphNode_Composite.h"
#include "BehaviorTreeGraphNode_Decorator.h"
#include "BehaviorTreeGraphNode_Root.h"
#include "BehaviorTreeGraphNode_SubtreeTask.h"
#include "EdGraph/EdGraphPin.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Editor/TransBuffer.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Misc/AutomationTest.h"
#include "ScopedTransaction.h"
#include "Templates/UnrealTemplate.h"
#include "Tests/TestAssetSandbox.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::BehaviorTreeEditor::Private::SubtreeUndoTest
{
	constexpr int32 ChildVerticalSpacing = 200;

	/**
	 * Swaps a private undo buffer in for the test's lifetime, so its transactions and the sandbox teardown never touch the editor's undo history.
	 * Requires no editor transaction to be open.
	 */
	struct FScopedUndoBuffer
	{
		FScopedUndoBuffer()
			: OriginalBuffer(GEditor->Trans.Get())
			, TestBuffer(MakeBuffer())
			, BufferGuard(GEditor->Trans, TestBuffer.Get())
		{
		}

		static UTransBuffer* MakeBuffer()
		{
			UTransBuffer* const Buffer = NewObject<UTransBuffer>(GetTransientPackage());
			Buffer->Initialize(1024 * 1024);
			return Buffer;
		}

		// keeps the editor's buffer alive while the guard swaps it out
		TStrongObjectPtr<UTransactor> OriginalBuffer;
		TStrongObjectPtr<UTransBuffer> TestBuffer;
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard;
	};

	/** Builds a tree asset with an editable graph the way FBehaviorTreeEditor::RestoreBehaviorTree does, without opening the editor. */
	static UBehaviorTree* CreateTreeWithGraph(const FString& Folder, const TCHAR* Prefix)
	{
		const FString AssetName = FTestAssetSandbox::UniqueName(Prefix);
		UPackage* const Package = CreatePackage(*(Folder / AssetName));
		UBehaviorTree* const Tree = NewObject<UBehaviorTree>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(Tree);

		const TSubclassOf<UEdGraphSchema> SchemaClass = GetDefault<UBehaviorTreeGraph>()->Schema;
		UBehaviorTreeGraph* const Graph = CastChecked<UBehaviorTreeGraph>(
			FBlueprintEditorUtils::CreateNewGraph(Tree, TEXT("Behavior Tree"), UBehaviorTreeGraph::StaticClass(), SchemaClass));
		Tree->BTGraph = Graph;
		Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
		Graph->OnCreated();
		Graph->Initialize();
		Graph->UpdateAsset(UBehaviorTreeGraph::ClearDebuggerFlags | UBehaviorTreeGraph::KeepRebuildCounter);
		Tree->MarkPackageDirty();
		return Tree;
	}

	static UEdGraphPin* FindPin(const UEdGraphNode* Node, EEdGraphPinDirection Direction)
	{
		for (UEdGraphPin* const Pin : Node->Pins)
		{
			if (Pin && Pin->Direction == Direction)
			{
				return Pin;
			}
		}
		return nullptr;
	}

	static UBehaviorTreeGraphNode_Root* FindRoot(const UBehaviorTreeGraph* Graph)
	{
		for (UEdGraphNode* const Node : Graph->Nodes)
		{
			if (UBehaviorTreeGraphNode_Root* const Root = Cast<UBehaviorTreeGraphNode_Root>(Node))
			{
				return Root;
			}
		}
		return nullptr;
	}

	/**
	 * Spawns a top-level graph node wrapping InstanceClass and links it under Parent; untransacted, unlike the schema's node actions.
	 * Returns null when Parent is null or a pin is missing, so a broken fixture fails its assertion instead of crashing.
	 */
	static UBehaviorTreeGraphNode* AddChildNode(UBehaviorTreeGraphNode* Parent, UClass* GraphNodeClass, UClass* InstanceClass)
	{
		if (!Parent)
		{
			return nullptr;
		}
		UBehaviorTreeGraph* const Graph = CastChecked<UBehaviorTreeGraph>(Parent->GetGraph());
		UBehaviorTreeGraphNode* const Child = NewObject<UBehaviorTreeGraphNode>(Graph, GraphNodeClass, NAME_None, RF_Transactional);
		Child->ClassData = FGraphNodeClassData(InstanceClass, FString());
		Child->CreateNewGuid();
		Graph->AddNode(Child, /*bUserAction*/false, /*bSelectNewNode*/false);
		Child->PostPlacedNewNode();
		Child->AllocateDefaultPins();
		Child->NodePosY = Parent->NodePosY + ChildVerticalSpacing;

		UEdGraphPin* const ParentOut = FindPin(Parent, EGPD_Output);
		UEdGraphPin* const ChildIn = FindPin(Child, EGPD_Input);
		if (!ParentOut || !ChildIn)
		{
			return nullptr;
		}
		ParentOut->MakeLinkTo(ChildIn);
		Graph->UpdateAsset(UBehaviorTreeGraph::KeepRebuildCounter);
		return Child;
	}

	/** Adds a decorator through UAIGraphNode::AddSubNode, which transacts on its own and rebuilds the asset, bumping the graph's ModCounter. */
	static UBehaviorTreeGraphNode* AddDecorator(UBehaviorTreeGraphNode* Owner, UClass* DecoratorClass)
	{
		if (!Owner)
		{
			return nullptr;
		}
		UBehaviorTreeGraph* const Graph = CastChecked<UBehaviorTreeGraph>(Owner->GetGraph());
		UBehaviorTreeGraphNode_Decorator* const SubNode = NewObject<UBehaviorTreeGraphNode_Decorator>(Graph, NAME_None, RF_Transactional);
		SubNode->ClassData = FGraphNodeClassData(DecoratorClass, FString());
		Owner->AddSubNode(SubNode, Graph);
		return SubNode;
	}

	static void SetSubtreeAsset(UBehaviorTreeGraphNode* SubtreeTaskNode, UBehaviorTree* Subtree)
	{
		if (!SubtreeTaskNode)
		{
			return;
		}
		const FProperty* const BehaviorAssetProperty = UBTTask_RunBehavior::StaticClass()->FindPropertyByName(TEXT("BehaviorAsset"));
		CastFieldChecked<const FObjectProperty>(BehaviorAssetProperty)->SetObjectPropertyValue_InContainer(SubtreeTaskNode->NodeInstance, Subtree);
	}

	static int32 CountInjectedDecorators(const UBehaviorTreeGraphNode* SubtreeTaskNode)
	{
		if (!SubtreeTaskNode)
		{
			return 0;
		}
		int32 Count = 0;
		for (UBehaviorTreeGraphNode* const Decorator : SubtreeTaskNode->Decorators)
		{
			Count += (Decorator && Decorator->bInjectedNode) ? 1 : 0;
		}
		return Count;
	}

	/** Subtree: Root -> Sequence with one root-level decorator. Parent: Root -> Selector -> one subtree task node running it. */
	struct FSubtreeFixture
	{
		UBehaviorTree* Subtree = nullptr;
		UBehaviorTreeGraphNode* SubtreeSequence = nullptr;
		UBehaviorTreeGraph* ParentGraph = nullptr;
		UBehaviorTreeGraphNode* ParentSelector = nullptr;
		UBehaviorTreeGraphNode* SubtreeTaskNode = nullptr;

		explicit FSubtreeFixture(const FTestAssetSandbox& Sandbox)
		{
			Subtree = CreateTreeWithGraph(Sandbox.Folder(), TEXT("BT_Sub"));
			UBehaviorTreeGraph* const SubtreeGraph = CastChecked<UBehaviorTreeGraph>(Subtree->BTGraph);
			SubtreeSequence = AddChildNode(FindRoot(SubtreeGraph)
				, UBehaviorTreeGraphNode_Composite::StaticClass(), UBTComposite_Sequence::StaticClass());
			AddDecorator(SubtreeSequence, UBTDecorator_TimeLimit::StaticClass());

			UBehaviorTree* const Parent = CreateTreeWithGraph(Sandbox.Folder(), TEXT("BT_Parent"));
			ParentGraph = CastChecked<UBehaviorTreeGraph>(Parent->BTGraph);
			ParentSelector = AddChildNode(FindRoot(ParentGraph)
				, UBehaviorTreeGraphNode_Composite::StaticClass(), UBTComposite_Selector::StaticClass());
			SubtreeTaskNode = AddChildNode(ParentSelector
				, UBehaviorTreeGraphNode_SubtreeTask::StaticClass(), UBTTask_RunBehavior::StaticClass());
			SetSubtreeAsset(SubtreeTaskNode, Subtree);
		}
	};
} // namespace UE::BehaviorTreeEditor::Private::SubtreeUndoTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBehaviorTreeGraphRefreshAfterUndoRecopiesInjectedNodesTest
	, "System.AI.Scripting.BehaviorTree.Graph.RefreshAfterUndoRecopiesInjectedRootDecorators"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBehaviorTreeGraphRefreshAfterUndoRecopiesInjectedNodesTest::RunTest(const FString& Parameters)
{
	using namespace UE::BehaviorTreeEditor::Private::SubtreeUndoTest;

	UTEST_FALSE(TEXT("No editor transaction is open"), GEditor->Trans->IsActive());
	FScopedUndoBuffer UndoBuffer;
	FTestAssetSandbox Sandbox(TEXT("BTGraphUndoTest"));
	FSubtreeFixture Fixture(Sandbox);
	UTEST_NOT_NULL(TEXT("Fixture built the subtree's sequence"), Fixture.SubtreeSequence);
	UTEST_NOT_NULL(TEXT("Fixture built the parent's subtree task node"), Fixture.SubtreeTaskNode);
	UTEST_TRUE(TEXT("Parent copies the subtree's root decorator"), Fixture.ParentGraph->UpdateInjectedNodes());
	UTEST_EQUAL(TEXT("One injected copy"), CountInjectedDecorators(Fixture.SubtreeTaskNode), 1);

	AddDecorator(Fixture.SubtreeSequence, UBTDecorator_Cooldown::StaticClass());

	// a transacted refresh
	bool bRefreshed = false;
	{
		const FScopedTransaction Transaction(NSLOCTEXT("BehaviorTreeGraphUndoTest", "Refresh", "Refresh injected nodes"));
		bRefreshed = Fixture.ParentGraph->UpdateInjectedNodes();
	}
	UTEST_TRUE(TEXT("Refresh copies the second decorator"), bRefreshed);
	UTEST_EQUAL(TEXT("Two injected copies"), CountInjectedDecorators(Fixture.SubtreeTaskNode), 2);

	UTEST_EQUAL(TEXT("The refresh transaction is on top of the undo stack")
		, GEditor->Trans->GetUndoContext().Title.ToString(), FString(TEXT("Refresh injected nodes")));
	UTEST_TRUE(TEXT("Undo the refresh"), GEditor->UndoTransaction());
	UTEST_EQUAL(TEXT("Undo restores the single copy"), CountInjectedDecorators(Fixture.SubtreeTaskNode), 1);

	UTEST_TRUE(TEXT("Refresh after undo re-copies"), Fixture.ParentGraph->UpdateInjectedNodes());
	UTEST_EQUAL(TEXT("Two injected copies again"), CountInjectedDecorators(Fixture.SubtreeTaskNode), 2);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBehaviorTreeGraphRawSubtreeWriteAfterUndoneSetTest
	, "System.AI.Scripting.BehaviorTree.Graph.RawSubtreeWriteAfterUndoneSetIsPickedUpByRefresh"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBehaviorTreeGraphRawSubtreeWriteAfterUndoneSetTest::RunTest(const FString& Parameters)
{
	using namespace UE::BehaviorTreeEditor::Private::SubtreeUndoTest;

	UTEST_FALSE(TEXT("No editor transaction is open"), GEditor->Trans->IsActive());
	FScopedUndoBuffer UndoBuffer;
	FTestAssetSandbox Sandbox(TEXT("BTGraphUndoTest"));
	FSubtreeFixture Fixture(Sandbox);
	UTEST_NOT_NULL(TEXT("Fixture built the parent's subtree task node"), Fixture.SubtreeTaskNode);
	UTEST_TRUE(TEXT("Parent copies the subtree's root decorator"), Fixture.ParentGraph->UpdateInjectedNodes());

	UBehaviorTreeGraphNode* const SecondTaskNode = AddChildNode(Fixture.ParentSelector
		, UBehaviorTreeGraphNode_SubtreeTask::StaticClass(), UBTTask_RunBehavior::StaticClass());
	UTEST_NOT_NULL(TEXT("Second subtree task node"), SecondTaskNode);

	// a transacted subtree assignment plus refresh on the new node, then undone
	bool bRefreshed = false;
	{
		const FScopedTransaction Transaction(NSLOCTEXT("BehaviorTreeGraphUndoTest", "SetSubtree", "Set subtree"));
		SecondTaskNode->NodeInstance->Modify();
		SetSubtreeAsset(SecondTaskNode, Fixture.Subtree);
		bRefreshed = Fixture.ParentGraph->UpdateInjectedNodes();
	}
	UTEST_TRUE(TEXT("Refresh copies into the second node"), bRefreshed);
	UTEST_EQUAL(TEXT("One injected copy on the second node"), CountInjectedDecorators(SecondTaskNode), 1);

	UTEST_EQUAL(TEXT("The assignment transaction is on top of the undo stack")
		, GEditor->Trans->GetUndoContext().Title.ToString(), FString(TEXT("Set subtree")));
	UTEST_TRUE(TEXT("Undo the assignment"), GEditor->UndoTransaction());
	UTEST_EQUAL(TEXT("Undo removes the copy"), CountInjectedDecorators(SecondTaskNode), 0);
	UTEST_NULL(TEXT("Undo clears the subtree asset"), CastChecked<UBTTask_RunBehavior>(SecondTaskNode->NodeInstance)->GetSubtreeAsset());

	// the same assignment written straight to the property, outside any transaction
	SetSubtreeAsset(SecondTaskNode, Fixture.Subtree);
	UTEST_TRUE(TEXT("Raw write after an undone set is picked up by a refresh"), Fixture.ParentGraph->UpdateInjectedNodes());
	UTEST_EQUAL(TEXT("One injected copy on the second node again"), CountInjectedDecorators(SecondTaskNode), 1);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
