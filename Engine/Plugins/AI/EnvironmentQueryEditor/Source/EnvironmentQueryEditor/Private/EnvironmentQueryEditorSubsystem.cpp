// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EnvironmentQueryEditorSubsystem.h"

#include "EdGraphUtilities.h"
#include "EnvironmentQuery/EnvQuery.h"
#include "EnvironmentQueryGraph.h"
#include "EnvironmentQueryGraphNode_Option.h"
#include "EnvironmentQueryGraphNode_Root.h"
#include "EnvironmentQueryGraphNode_Test.h"
#include "Kismet/KismetSystemLibrary.h"
#include "ScopedTransaction.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EnvironmentQueryEditorSubsystem)

#define LOCTEXT_NAMESPACE "EnvironmentQueryEditorSubsystem"

namespace UE::EnvironmentQueryEditor::Private
{
	/** Matches the spacing the Environment Query toolset places options with. */
	constexpr int32 OptionSpacingX = 400;

	void RaiseScriptError(const FString& Message)
	{
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(Message);
		}
		else
		{
			FFrame::KismetExecutionMessage(*Message, ELogVerbosity::Error);
		}
	}

	UEdGraphPin* FindPin(UEdGraphNode& Node, EEdGraphPinDirection Direction)
	{
		for (UEdGraphPin* Pin : Node.Pins)
		{
			if (Pin && Pin->Direction == Direction)
			{
				return Pin;
			}
		}
		return nullptr;
	}

	UEnvironmentQueryGraphNode_Root* FindRoot(UEnvironmentQueryGraph& Graph)
	{
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			if (UEnvironmentQueryGraphNode_Root* Root = Cast<UEnvironmentQueryGraphNode_Root>(Node))
			{
				return Root;
			}
		}
		return nullptr;
	}

	/** The query's options in the order the query runs them (the EQS graph orders them by X position). */
	TArray<UEdGraphNode*> GetOrderedOptions(UEnvironmentQueryGraphNode_Root& Root)
	{
		TArray<UEdGraphNode*> Options;
		if (UEdGraphPin* RootOutput = FindPin(Root, EGPD_Output))
		{
			for (UEdGraphPin* LinkedPin : RootOutput->LinkedTo)
			{
				if (LinkedPin && Cast<UEnvironmentQueryGraphNode_Option>(LinkedPin->GetOwningNode()))
				{
					Options.Add(LinkedPin->GetOwningNode());
				}
			}
		}
		Options.Sort([](const UEdGraphNode& A, const UEdGraphNode& B) { return A.NodePosX < B.NodePosX; });
		return Options;
	}

	/**
	 * Exports the nodes as the EQS editor's Copy does and imports them into the graph as its Paste does, giving them new GUIDs
	 * and re-attaching sub-nodes (tests) to their pasted parent. Returns the pasted nodes.
	 */
	TSet<UEdGraphNode*> CopyNodesIntoGraph(const TArray<UAIGraphNode*>& NodesToCopy, UEnvironmentQueryGraph& TargetGraph)
	{
		TSet<UObject*> ExportSet;
		int32 CopySubNodeIndex = 0;
		for (UAIGraphNode* Node : NodesToCopy)
		{
			Node->PrepareForCopying();
			if (!Node->IsSubNode())
			{
				Node->CopySubNodeIndex = CopySubNodeIndex;
				for (UAIGraphNode* SubNode : Node->SubNodes)
				{
					if (SubNode)
					{
						SubNode->CopySubNodeIndex = CopySubNodeIndex;
					}
				}
				++CopySubNodeIndex;
			}
			ExportSet.Add(Node);
		}

		FString ExportedText;
		FEdGraphUtilities::ExportNodesToText(ExportSet, ExportedText);
		for (UAIGraphNode* Node : NodesToCopy)
		{
			Node->PostCopyNode();
		}

		TSet<UEdGraphNode*> PastedNodes;
		FEdGraphUtilities::ImportNodesFromText(&TargetGraph, ExportedText, PastedNodes);

		TMap<int32, UAIGraphNode*> PastedParents;
		for (UEdGraphNode* PastedNode : PastedNodes)
		{
			UAIGraphNode* PastedAINode = Cast<UAIGraphNode>(PastedNode);
			if (PastedAINode && !PastedAINode->IsSubNode())
			{
				PastedAINode->CreateNewGuid();
				PastedAINode->RemoveAllSubNodes();
				PastedParents.Add(PastedAINode->CopySubNodeIndex, PastedAINode);
			}
		}
		for (UEdGraphNode* PastedNode : PastedNodes)
		{
			UAIGraphNode* PastedAINode = Cast<UAIGraphNode>(PastedNode);
			if (PastedAINode && PastedAINode->IsSubNode())
			{
				PastedAINode->NodePosX = 0;
				PastedAINode->NodePosY = 0;
				// Sub-nodes are referenced from their parent, not listed in the graph.
				PastedAINode->DestroyNode();
				PastedAINode->ParentNode = PastedParents.FindRef(PastedAINode->CopySubNodeIndex);
				if (PastedAINode->ParentNode)
				{
					PastedAINode->ParentNode->AddSubNode(PastedAINode, &TargetGraph);
				}
			}
		}
		return PastedNodes;
	}

	void FinishGraphEdit(UEnvironmentQueryGraph& Graph)
	{
		Graph.UpdateClassData();
		// Unlocking rebuilds the query from the graph.
		Graph.UnlockUpdates();
		Graph.CalculateAllWeights();
		Graph.NotifyGraphChanged();
		if (UObject* Query = Graph.GetOuter())
		{
			Query->PostEditChange();
			Query->MarkPackageDirty();
		}
	}
}

TArray<FAIDynamicParam> UEnvironmentQueryEditorSubsystem::GetQueryParameters(UEnvQuery* Query) const
{
	TArray<FAIDynamicParam> Parameters;
	if (Query == nullptr)
	{
		UE::EnvironmentQueryEditor::Private::RaiseScriptError(TEXT("GetQueryParameters needs an Environment Query asset, not None"));
		return Parameters;
	}
	if (Query->GetOptions().Contains(nullptr))
	{
		UE::EnvironmentQueryEditor::Private::RaiseScriptError(FString::Printf(TEXT("%s has an empty option; open it in the EQS editor to repair it"), *Query->GetName()));
		return Parameters;
	}
	Query->CollectQueryParams(*Query, Parameters);
	for (FAIDynamicParam& Parameter : Parameters)
	{
		// CollectQueryParams stores an Int default's bits in the float and a Bool default as +1/-1; return them as values.
		if (Parameter.ParamType == EAIParamType::Int)
		{
			int32 IntValue = 0;
			FMemory::Memcpy(&IntValue, &Parameter.Value, sizeof(IntValue));
			Parameter.Value = static_cast<float>(IntValue);
		}
		else if (Parameter.ParamType == EAIParamType::Bool)
		{
			Parameter.Value = Parameter.Value > 0.0f ? 1.0f : 0.0f;
		}
	}
	return Parameters;
}

UEnvironmentQueryGraphNode* UEnvironmentQueryEditorSubsystem::DuplicateOption(UEnvironmentQueryGraphNode* Option, int32 Index)
{
	using namespace UE::EnvironmentQueryEditor::Private;

	UEnvironmentQueryGraph* Graph = Option ? Cast<UEnvironmentQueryGraph>(Option->GetGraph()) : nullptr;
	UEnvironmentQueryGraphNode_Root* Root = Graph ? FindRoot(*Graph) : nullptr;
	if (Option == nullptr || !Cast<UEnvironmentQueryGraphNode_Option>(Option) || Root == nullptr || Option->NodeInstance == nullptr)
	{
		RaiseScriptError(FString::Printf(TEXT("DuplicateOption needs an option graph node of an Environment Query (see EnvironmentQueryToolset.GetOptionGraphNodes); got %s"),
			*GetNameSafe(Option)));
		return nullptr;
	}
	if (Option->SubNodes.Contains(nullptr))
	{
		RaiseScriptError(FString::Printf(TEXT("DuplicateOption: %s has an empty test entry; open its query in the EQS editor to repair it"), *Option->GetName()));
		return nullptr;
	}
	const int32 NumOptions = GetOrderedOptions(*Root).Num();
	if (Index < -1 || Index > NumOptions)
	{
		RaiseScriptError(FString::Printf(TEXT("DuplicateOption: Index %d is outside 0..%d (or -1 to append)"), Index, NumOptions));
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("DuplicateOption", "Duplicate EQS Option"));
	Graph->Modify();
	Graph->GetOuter()->Modify();
	Root->Modify();
	Graph->LockUpdates();

	TArray<UAIGraphNode*> NodesToCopy = { Option };
	for (UAIGraphNode* Test : Option->SubNodes)
	{
		if (Test)
		{
			NodesToCopy.Add(Test);
		}
	}
	const TSet<UEdGraphNode*> PastedNodes = CopyNodesIntoGraph(NodesToCopy, *Graph);

	UEnvironmentQueryGraphNode* NewOption = nullptr;
	for (UEdGraphNode* PastedNode : PastedNodes)
	{
		if (UEnvironmentQueryGraphNode_Option* PastedOption = Cast<UEnvironmentQueryGraphNode_Option>(PastedNode))
		{
			NewOption = PastedOption;
		}
	}
	if (NewOption == nullptr)
	{
		Graph->UnlockUpdates();
		Transaction.Cancel();
		RaiseScriptError(FString::Printf(TEXT("DuplicateOption could not copy %s"), *Option->GetName()));
		return nullptr;
	}

	// The query runs options in X order: place the copy, making room when neighbours are too close for a distinct position.
	TArray<UEdGraphNode*> Siblings = GetOrderedOptions(*Root);
	Siblings.Remove(NewOption);
	const int32 NumSiblings = Siblings.Num();
	if (Index == -1 || Index >= NumSiblings)
	{
		NewOption->NodePosX = NumSiblings > 0 ? Siblings.Last()->NodePosX + OptionSpacingX : Root->NodePosX;
	}
	else if (Index == 0)
	{
		NewOption->NodePosX = Siblings[0]->NodePosX - OptionSpacingX;
	}
	else
	{
		if (Siblings[Index]->NodePosX - Siblings[Index - 1]->NodePosX < 2)
		{
			for (int32 SiblingIndex = Index; SiblingIndex < NumSiblings; ++SiblingIndex)
			{
				Siblings[SiblingIndex]->Modify();
				Siblings[SiblingIndex]->NodePosX += OptionSpacingX;
			}
		}
		NewOption->NodePosX = Siblings[Index - 1]->NodePosX + (Siblings[Index]->NodePosX - Siblings[Index - 1]->NodePosX) / 2;
	}
	NewOption->NodePosY = Option->NodePosY;

	UEdGraphPin* RootOutput = FindPin(*Root, EGPD_Output);
	UEdGraphPin* OptionInput = FindPin(*NewOption, EGPD_Input);
	if (RootOutput && OptionInput)
	{
		RootOutput->MakeLinkTo(OptionInput);
	}

	FinishGraphEdit(*Graph);
	return NewOption;
}

UEnvironmentQueryGraphNode* UEnvironmentQueryEditorSubsystem::CopyTest(UEnvironmentQueryGraphNode* Test, UEnvironmentQueryGraphNode* TargetOption, int32 Index)
{
	using namespace UE::EnvironmentQueryEditor::Private;

	if (Test == nullptr || !Cast<UEnvironmentQueryGraphNode_Test>(Test) || Test->NodeInstance == nullptr || !Cast<UEnvironmentQueryGraph>(Test->GetGraph()))
	{
		RaiseScriptError(FString::Printf(TEXT("CopyTest needs a test graph node of an option (see EnvironmentQueryToolset.GetTestGraphNodes); got %s"),
			*GetNameSafe(Test)));
		return nullptr;
	}
	UEnvironmentQueryGraph* TargetGraph = TargetOption ? Cast<UEnvironmentQueryGraph>(TargetOption->GetGraph()) : nullptr;
	if (TargetOption == nullptr || !Cast<UEnvironmentQueryGraphNode_Option>(TargetOption) || TargetGraph == nullptr || TargetOption->NodeInstance == nullptr)
	{
		RaiseScriptError(FString::Printf(TEXT("CopyTest needs an option graph node to copy the test into; got %s"), *GetNameSafe(TargetOption)));
		return nullptr;
	}
	if (Index < -1 || Index > TargetOption->SubNodes.Num())
	{
		RaiseScriptError(FString::Printf(TEXT("CopyTest: Index %d is outside 0..%d (or -1 to append)"), Index, TargetOption->SubNodes.Num()));
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("CopyTest", "Copy EQS Test"));
	TargetGraph->Modify();
	TargetGraph->GetOuter()->Modify();
	TargetOption->Modify();
	// The rebuild below rewrites the option's runtime test list and its tests' order; record them so undo restores them too.
	TargetOption->NodeInstance->Modify();
	for (UAIGraphNode* ExistingTest : TargetOption->SubNodes)
	{
		if (ExistingTest && ExistingTest->NodeInstance)
		{
			ExistingTest->NodeInstance->Modify();
		}
	}
	TargetGraph->LockUpdates();

	// Copied without its option, the pasted test comes back detached; it is attached to the target option below.
	const TSet<UEdGraphNode*> PastedNodes = CopyNodesIntoGraph({ Test }, *TargetGraph);

	UEnvironmentQueryGraphNode_Test* NewTest = nullptr;
	for (UEdGraphNode* PastedNode : PastedNodes)
	{
		NewTest = NewTest ? NewTest : Cast<UEnvironmentQueryGraphNode_Test>(PastedNode);
	}
	if (NewTest == nullptr)
	{
		TargetGraph->UnlockUpdates();
		Transaction.Cancel();
		RaiseScriptError(FString::Printf(TEXT("CopyTest could not copy %s"), *Test->GetName()));
		return nullptr;
	}

	if (TargetGraph->Nodes.Contains(NewTest))
	{
		NewTest->DestroyNode();
	}
	NewTest->ParentNode = TargetOption;
	TargetOption->AddSubNode(NewTest, TargetGraph);
	TargetOption->SubNodes.Remove(NewTest);
	const int32 NumTests = TargetOption->SubNodes.Num();
	TargetOption->SubNodes.Insert(NewTest, Index == -1 ? NumTests : FMath::Min(Index, NumTests));

	FinishGraphEdit(*TargetGraph);
	return NewTest;
}

#undef LOCTEXT_NAMESPACE
