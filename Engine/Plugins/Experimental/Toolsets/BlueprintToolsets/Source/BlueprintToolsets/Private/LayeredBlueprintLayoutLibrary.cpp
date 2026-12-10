// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LayeredBlueprintLayoutLibrary.h"

#include "Containers/Set.h"
#include "EdGraph/EdGraph.h"
#include "Internationalization/Internationalization.h"
#include "LayeredBlueprintLayout.h"
#include "LayeredBlueprintLayoutOps.h"
#include "Math/IntPoint.h"
#include "Misc/Optional.h"
#include "ScopedTransaction.h"

#define LOCTEXT_NAMESPACE "EditorToolsetBlueprintLayout"

FString UEditorToolsetBlueprintLayoutLibrary::ArrangeGraphLayered(UEdGraph* Graph,
	const TArray<UEdGraphNode*>& EntryNodesInBandOrder,
	const TArray<FString>& PinnedNodePaths,
	UEdGraphNode* RestrictToIslandOf)
{
	if (!Graph)
	{
		return TEXT("No graph to lay out.");
	}

	for (int32 Index = 0; Index < EntryNodesInBandOrder.Num(); ++Index)
	{
		if (!EntryNodesInBandOrder[Index])
		{
			return FString::Printf(TEXT("EntryNodesInBandOrder[%d] is null."), Index);
		}
	}

	FScopedTransaction Transaction(LOCTEXT("ArrangeGraphLayered", "Arrange Nodes"));
	Graph->Modify();

	FEditorToolsetLayoutKismetOps Ops;
	FString OutError;
	const bool bLaidOut = UE::EditorToolset::BlueprintLayout::LayoutGraph(Ops, Graph,
		EntryNodesInBandOrder, TSet<FString>(PinnedNodePaths), RestrictToIslandOf,
		TOptional<FIntPoint>(), OutError);
	if (!bLaidOut)
	{
		Transaction.Cancel();
		return OutError;
	}
	Graph->NotifyGraphChanged();
	return FString();
}

#undef LOCTEXT_NAMESPACE
