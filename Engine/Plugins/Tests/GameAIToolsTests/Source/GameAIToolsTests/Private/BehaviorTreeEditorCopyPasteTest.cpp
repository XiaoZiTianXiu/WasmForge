// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIGraphTypes.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BTCompositeNode.h"
#include "BehaviorTree/Composites/BTComposite_Selector.h"
#include "BehaviorTree/Composites/BTComposite_Sequence.h"
#include "BehaviorTree/Decorators/BTDecorator_Cooldown.h"
#include "BehaviorTree/Services/BTService_DefaultFocus.h"
#include "BehaviorTree/Tasks/BTTask_RunBehavior.h"
#include "BehaviorTree/Tasks/BTTask_Wait.h"
#include "BehaviorTreeDecoratorGraph.h"
#include "BehaviorTreeDecoratorGraphNode_Decorator.h"
#include "BehaviorTreeDecoratorGraphNode_Logic.h"
#include "BehaviorTreeEditor.h"
#include "BehaviorTreeGraph.h"
#include "BehaviorTreeGraphNode_Composite.h"
#include "BehaviorTreeGraphNode_CompositeDecorator.h"
#include "BehaviorTreeGraphNode_Decorator.h"
#include "BehaviorTreeGraphNode_Root.h"
#include "BehaviorTreeGraphNode_Service.h"
#include "BehaviorTreeGraphNode_SubtreeTask.h"
#include "BehaviorTreeGraphNode_Task.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "Editor.h"
#include "Framework/Docking/TabManager.h"
#include "GraphEditor.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "Widgets/Docking/SDockTab.h"

#if WITH_AUTOMATION_TESTS

namespace UE::BehaviorTreeEditor::Private
{
	// Main-graph nodes other than the root, in graph order.
	TArray<UBehaviorTreeGraphNode*> GetBranchNodes(const UBehaviorTreeGraph& Graph)
	{
		TArray<UBehaviorTreeGraphNode*> Nodes;
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			UBehaviorTreeGraphNode* BTNode = Cast<UBehaviorTreeGraphNode>(Node);
			if (BTNode && !BTNode->IsA<UBehaviorTreeGraphNode_Root>())
			{
				Nodes.Add(BTNode);
			}
		}
		return Nodes;
	}

	template <typename TGraphNode>
	TGraphNode* SpawnNode(UBehaviorTreeGraph& Graph, UClass* InstanceClass, UBehaviorTreeGraphNode* Parent, int32 PosY)
	{
		TGraphNode* Node = NewObject<TGraphNode>(&Graph, NAME_None, RF_Transactional);
		Node->ClassData = FGraphNodeClassData(InstanceClass, FString());
		Node->CreateNewGuid();
		Graph.AddNode(Node, /*bUserAction*/false, /*bSelectNewNode*/false);
		Node->PostPlacedNewNode();
		Node->AllocateDefaultPins();
		Node->NodePosX = Parent ? Parent->NodePosX + Parent->GetOutputPin()->LinkedTo.Num() * 300 : 0;
		Node->NodePosY = PosY;
		if (Parent)
		{
			Parent->GetOutputPin()->MakeLinkTo(Node->GetInputPin());
		}
		return Node;
	}

	template <typename TGraphNode>
	TGraphNode* AttachSubnode(UBehaviorTreeGraph& Graph, UBehaviorTreeGraphNode& Owner, UClass* InstanceClass)
	{
		TGraphNode* Node = NewObject<TGraphNode>(&Graph, NAME_None, RF_Transactional);
		if (InstanceClass)
		{
			Node->ClassData = FGraphNodeClassData(InstanceClass, FString());
		}
		Owner.AddSubNode(Node, &Graph);
		return Node;
	}

	UBehaviorTreeDecoratorGraphNode_Logic* FindLogicNode(const UEdGraph& LogicGraph, EDecoratorLogicMode::Type Mode)
	{
		for (UEdGraphNode* Node : LogicGraph.Nodes)
		{
			UBehaviorTreeDecoratorGraphNode_Logic* Logic = Cast<UBehaviorTreeDecoratorGraphNode_Logic>(Node);
			if (Logic && Logic->LogicMode == Mode)
			{
				return Logic;
			}
		}
		return nullptr;
	}

	float CooldownOf(const UObject* Instance)
	{
		const UBTDecorator_Cooldown* Cooldown = Cast<UBTDecorator_Cooldown>(Instance);
		return Cooldown ? Cooldown->CoolDownTime.GetValue(static_cast<const UBlackboardComponent*>(nullptr)) : -1.f;
	}

	FString LogicSummary(const UBehaviorTreeGraphNode_CompositeDecorator& Composite)
	{
		TArray<UBTDecorator*> Decorators;
		TArray<FBTDecoratorLogic> Operations;
		Composite.CollectDecoratorData(Decorators, Operations);
		FString Summary = FString::Printf(TEXT("logic nodes=%d decorators=%d ops=")
			, Composite.GetBoundGraph() ? Composite.GetBoundGraph()->Nodes.Num() : 0, Decorators.Num());
		for (const FBTDecoratorLogic& Op : Operations)
		{
			Summary += FString::Printf(TEXT("%d:%d,"), static_cast<int32>(Op.Operation), static_cast<int32>(Op.Number));
		}
		for (const UBTDecorator* Decorator : Decorators)
		{
			Summary += FString::Printf(TEXT(" %s(%.1f)"), *GetNameSafe(Decorator ? Decorator->GetClass() : nullptr), CooldownOf(Decorator));
		}
		return Summary;
	}

	// Class, subnode count and the settings the test sets, in one line.
	FString Describe(const UBehaviorTreeGraphNode& Node)
	{
		FString Line = FString::Printf(TEXT("%s instance=%s subnodes=%d decorators=%d services=%d"), *Node.GetClass()->GetName()
			, *GetNameSafe(Node.NodeInstance ? Node.NodeInstance->GetClass() : nullptr)
			, Node.SubNodes.Num(), Node.Decorators.Num(), Node.Services.Num());
		if (const UBTTask_Wait* Wait = Cast<UBTTask_Wait>(Node.NodeInstance))
		{
			Line += FString::Printf(TEXT(" wait=%.1f"), Wait->WaitTime.GetValue(static_cast<const UBlackboardComponent*>(nullptr)));
		}
		if (const UBTTask_RunBehavior* Run = Cast<UBTTask_RunBehavior>(Node.NodeInstance))
		{
			Line += FString::Printf(TEXT(" subtree=%s"), *GetNameSafe(Run->GetSubtreeAsset()));
		}
		if (const UBehaviorTreeGraphNode_CompositeDecorator* Composite = Cast<UBehaviorTreeGraphNode_CompositeDecorator>(&Node))
		{
			Line += TEXT(" ") + LogicSummary(*Composite);
		}
		if (Node.NodeInstance && Node.NodeInstance->IsA<UBTDecorator_Cooldown>())
		{
			Line += FString::Printf(TEXT(" cooldown=%.1f"), CooldownOf(Node.NodeInstance));
		}
		Line += FString::Printf(TEXT(" links_in=%d links_out=%d"), Node.GetInputPin() ? Node.GetInputPin()->LinkedTo.Num() : 0
			, Node.GetOutputPin() ? Node.GetOutputPin()->LinkedTo.Num() : 0);
		return Line;
	}
}

/**
 * Copy, paste, cut and duplicate through the Behavior Tree editor toolkit carry a branch with its decorators, services,
 * subtree task and composite decorator, with settings intact and on new instances.
 * Logs one line per node per step so two runs can be diffed.
 * Needs the editor UI: without a graph tab the test warns and does not run.
 * Copy and paste go through the in-process clipboard (Platform.UseInProcessClipboard), so no OS clipboard is needed.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBehaviorTreeEditorCopyPasteTest, "System.AI.Editor.BehaviorTree.CopyPasteThroughToolkit"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FBehaviorTreeEditorCopyPasteTest::RunTest(const FString& Parameters)
{
	using namespace UE::BehaviorTreeEditor::Private;

	// the toolkit copies and pastes through FPlatformApplicationMisc, so the in-process buffer keeps the test off the OS clipboard
	IConsoleVariable* const InProcessClipboard = IConsoleManager::Get().FindConsoleVariable(TEXT("Platform.UseInProcessClipboard"));
	if (!TestNotNull(TEXT("Platform.UseInProcessClipboard"), InProcessClipboard))
	{
		return false;
	}
	const bool bPreviousInProcessClipboard = InProcessClipboard->GetBool();
	InProcessClipboard->SetWithCurrentPriority(true, NAME_None, ECVF_SetByConsole, ECVF_SetByCode);
	ON_SCOPE_EXIT
	{
		InProcessClipboard->SetWithCurrentPriority(bPreviousInProcessClipboard, NAME_None, ECVF_SetByConsole, ECVF_SetByCode);
	};
	if (!TestTrue(TEXT("In-process clipboard enabled"), FPlatformApplicationMisc::IsUsingInProcessClipboard()))
	{
		return false;
	}
	// runs before the restore above, so the buffer is emptied while it is still the in-process one
	ON_SCOPE_EXIT
	{
		FPlatformApplicationMisc::ClipboardCopy(TEXT(""));
	};
	FPlatformApplicationMisc::ClipboardCopy(TEXT(""));

	UPackage* Package = CreatePackage(TEXT("/Temp/BehaviorTreeEditorCopyPasteTest/Tree"));
	Package->SetFlags(RF_Transient);
	UBehaviorTree* Tree = NewObject<UBehaviorTree>(Package, TEXT("Tree"), RF_Public | RF_Standalone | RF_Transactional);
	UBehaviorTree* Subtree = NewObject<UBehaviorTree>(Package, TEXT("Subtree"), RF_Public | RF_Standalone | RF_Transactional);

	UAssetEditorSubsystem* AssetEditors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	AssetEditors->OpenEditorForAsset(Tree);
	IAssetEditorInstance* Instance = AssetEditors->FindEditorForAsset(Tree, /*bFocusIfOpen*/false);
	ON_SCOPE_EXIT
	{
		AssetEditors->CloseAllEditorsForAsset(Tree);
		Tree->ClearFlags(RF_Standalone);
		Subtree->ClearFlags(RF_Standalone);
	};
	FBehaviorTreeEditor* Toolkit = Instance ? static_cast<FBehaviorTreeEditor*>(static_cast<IBehaviorTreeEditor*>(Instance)) : nullptr;
	const TSharedPtr<SDockTab> GraphTab = Toolkit && Toolkit->GetTabManager().IsValid()
		? Toolkit->GetTabManager()->FindExistingLiveTab(FTabId(TEXT("Document"))) : nullptr;
	if (!GraphTab.IsValid() || GraphTab->GetContent()->GetType() != TEXT("SGraphEditor"))
	{
		AddWarning(TEXT("No graph tab in this session; the toolkit copy/paste check needs the editor UI and did not run."));
		return true;
	}
	const TSharedRef<SGraphEditor> GraphEditor = StaticCastSharedRef<SGraphEditor>(GraphTab->GetContent());
	UBehaviorTreeGraph* Graph = Cast<UBehaviorTreeGraph>(Tree->BTGraph);
	if (!TestNotNull(TEXT("The toolkit created the graph"), Graph))
	{
		return false;
	}
	UBehaviorTreeGraphNode_Root* Root = nullptr;
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		Root = Cast<UBehaviorTreeGraphNode_Root>(Node);
		if (Root)
		{
			break;
		}
	}
	if (!TestNotNull(TEXT("Root node"), Root))
	{
		return false;
	}
	CA_ASSUME(Root);

	// root -> selector -> [wait task (cooldown decorator, focus service), run-behavior task, sequence (composite decorator) -> wait task]
	UBehaviorTreeGraphNode_Composite* Selector = SpawnNode<UBehaviorTreeGraphNode_Composite>(*Graph, UBTComposite_Selector::StaticClass(), Root, 100);
	UBehaviorTreeGraphNode_Task* WaitTask = SpawnNode<UBehaviorTreeGraphNode_Task>(*Graph, UBTTask_Wait::StaticClass(), Selector, 200);
	UBehaviorTreeGraphNode_SubtreeTask* RunTask = SpawnNode<UBehaviorTreeGraphNode_SubtreeTask>(*Graph, UBTTask_RunBehavior::StaticClass()
		, Selector, 200);
	UBehaviorTreeGraphNode_Composite* Sequence = SpawnNode<UBehaviorTreeGraphNode_Composite>(*Graph, UBTComposite_Sequence::StaticClass()
		, Selector, 200);
	UBehaviorTreeGraphNode_Task* InnerTask = SpawnNode<UBehaviorTreeGraphNode_Task>(*Graph, UBTTask_Wait::StaticClass(), Sequence, 300);
	UBehaviorTreeGraphNode_Decorator* Cooldown = AttachSubnode<UBehaviorTreeGraphNode_Decorator>(*Graph, *WaitTask
		, UBTDecorator_Cooldown::StaticClass());
	UBehaviorTreeGraphNode_Service* Focus = AttachSubnode<UBehaviorTreeGraphNode_Service>(*Graph, *WaitTask, UBTService_DefaultFocus::StaticClass());
	UBehaviorTreeGraphNode_CompositeDecorator* Composite = AttachSubnode<UBehaviorTreeGraphNode_CompositeDecorator>(*Graph, *Sequence, nullptr);
	if (!TestNotNull(TEXT("Wait instance"), Cast<UBTTask_Wait>(WaitTask->NodeInstance))
		|| !TestNotNull(TEXT("Cooldown instance"), Cast<UBTDecorator_Cooldown>(Cooldown->NodeInstance))
		|| !TestNotNull(TEXT("Focus instance"), Cast<UBTService_DefaultFocus>(Focus->NodeInstance))
		|| !TestNotNull(TEXT("Run behavior instance"), Cast<UBTTask_RunBehavior>(RunTask->NodeInstance))
		|| !TestNotNull(TEXT("Composite decorator logic graph"), Cast<UBehaviorTreeDecoratorGraph>(Composite->GetBoundGraph())))
	{
		return false;
	}
	CastChecked<UBTTask_Wait>(WaitTask->NodeInstance)->WaitTime = 7.f;
	CastChecked<UBTDecorator_Cooldown>(Cooldown->NodeInstance)->CoolDownTime = 5.f;
	FObjectPropertyBase* SubtreeProperty = FindFProperty<FObjectPropertyBase>(UBTTask_RunBehavior::StaticClass(), TEXT("BehaviorAsset"));
	if (!TestNotNull(TEXT("BehaviorAsset property"), SubtreeProperty))
	{
		return false;
	}
	SubtreeProperty->SetObjectPropertyValue_InContainer(RunTask->NodeInstance, Subtree);

	// composite decorator: (cooldown AND cooldown) -> result
	UEdGraph* LogicGraph = Composite->GetBoundGraph();
	UBehaviorTreeDecoratorGraphNode_Logic* Sink = FindLogicNode(*LogicGraph, EDecoratorLogicMode::Sink);
	if (!TestNotNull(TEXT("Logic graph output node"), Sink))
	{
		return false;
	}
	UBehaviorTreeDecoratorGraphNode_Logic* And = NewObject<UBehaviorTreeDecoratorGraphNode_Logic>(LogicGraph, NAME_None, RF_Transactional);
	And->LogicMode = EDecoratorLogicMode::And;
	And->CreateNewGuid();
	LogicGraph->AddNode(And, /*bUserAction*/false, /*bSelectNewNode*/false);
	And->PostPlacedNewNode();
	And->AllocateDefaultPins();
	TArray<UBehaviorTreeDecoratorGraphNode_Decorator*> Conditions;
	for (int32 Index = 0; Index < 2; ++Index)
	{
		UBehaviorTreeDecoratorGraphNode_Decorator* Condition
			= NewObject<UBehaviorTreeDecoratorGraphNode_Decorator>(LogicGraph, NAME_None, RF_Transactional);
		Condition->ClassData = FGraphNodeClassData(UBTDecorator_Cooldown::StaticClass(), FString());
		Condition->CreateNewGuid();
		LogicGraph->AddNode(Condition, /*bUserAction*/false, /*bSelectNewNode*/false);
		Condition->PostPlacedNewNode();
		Condition->AllocateDefaultPins();
		TestTrue(TEXT("Condition feeds the And"), LogicGraph->GetSchema()->TryCreateConnection(Condition->GetOutputPin(), And->GetInputPin(Index)));
		Conditions.Add(Condition);
	}
	TestTrue(TEXT("And feeds the output"), LogicGraph->GetSchema()->TryCreateConnection(And->GetOutputPin(), Sink->GetInputPin()));
	if (!TestNotNull(TEXT("Condition instance"), Cast<UBTDecorator_Cooldown>(Conditions[1]->NodeInstance)))
	{
		return false;
	}
	CastChecked<UBTDecorator_Cooldown>(Conditions[1]->NodeInstance)->CoolDownTime = 3.f;
	Composite->OnInnerGraphChanged();
	Graph->UpdateAsset(UBehaviorTreeGraph::ClearDebuggerFlags);

	const UBTCompositeNode* CompiledRoot = Tree->RootNode;
	if (!TestTrue(TEXT("Compiled root is the selector with three children"), CompiledRoot && CompiledRoot->IsA<UBTComposite_Selector>()
		&& CompiledRoot->GetChildrenNum() == 3))
	{
		return false;
	}
	CA_ASSUME(CompiledRoot);
	TestEqual(TEXT("Compiled composite decorator has two conditions"), CompiledRoot->Children[2].Decorators.Num(), 2);
	TestEqual(TEXT("Compiled composite decorator has And + two leaves"), CompiledRoot->Children[2].DecoratorOps.Num(), 3);
	const FString OriginalLogic = LogicSummary(*Composite);

	auto LogStep = [this, Graph](const TCHAR* Step)
	{
		AddInfo(FString::Printf(TEXT("[%s] main nodes=%d"), Step, Graph->Nodes.Num()));
		for (const UBehaviorTreeGraphNode* Node : GetBranchNodes(*Graph))
		{
			AddInfo(FString::Printf(TEXT("[%s] %s"), Step, *Describe(*Node)));
			for (const UAIGraphNode* SubNode : Node->SubNodes)
			{
				AddInfo(FString::Printf(TEXT("[%s]   sub %s"), Step, *Describe(*CastChecked<UBehaviorTreeGraphNode>(SubNode))));
			}
		}
	};
	LogStep(TEXT("built"));

	// copy + paste the branch below the root: a second, unlinked selector with the same children, subnodes and settings
	FString Clipboard;
	GraphEditor->ClearSelectionSet();
	TArray<UClass*> SelectionOrder;
	for (UBehaviorTreeGraphNode* Node : GetBranchNodes(*Graph))
	{
		GraphEditor->SetNodeSelection(Node, true);
		SelectionOrder.Add(Node->NodeInstance ? Node->NodeInstance->GetClass() : nullptr);
	}
	Toolkit->CopySelectedNodes();
	FPlatformApplicationMisc::ClipboardPaste(Clipboard);
	if (!TestTrue(TEXT("The copy put node text on the clipboard"), Clipboard.Contains(TEXT("Begin Object"))))
	{
		return false;
	}
	Toolkit->PasteNodes();
	LogStep(TEXT("pasted"));
	TArray<UBehaviorTreeGraphNode*> Branch = GetBranchNodes(*Graph);
	if (!TestEqual(TEXT("Paste doubled the branch to ten nodes"), Branch.Num(), 10))
	{
		return false;
	}
	const FGraphPanelSelectionSet& AfterPaste = GraphEditor->GetSelectedNodes();
	UBehaviorTreeGraphNode_Composite* PastedSelector = nullptr;
	UBehaviorTreeGraphNode_Task* PastedWait = nullptr;
	UBehaviorTreeGraphNode_SubtreeTask* PastedRun = nullptr;
	UBehaviorTreeGraphNode_Composite* PastedSequence = nullptr;
	int32 SelectedPasted = 0;
	for (UBehaviorTreeGraphNode* Node : Branch)
	{
		const bool bOriginal = Node == Selector || Node == WaitTask || Node == RunTask || Node == Sequence || Node == InnerTask;
		TestEqual(TEXT("Pasted nodes are selected and originals are not"), AfterPaste.Contains(Node), !bOriginal);
		if (bOriginal)
		{
			continue;
		}
		++SelectedPasted;
		if (Node->NodeInstance && Node->NodeInstance->IsA<UBTComposite_Selector>())
		{
			PastedSelector = Cast<UBehaviorTreeGraphNode_Composite>(Node);
		}
		else if (Node->NodeInstance && Node->NodeInstance->IsA<UBTComposite_Sequence>())
		{
			PastedSequence = Cast<UBehaviorTreeGraphNode_Composite>(Node);
		}
		else if (UBehaviorTreeGraphNode_SubtreeTask* Run = Cast<UBehaviorTreeGraphNode_SubtreeTask>(Node))
		{
			PastedRun = Run;
		}
		else if (Node->SubNodes.Num() > 0)
		{
			PastedWait = Cast<UBehaviorTreeGraphNode_Task>(Node);
		}
	}
	TestEqual(TEXT("Five pasted nodes"), SelectedPasted, 5);
	TArray<UClass*> PasteOrder;
	for (const UBehaviorTreeGraphNode* Node : Branch)
	{
		if (AfterPaste.Contains(Node))
		{
			PasteOrder.Add(Node->NodeInstance ? Node->NodeInstance->GetClass() : nullptr);
		}
	}
	TestEqual(TEXT("Pasted nodes keep the selection's order in the graph"), PasteOrder, SelectionOrder);
	if (!TestNotNull(TEXT("Pasted selector"), PastedSelector) || !TestNotNull(TEXT("Pasted wait task"), PastedWait)
		|| !TestNotNull(TEXT("Pasted run task"), PastedRun) || !TestNotNull(TEXT("Pasted sequence"), PastedSequence))
	{
		return false;
	}
	CA_ASSUME(PastedSelector && PastedWait && PastedRun && PastedSequence);
	TestTrue(TEXT("Root still linked only to the original selector"), Root->GetOutputPin()->LinkedTo.Num() == 1
		&& Root->GetOutputPin()->LinkedTo[0]->GetOwningNode() == Selector);
	TestEqual(TEXT("Pasted selector is unlinked above"), PastedSelector->GetInputPin()->LinkedTo.Num(), 0);
	TestEqual(TEXT("Pasted selector keeps its three children"), PastedSelector->GetOutputPin()->LinkedTo.Num(), 3);
	TestTrue(TEXT("Pasted children hang off the pasted selector"), PastedWait->GetInputPin()->LinkedTo.Num() == 1
		&& PastedWait->GetInputPin()->LinkedTo[0]->GetOwningNode() == PastedSelector
		&& PastedSequence->GetOutputPin()->LinkedTo.Num() == 1);
	TestTrue(TEXT("Pasted wait task carries the decorator and the service"), PastedWait->Decorators.Num() == 1 && PastedWait->Services.Num() == 1
		&& PastedWait->SubNodes.Num() == 2);
	for (UAIGraphNode* SubNode : PastedWait->SubNodes)
	{
		TestFalse(TEXT("Pasted subnode is not in the selection"), AfterPaste.Contains(SubNode));
	}
	const UBTTask_Wait* PastedWaitInstance = Cast<UBTTask_Wait>(PastedWait->NodeInstance);
	TestTrue(TEXT("Pasted wait is a new instance with the setting"), PastedWaitInstance && PastedWaitInstance != WaitTask->NodeInstance
		&& FMath::IsNearlyEqual(PastedWaitInstance->WaitTime.GetValue(static_cast<const UBlackboardComponent*>(nullptr)), 7.f));
	const UObject* PastedCooldown = PastedWait->Decorators.Num() ? PastedWait->Decorators[0]->NodeInstance.Get() : nullptr;
	TestTrue(TEXT("Pasted decorator is a new cooldown with the setting"), PastedCooldown && PastedCooldown != Cooldown->NodeInstance
		&& PastedCooldown->GetClass() == UBTDecorator_Cooldown::StaticClass() && FMath::IsNearlyEqual(CooldownOf(PastedCooldown), 5.f));
	TestTrue(TEXT("Pasted instances belong to the tree"), PastedCooldown && PastedCooldown->GetOuter() == Tree
		&& PastedWaitInstance && PastedWaitInstance->GetOuter() == Tree);
	TestTrue(TEXT("Pasted subnodes point at the pasted owner"), PastedWait->SubNodes.Num() == 2
		&& PastedWait->SubNodes[0]->ParentNode == PastedWait && PastedWait->SubNodes[1]->ParentNode == PastedWait);
	const UBTTask_RunBehavior* PastedRunInstance = Cast<UBTTask_RunBehavior>(PastedRun->NodeInstance);
	TestTrue(TEXT("Pasted run task keeps the subtree"), PastedRunInstance && PastedRunInstance != RunTask->NodeInstance
		&& PastedRunInstance->GetSubtreeAsset() == Subtree);
	const UBehaviorTreeGraphNode_CompositeDecorator* PastedComposite = PastedSequence->Decorators.Num()
		? Cast<UBehaviorTreeGraphNode_CompositeDecorator>(PastedSequence->Decorators[0]) : nullptr;
	if (TestNotNull(TEXT("Pasted sequence carries the composite decorator"), PastedComposite))
	{
		TestTrue(TEXT("Pasted composite decorator has its own logic graph"), PastedComposite->GetBoundGraph()
			&& PastedComposite->GetBoundGraph() != LogicGraph);
		TestEqual(TEXT("Pasted composite decorator logic matches"), LogicSummary(*PastedComposite), OriginalLogic);
		TArray<UBTDecorator*> PastedConditions;
		TArray<FBTDecoratorLogic> PastedOps;
		PastedComposite->CollectDecoratorData(PastedConditions, PastedOps);
		TestTrue(TEXT("Pasted conditions are new instances owned by the tree"), PastedConditions.Num() == 2
			&& PastedConditions[0] != Conditions[0]->NodeInstance
			&& PastedConditions[1] != Conditions[1]->NodeInstance && PastedConditions[1]->GetOuter() == Tree);
	}
	Graph->UpdateAsset(UBehaviorTreeGraph::ClearDebuggerFlags);
	TestTrue(TEXT("Unlinked copy does not compile into the tree"), Tree->RootNode && Tree->RootNode->GetChildrenNum() == 3);

	// cut removes every node but the root, paste brings the branches back
	Toolkit->SelectAllNodes();
	Toolkit->CutSelectedNodes();
	LogStep(TEXT("cut"));
	TestEqual(TEXT("Cut removed the branches"), GetBranchNodes(*Graph).Num(), 0);
	TestTrue(TEXT("Root survives a cut"), Graph->Nodes.Contains(Root) && Root->GetOutputPin()->LinkedTo.Num() == 0);
	Toolkit->PasteNodes();
	LogStep(TEXT("pasted after cut"));
	Branch = GetBranchNodes(*Graph);
	TestEqual(TEXT("Paste after cut restores both branches"), Branch.Num(), 10);
	int32 WaitTasksWithSubnodes = 0;
	int32 CompositeDecorators = 0;
	for (const UBehaviorTreeGraphNode* Node : Branch)
	{
		WaitTasksWithSubnodes += Node->NodeInstance && Node->NodeInstance->IsA<UBTTask_Wait>() && Node->SubNodes.Num() == 2 ? 1 : 0;
		CompositeDecorators += Node->Decorators.Num() == 1 && Node->Decorators[0]->IsA<UBehaviorTreeGraphNode_CompositeDecorator>() ? 1 : 0;
	}
	TestEqual(TEXT("Pasted wait tasks keep their subnodes"), WaitTasksWithSubnodes, 2);
	TestEqual(TEXT("Pasted sequences keep their composite decorators"), CompositeDecorators, 2);
	TestEqual(TEXT("Root stays unlinked after the paste"), Root->GetOutputPin()->LinkedTo.Num(), 0);

	// duplicate doubles the selection
	Toolkit->SelectAllNodes();
	Toolkit->DuplicateNodes();
	LogStep(TEXT("duplicated"));
	TestEqual(TEXT("Duplicate doubles the branches"), GetBranchNodes(*Graph).Num(), 20);

	// a decorator copied on its own lands on the single selected node, and nowhere with two nodes selected
	Branch = GetBranchNodes(*Graph);
	UBehaviorTreeGraphNode* Source = nullptr;
	TArray<UBehaviorTreeGraphNode*> Targets;
	for (UBehaviorTreeGraphNode* Node : Branch)
	{
		if (!Source && Node->Decorators.Num() == 1 && !Node->Decorators[0]->IsA<UBehaviorTreeGraphNode_CompositeDecorator>())
		{
			Source = Node;
		}
		else if (Node->NodeInstance && Node->NodeInstance->IsA<UBTTask_RunBehavior>() && Targets.Num() < 2)
		{
			Targets.Add(Node);
		}
	}
	if (!TestTrue(TEXT("Nodes to paste a lone decorator onto"), Source && Targets.Num() == 2))
	{
		return false;
	}
	CA_ASSUME(Source);
	const int32 FirstBefore = Targets[0]->SubNodes.Num();
	const int32 SecondBefore = Targets[1]->SubNodes.Num();
	GraphEditor->ClearSelectionSet();
	GraphEditor->SetNodeSelection(Source->Decorators[0], true);
	Toolkit->CopySelectedNodes();
	GraphEditor->ClearSelectionSet();
	GraphEditor->SetNodeSelection(Targets[0], true);
	Toolkit->PasteNodes();
	LogStep(TEXT("pasted lone decorator"));
	TestEqual(TEXT("A lone decorator pastes onto the selected node"), Targets[0]->Decorators.Num(), FirstBefore + 1);
	TestTrue(TEXT("The pasted decorator is a new cooldown with the setting"), Targets[0]->Decorators.Num() > 0
		&& Targets[0]->Decorators.Last()->NodeInstance != Source->Decorators[0]->NodeInstance
		&& FMath::IsNearlyEqual(CooldownOf(Targets[0]->Decorators.Last()->NodeInstance), 5.f));
	TestEqual(TEXT("No node was added by the subnode paste"), GetBranchNodes(*Graph).Num(), 20);
	GraphEditor->ClearSelectionSet();
	GraphEditor->SetNodeSelection(Targets[0], true);
	GraphEditor->SetNodeSelection(Targets[1], true);
	Toolkit->PasteNodes();
	LogStep(TEXT("pasted lone decorator, two selected"));
	TestEqual(TEXT("With two nodes selected the lone decorator attaches to neither (first)"), Targets[0]->SubNodes.Num(), FirstBefore + 1);
	TestEqual(TEXT("With two nodes selected the lone decorator attaches to neither (second)"), Targets[1]->SubNodes.Num(), SecondBefore);
	TestEqual(TEXT("And no node was added"), GetBranchNodes(*Graph).Num(), 20);
	return true;
}

#endif // WITH_AUTOMATION_TESTS
