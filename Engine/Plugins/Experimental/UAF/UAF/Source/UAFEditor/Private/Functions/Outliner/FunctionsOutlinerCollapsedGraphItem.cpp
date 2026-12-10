// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FunctionsOutlinerCollapsedGraphItem.h"

#include "AnimNextRigVMAssetEditorData.h"
#include "EdGraph/EdGraphSchema.h"
#include "IAnimNextRigVMExportInterface.h"
#include "ScopedTransaction.h"
#include "RigVMModel/Nodes/RigVMCollapseNode.h"

#define LOCTEXT_NAMESPACE "FFunctionsOutlinerCollapsedGraphItem"

namespace UE::UAF::Editor
{

const FSceneOutlinerTreeItemType FFunctionsOutlinerCollapsedGraphItem::Type(&FOutlinerAccessSpecifierItem::Type);

FFunctionsOutlinerCollapsedGraphItem::FFunctionsOutlinerCollapsedGraphItem(const FItemData& ItemData)
	: FOutlinerAccessSpecifierItem(FFunctionsOutlinerCollapsedGraphItem::Type, {ItemData.Asset, ItemData.SortValue}),
	WeakCollapseNode(ItemData.CollapseNode), WeakOwningNode(ItemData.OwningNode)
{
}

bool FFunctionsOutlinerCollapsedGraphItem::IsValid() const
{
	return WeakCollapseNode.IsValid();
}

FSceneOutlinerTreeItemID FFunctionsOutlinerCollapsedGraphItem::GetID() const
{
	if (URigVMCollapseNode* Node = WeakCollapseNode.Get())
	{
		return GetTypeHash(Node);
	}

	return GetTypeHash(WeakCollapseNode);
}

FString FFunctionsOutlinerCollapsedGraphItem::GetDisplayString() const
{
	if (URigVMCollapseNode* Node = WeakCollapseNode.Get())
	{
		return Node->GetName();
	}

	return FString();
}

FString FFunctionsOutlinerCollapsedGraphItem::GetPackageName() const
{
	if (URigVMCollapseNode* Node = WeakCollapseNode.Get())
	{
		return Node->GetOutermost()->GetName();
	}

	return ISceneOutlinerTreeItem::GetPackageName();
}

bool FFunctionsOutlinerCollapsedGraphItem::IsReadOnly() const
{
	return false;
}
EUAFVariableScope FFunctionsOutlinerCollapsedGraphItem::GetExportScope() const
{
	if (URigVMLibraryNode* OwningNode = WeakOwningNode.Get())
	{
		if (UUAFRigVMAssetEditorData* EditorData = OwningNode->GetTypedOuter<UUAFRigVMAssetEditorData>())
		{
			if(EditorData->GetLocalFunctionLibrary()->IsFunctionPublic(OwningNode->GetFName()))
			{
				return EUAFVariableScope::Internal;
			}

			return EUAFVariableScope::Local;
		}
	}

	return EUAFVariableScope::Local;
}

bool FFunctionsOutlinerCollapsedGraphItem::CanSetExportScope() const
{
	return false;
}

FStringView FFunctionsOutlinerCollapsedGraphItem::GetCategoryPath() const
{
	return FStringView();
}

void FFunctionsOutlinerCollapsedGraphItem::GetItemIconAndColor(const FSlateBrush*& OutBrush, FSlateColor& OutColor) const
{
	OutBrush = FAppStyle::GetBrush(TEXT("GraphEditor.SubGraph_16x"));
}

void FFunctionsOutlinerCollapsedGraphItem::Rename(const FText& InNewName) const
{
	if (URigVMCollapseNode* CollapseNode = WeakCollapseNode.Get())
	{
		if (const URigVMGraph* ContainedGraph = CollapseNode->GetContainedGraph())
		{
			if (IRigVMClientHost* RigVMHost = CollapseNode->GetImplementingOuter<IRigVMClientHost>())
			{
				if (URigVMEdGraph* ContainedEdGraph = Cast<URigVMEdGraph>(RigVMHost->GetEditorObjectForRigVMGraph(ContainedGraph)))
				{
					if (const UEdGraphSchema* GraphSchema = ContainedEdGraph->GetSchema())
					{
						FGraphDisplayInfo DisplayInfo;
						GraphSchema->GetGraphDisplayInformation(*ContainedEdGraph, DisplayInfo);

						// Check if the name is unchanged
						if (InNewName.EqualTo(DisplayInfo.PlainName))
						{
							return;
						}

						FScopedTransaction Transaction(LOCTEXT("RenameCollapsedGraphInOutliner", "Rename Collapsed Graph"));
						FRigVMControllerCompileBracketScope CompileScope(ContainedEdGraph->GetController());
						GraphSchema->TryRenameGraph(ContainedEdGraph, *InNewName.ToString());
					}
				}
			}
		}
	}
}

bool FFunctionsOutlinerCollapsedGraphItem::ValidateName(const FText& InNewName, FText& OutErrorMessage) const
{
	if (InNewName.IsEmpty())
	{
		OutErrorMessage = LOCTEXT("NameEmpty", "Collapsed Graph name cannot be empty");
		return false;
	}

	return true;
}
}

#undef LOCTEXT_NAMESPACE // "FFunctionsOutlinerCollapsedGraphItem"
