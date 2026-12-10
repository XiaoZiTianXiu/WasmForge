// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataLinkGraphAssetEditor.h"
#include "DataLinkEdGraph.h"
#include "DataLinkGraph.h"
#include "DataLinkGraphAssetToolkit.h"

void UDataLinkGraphAssetEditor::Initialize(UDataLinkGraph* InDataLinkGraph)
{
	DataLinkGraph = InDataLinkGraph;

	if (UDataLinkEdGraph* Graph = GetDataLinkEdGraph())
	{
		Graph->InitializeNodes();
	}

	Super::Initialize();
}

TSharedPtr<FDataLinkGraphAssetToolkit> UDataLinkGraphAssetEditor::GetToolkit() const
{
	if (ToolkitInstance)
	{
		return StaticCastSharedRef<FDataLinkGraphAssetToolkit>(ToolkitInstance->AsShared());
	}
	return nullptr;
}

TSharedPtr<FUICommandList> UDataLinkGraphAssetEditor::GetToolkitCommands() const
{
	if (ToolkitInstance)
	{
		return ToolkitInstance->GetToolkitCommands();
	}
	return nullptr;
}

UDataLinkGraph* UDataLinkGraphAssetEditor::GetDataLinkGraph() const
{
	return DataLinkGraph;
}

UDataLinkEdGraph* UDataLinkGraphAssetEditor::GetDataLinkEdGraph() const
{
	if (DataLinkGraph)
	{
		return Cast<UDataLinkEdGraph>(DataLinkGraph->GetEdGraph());
	}
	return nullptr;
}

void UDataLinkGraphAssetEditor::GetObjectsToEdit(TArray<UObject*>& InObjectsToEdit)
{
	Super::GetObjectsToEdit(InObjectsToEdit);
	InObjectsToEdit.Add(GetDataLinkGraph());
}

TSharedPtr<FBaseAssetToolkit> UDataLinkGraphAssetEditor::CreateToolkit()
{
	return MakeShared<FDataLinkGraphAssetToolkit>(this);
}
