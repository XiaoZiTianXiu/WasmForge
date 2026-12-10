// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIGraphTypes.h"
#include "EdGraph/EdGraphPin.h"
#include "Editor.h"
#include "Framework/Docking/TabManager.h"
#include "GraphEditor.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "EnvironmentQuery/EnvQuery.h"
#include "EnvironmentQuery/EnvQueryOption.h"
#include "EnvironmentQuery/EnvQueryTest.h"
#include "EnvironmentQuery/EnvQueryGenerator.h"
#include "EnvironmentQuery/Generators/EnvQueryGenerator_SimpleGrid.h"
#include "EnvironmentQuery/Tests/EnvQueryTest_Distance.h"
#include "EnvironmentQuery/Tests/EnvQueryTest_Dot.h"
#include "EnvironmentQueryEditor.h"
#include "EnvironmentQueryGraph.h"
#include "EnvironmentQueryGraphNode_Option.h"
#include "EnvironmentQueryGraphNode_Root.h"
#include "EnvironmentQueryGraphNode_Test.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/Package.h"
#include "Widgets/Docking/SDockTab.h"

#if WITH_AUTOMATION_TESTS

namespace UE::EnvironmentQueryEditor::Private
{
	int32 CountOptions(const UEnvironmentQueryGraph& Graph)
	{
		int32 Count = 0;
		for (const UEdGraphNode* Node : Graph.Nodes)
		{
			Count += Node && Node->IsA<UEnvironmentQueryGraphNode_Option>() ? 1 : 0;
		}
		return Count;
	}

	TArray<UEnvironmentQueryGraphNode_Option*> GetOptions(const UEnvironmentQueryGraph& Graph)
	{
		TArray<UEnvironmentQueryGraphNode_Option*> Options;
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			if (UEnvironmentQueryGraphNode_Option* Option = Cast<UEnvironmentQueryGraphNode_Option>(Node))
			{
				Options.Add(Option);
			}
		}
		return Options;
	}

	// Class, subnode count and the settings the test sets, in one line.
	FString Describe(const UAIGraphNode& Node)
	{
		FString Line = FString::Printf(TEXT("%s instance=%s subnodes=%d"), *Node.GetClass()->GetName()
			, *GetNameSafe(Node.NodeInstance ? Node.NodeInstance->GetClass() : nullptr), Node.SubNodes.Num());
		if (const UEnvQueryTest* Test = Cast<UEnvQueryTest>(Node.NodeInstance))
		{
			Line += FString::Printf(TEXT(" purpose=%d"), static_cast<int32>(Test->TestPurpose));
		}
		if (const UEnvQueryOption* Option = Cast<UEnvQueryOption>(Node.NodeInstance))
		{
			Line += FString::Printf(TEXT(" generator=%s tests=%d")
				, *GetNameSafe(Option->Generator ? Option->Generator->GetClass() : nullptr), Option->Tests.Num());
		}
		Line += FString::Printf(TEXT(" links_in=%d links_out=%d"), Node.GetInputPin() ? Node.GetInputPin()->LinkedTo.Num() : 0
			, Node.GetOutputPin() ? Node.GetOutputPin()->LinkedTo.Num() : 0);
		return Line;
	}
}

/**
 * Copy, paste, cut and duplicate through the EQS editor toolkit carry an option with its tests.
 * Test settings stay intact and tests land on new instances.
 * Needs the editor UI: without a graph tab the test warns and does not run.
 * Copy and paste go through the in-process clipboard (Platform.UseInProcessClipboard), so no OS clipboard is needed.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnvironmentQueryEditorCopyPasteTest, "System.AI.Editor.EnvironmentQuery.CopyPasteThroughToolkit"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEnvironmentQueryEditorCopyPasteTest::RunTest(const FString& Parameters)
{
	using namespace UE::EnvironmentQueryEditor::Private;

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

	UPackage* Package = CreatePackage(TEXT("/Temp/EnvironmentQueryEditorCopyPasteTest/Query"));
	Package->SetFlags(RF_Transient);
	UEnvQuery* Query = NewObject<UEnvQuery>(Package, TEXT("Query"), RF_Public | RF_Standalone | RF_Transactional);

	UAssetEditorSubsystem* AssetEditors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	AssetEditors->OpenEditorForAsset(Query);
	IAssetEditorInstance* Instance = AssetEditors->FindEditorForAsset(Query, /*bFocusIfOpen*/false);
	ON_SCOPE_EXIT
	{
		AssetEditors->CloseAllEditorsForAsset(Query);
		Query->ClearFlags(RF_Standalone);
	};
	FEnvironmentQueryEditor* Toolkit = static_cast<FEnvironmentQueryEditor*>(Instance);
	// a persisted layout may have the graph tab closed; invoking it first keeps the skip for a tab that cannot be created at all
	if (Toolkit && Toolkit->GetTabManager().IsValid())
	{
		Toolkit->GetTabManager()->TryInvokeTab(FTabId(TEXT("EnvironmentQueryEditor_UpdateGraph")));
	}
	const TSharedPtr<SDockTab> GraphTab = Toolkit && Toolkit->GetTabManager().IsValid()
		? Toolkit->GetTabManager()->FindExistingLiveTab(FTabId(TEXT("EnvironmentQueryEditor_UpdateGraph"))) : nullptr;
	if (!GraphTab.IsValid() || GraphTab->GetContent()->GetType() != TEXT("SGraphEditor"))
	{
		AddWarning(TEXT("No graph tab in this session; the toolkit copy/paste check needs the editor UI and did not run."));
		return true;
	}
	const TSharedRef<SGraphEditor> GraphEditor = StaticCastSharedRef<SGraphEditor>(GraphTab->GetContent());
	UEnvironmentQueryGraph* Graph = Cast<UEnvironmentQueryGraph>(Query->EdGraph);
	if (!TestNotNull(TEXT("The toolkit created the graph"), Graph))
	{
		return false;
	}
	UEnvironmentQueryGraphNode_Root* Root = nullptr;
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		Root = Cast<UEnvironmentQueryGraphNode_Root>(Node);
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

	// one option (generator) with two tests, built the way the editor's add actions do it
	UEnvironmentQueryGraphNode_Option* Option = NewObject<UEnvironmentQueryGraphNode_Option>(Graph, NAME_None, RF_Transactional);
	Option->ClassData = FGraphNodeClassData(UEnvQueryGenerator_SimpleGrid::StaticClass(), FString());
	Option->CreateNewGuid();
	Graph->AddNode(Option, /*bUserAction*/false, /*bSelectNewNode*/false);
	Option->PostPlacedNewNode();
	Option->AllocateDefaultPins();
	Option->NodePosX = Root->NodePosX;
	Option->NodePosY = Root->NodePosY + 100;
	Root->GetOutputPin()->MakeLinkTo(Option->GetInputPin());
	for (UClass* TestClass : { UEnvQueryTest_Distance::StaticClass(), UEnvQueryTest_Dot::StaticClass() })
	{
		UEnvironmentQueryGraphNode_Test* TestNode = NewObject<UEnvironmentQueryGraphNode_Test>(Graph, NAME_None, RF_Transactional);
		TestNode->ClassData = FGraphNodeClassData(TestClass, FString());
		Option->AddSubNode(TestNode, Graph);
	}
	Graph->UpdateAsset();
	if (!TestEqual(TEXT("Two tests on the option"), Option->SubNodes.Num(), 2))
	{
		return false;
	}
	UEnvQueryTest* SecondTest = Cast<UEnvQueryTest>(Option->SubNodes[1]->NodeInstance);
	if (!TestNotNull(TEXT("Second test instance"), SecondTest))
	{
		return false;
	}
	SecondTest->TestPurpose = EEnvTestPurpose::Score;
	Graph->UpdateAsset();
	TestEqual(TEXT("One option compiled"), Query->GetOptions().Num(), 1);

	auto LogStep = [this, Graph](const TCHAR* Step)
	{
		AddInfo(FString::Printf(TEXT("[%s] main nodes=%d"), Step, Graph->Nodes.Num()));
		for (const UEnvironmentQueryGraphNode_Option* Node : GetOptions(*Graph))
		{
			AddInfo(FString::Printf(TEXT("[%s] %s"), Step, *Describe(*Node)));
			for (const UAIGraphNode* SubNode : Node->SubNodes)
			{
				AddInfo(FString::Printf(TEXT("[%s]   sub %s"), Step, *Describe(*SubNode)));
			}
		}
	};
	LogStep(TEXT("built"));

	// copy + paste: a second option with the same tests, on new instances, settings carried
	FString Clipboard;
	Toolkit->SelectAllNodes();
	Toolkit->CopySelectedNodes();
	FPlatformApplicationMisc::ClipboardPaste(Clipboard);
	if (!TestTrue(TEXT("The copy put node text on the clipboard"), Clipboard.Contains(TEXT("Begin Object"))))
	{
		return false;
	}
	Toolkit->PasteNodes();
	LogStep(TEXT("pasted"));
	TArray<UEnvironmentQueryGraphNode_Option*> Options = GetOptions(*Graph);
	if (!TestEqual(TEXT("Paste added one option"), Options.Num(), 2))
	{
		return false;
	}
	UEnvironmentQueryGraphNode_Option* Copy = Options[0] == Option ? Options[1] : Options[0];
	const FGraphPanelSelectionSet& AfterPaste = GraphEditor->GetSelectedNodes();
	TestTrue(TEXT("The pasted option is selected and the original is not"), AfterPaste.Contains(Copy) && !AfterPaste.Contains(Option));
	TestTrue(TEXT("Root still linked only to the original"), Root->GetOutputPin()->LinkedTo.Num() == 1
		&& Root->GetOutputPin()->LinkedTo[0]->GetOwningNode() == Option);
	if (!TestEqual(TEXT("Copy carries both tests"), Copy->SubNodes.Num(), 2))
	{
		return false;
	}
	TestFalse(TEXT("Pasted subnodes are not in the selection"), AfterPaste.Contains(Copy->SubNodes[0]) || AfterPaste.Contains(Copy->SubNodes[1]));
	const UEnvQueryTest* CopiedSecond = Cast<UEnvQueryTest>(Copy->SubNodes[1]->NodeInstance);
	TestTrue(TEXT("Copied test is a new instance of the same class with the setting")
		, CopiedSecond && CopiedSecond != SecondTest && CopiedSecond->GetClass() == SecondTest->GetClass()
			&& CopiedSecond->TestPurpose == EEnvTestPurpose::Score);
	TestTrue(TEXT("Copied tests belong to the query"), CopiedSecond && CopiedSecond->GetOuter() == Query);
	TestTrue(TEXT("Copied subnodes point at the copy"), Copy->SubNodes[0]->ParentNode == Copy && Copy->SubNodes[1]->ParentNode == Copy);
	Graph->UpdateAsset();
	TestEqual(TEXT("Unlinked copy does not compile into the query"), Query->GetOptions().Num(), 1);

	// cut removes every option (the root is not duplicatable, so cut leaves it and paste drops it), paste brings them back
	Toolkit->SelectAllNodes();
	Toolkit->CutSelectedNodes();
	LogStep(TEXT("cut"));
	TestEqual(TEXT("Cut removed the options"), CountOptions(*Graph), 0);
	TestTrue(TEXT("Root survives a cut"), Graph->Nodes.Contains(Root));
	Toolkit->PasteNodes();
	LogStep(TEXT("pasted after cut"));
	TestEqual(TEXT("Paste after cut restores both options"), CountOptions(*Graph), 2);
	for (const UEnvironmentQueryGraphNode_Option* Pasted : GetOptions(*Graph))
	{
		TestEqual(TEXT("Pasted option keeps its tests"), Pasted->SubNodes.Num(), 2);
	}

	// duplicate doubles the selection
	Toolkit->SelectAllNodes();
	Toolkit->DuplicateNodes();
	LogStep(TEXT("duplicated"));
	TestEqual(TEXT("Duplicate doubles the options"), CountOptions(*Graph), 4);

	// a test copied on its own lands on the single selected option, and nowhere with two options selected
	Options = GetOptions(*Graph);
	if (!TestTrue(TEXT("Options to paste a lone test onto"), Options.Num() >= 3 && Options[0]->SubNodes.Num() > 0))
	{
		return false;
	}
	UEnvironmentQueryGraphNode_Option* Source = Options[0];
	UEnvironmentQueryGraphNode_Option* Target = Options[1];
	UEnvironmentQueryGraphNode_Option* Second = Options[2];
	const int32 TargetTestsBefore = Target->SubNodes.Num();
	const int32 SecondTestsBefore = Second->SubNodes.Num();
	GraphEditor->ClearSelectionSet();
	GraphEditor->SetNodeSelection(Source->SubNodes[0], true);
	Toolkit->CopySelectedNodes();
	GraphEditor->ClearSelectionSet();
	GraphEditor->SetNodeSelection(Target, true);
	Toolkit->PasteNodes();
	LogStep(TEXT("pasted lone test"));
	TestEqual(TEXT("A lone test pastes onto the selected option"), Target->SubNodes.Num(), TargetTestsBefore + 1);
	TestEqual(TEXT("No option was added by the subnode paste"), CountOptions(*Graph), 4);
	GraphEditor->ClearSelectionSet();
	GraphEditor->SetNodeSelection(Target, true);
	GraphEditor->SetNodeSelection(Second, true);
	Toolkit->PasteNodes();
	LogStep(TEXT("pasted lone test, two selected"));
	TestEqual(TEXT("With two options selected the lone test attaches to neither (first)"), Target->SubNodes.Num(), TargetTestsBefore + 1);
	TestEqual(TEXT("With two options selected the lone test attaches to neither (second)"), Second->SubNodes.Num(), SecondTestsBefore);
	TestEqual(TEXT("And no option was added"), CountOptions(*Graph), 4);
	return true;
}

#endif // WITH_AUTOMATION_TESTS
