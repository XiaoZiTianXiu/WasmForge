// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIGraphTypes.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/Composites/BTComposite_Selector.h"
#include "BehaviorTree/Decorators/BTDecorator_Cooldown.h"
#include "BehaviorTree/Tasks/BTTask_RunBehavior.h"
#include "BehaviorTreeGraph.h"
#include "BehaviorTreeGraphNode.h"
#include "BehaviorTreeGraphNode_Composite.h"
#include "BehaviorTreeGraphNode_Decorator.h"
#include "BehaviorTreeGraphNode_Root.h"
#include "BehaviorTreeGraphNode_SubtreeTask.h"
#include "EdGraph/EdGraphPin.h"
#include "FileHelpers.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Misc/AutomationTest.h"
#include "Tests/TestAssetSandbox.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::BehaviorTreeEditor::Private::GraphSaveTest
{
	constexpr int32 ChildVerticalSpacing = 200;

	/** Builds a tree asset with an editable graph the way FBehaviorTreeEditor::RestoreBehaviorTree does, without opening the editor. */
	UBehaviorTree* CreateTreeWithGraph(const FString& Folder, const TCHAR* Prefix)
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

	UEdGraphPin* FindPin(const UEdGraphNode* Node, EEdGraphPinDirection Direction)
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

	UBehaviorTreeGraphNode_Root* FindRoot(const UBehaviorTreeGraph* Graph)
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

	/** Spawns a top-level graph node wrapping InstanceClass and links it under Parent; untransacted, unlike the schema's node actions. */
	UBehaviorTreeGraphNode* AddChildNode(UBehaviorTreeGraphNode* Parent, UClass* GraphNodeClass, UClass* InstanceClass)
	{
		UBehaviorTreeGraph* const Graph = CastChecked<UBehaviorTreeGraph>(Parent->GetGraph());
		UBehaviorTreeGraphNode* const Child = NewObject<UBehaviorTreeGraphNode>(Graph, GraphNodeClass, NAME_None, RF_Transactional);
		Child->ClassData = FGraphNodeClassData(InstanceClass, FString());
		Child->CreateNewGuid();
		Graph->AddNode(Child, /*bUserAction*/false, /*bSelectNewNode*/false);
		Child->PostPlacedNewNode();
		Child->AllocateDefaultPins();
		Child->NodePosY = Parent->NodePosY + ChildVerticalSpacing;

		FindPin(Parent, EGPD_Output)->MakeLinkTo(FindPin(Child, EGPD_Input));
		Graph->UpdateAsset(UBehaviorTreeGraph::KeepRebuildCounter);
		return Child;
	}

	UBehaviorTreeGraphNode* AddDecorator(UBehaviorTreeGraphNode* Owner, UClass* DecoratorClass)
	{
		UBehaviorTreeGraph* const Graph = CastChecked<UBehaviorTreeGraph>(Owner->GetGraph());
		UBehaviorTreeGraphNode_Decorator* const SubNode = NewObject<UBehaviorTreeGraphNode_Decorator>(Graph, NAME_None, RF_Transactional);
		SubNode->ClassData = FGraphNodeClassData(DecoratorClass, FString());
		Owner->AddSubNode(SubNode, Graph);
		return SubNode;
	}

	UBehaviorTreeGraphNode* FindInjectedDecorator(const UBehaviorTreeGraphNode* SubtreeNode)
	{
		for (UBehaviorTreeGraphNode* const Decorator : SubtreeNode->Decorators)
		{
			if (Decorator && Decorator->bInjectedNode)
			{
				return Decorator;
			}
		}
		return nullptr;
	}
} // namespace UE::BehaviorTreeEditor::Private::GraphSaveTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBehaviorTreeGraphPackageSaveRefreshesInjectedNodesTest
	, "System.AI.Scripting.BehaviorTree.Graph.PackageSaveRefreshesInjectedRootDecorators"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBehaviorTreeGraphPackageSaveRefreshesInjectedNodesTest::RunTest(const FString& Parameters)
{
	using namespace UE::BehaviorTreeEditor::Private::GraphSaveTest;

	FTestAssetSandbox Sandbox(TEXT("BTGraphSaveTest"));

	// subtree: Root -> Selector with one root-level decorator
	UBehaviorTree* const Subtree = CreateTreeWithGraph(Sandbox.Folder(), TEXT("BT_Sub"));
	UBehaviorTreeGraph* const SubtreeGraph = CastChecked<UBehaviorTreeGraph>(Subtree->BTGraph);
	UBehaviorTreeGraphNode* const SubtreeSelector = AddChildNode(FindRoot(SubtreeGraph)
		, UBehaviorTreeGraphNode_Composite::StaticClass(), UBTComposite_Selector::StaticClass());
	UBehaviorTreeGraphNode* const RootDecorator = AddDecorator(SubtreeSelector, UBTDecorator_Cooldown::StaticClass());
	UBTDecorator_Cooldown* const SubtreeCooldown = CastChecked<UBTDecorator_Cooldown>(RootDecorator->NodeInstance);
	SubtreeCooldown->NodeName = TEXT("Before");

	// parent: Root -> Selector -> RunBehavior(Subtree)
	UBehaviorTree* const Parent = CreateTreeWithGraph(Sandbox.Folder(), TEXT("BT_Parent"));
	UBehaviorTreeGraph* const ParentGraph = CastChecked<UBehaviorTreeGraph>(Parent->BTGraph);
	UBehaviorTreeGraphNode* const ParentSelector = AddChildNode(FindRoot(ParentGraph)
		, UBehaviorTreeGraphNode_Composite::StaticClass(), UBTComposite_Selector::StaticClass());
	UBehaviorTreeGraphNode* const SubtreeTaskNode = AddChildNode(ParentSelector
		, UBehaviorTreeGraphNode_SubtreeTask::StaticClass(), UBTTask_RunBehavior::StaticClass());
	UBTTask_RunBehavior* const RunBehavior = CastChecked<UBTTask_RunBehavior>(SubtreeTaskNode->NodeInstance);
	const FProperty* const BehaviorAssetProperty = UBTTask_RunBehavior::StaticClass()->FindPropertyByName(TEXT("BehaviorAsset"));
	CastFieldChecked<const FObjectProperty>(BehaviorAssetProperty)->SetObjectPropertyValue_InContainer(RunBehavior, Subtree);

	UTEST_TRUE(TEXT("Parent picks up the subtree's root decorator"), ParentGraph->UpdateInjectedNodes());
	UBehaviorTreeGraphNode* Injected = FindInjectedDecorator(SubtreeTaskNode);
	UTEST_NOT_NULL(TEXT("Injected decorator copy exists"), Injected);
	UTEST_EQUAL(TEXT("Injected copy reflects the subtree's decorator")
		, CastChecked<UBTNode>(Injected->NodeInstance)->NodeName, FString(TEXT("Before")));

	// a settings-only edit in the subtree,
	// saved through the package path (Save All, content browser, scripted save) rather than the editor toolbar
	SubtreeCooldown->NodeName = TEXT("After");
	Subtree->MarkPackageDirty();
	UTEST_FALSE(TEXT("The edit alone leaves the parent unrefreshed"), ParentGraph->UpdateInjectedNodes());
	UTEST_TRUE(TEXT("Subtree package saved"), UEditorLoadingAndSavingUtils::SavePackages({ Subtree->GetPackage() }, /*bOnlyDirty*/false));

	UTEST_TRUE(TEXT("Parent sees the subtree change after a package save"), ParentGraph->UpdateInjectedNodes());
	Injected = FindInjectedDecorator(SubtreeTaskNode);
	UTEST_NOT_NULL(TEXT("Injected decorator copy still exists"), Injected);
	UTEST_EQUAL(TEXT("Injected copy picked up the edited decorator")
		, CastChecked<UBTNode>(Injected->NodeInstance)->NodeName, FString(TEXT("After")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
