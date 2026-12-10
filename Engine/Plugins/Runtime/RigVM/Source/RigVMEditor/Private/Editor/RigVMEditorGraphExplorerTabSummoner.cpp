// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Editor/RigVMEditorGraphExplorerTabSummoner.h"
#include "Widgets/SRigVMEditorGraphExplorer.h"
#include "Editor/RigVMNewEditor.h"

#define LOCTEXT_NAMESPACE "RigVMEditorGraphExplorerTabSummoner"

FRigVMEditorGraphExplorerTabSummoner::FRigVMEditorGraphExplorerTabSummoner(const TSharedRef<IRigVMEditor>& InRigVMEditor)
	: FWorkflowTabFactory(TabID(), InRigVMEditor.Get().GetHostingApp())
	, RigVMEditor(InRigVMEditor)
{
	TabLabel = LOCTEXT("RigVMEditorGraphExplorerTabLabel", "Graph Explorer");
	TabIcon = FSlateIcon(TEXT("RigVMEditorStyle"), "EditorGraphExplorer.TabIcon");

	bIsSingleton = true;

	ViewMenuDescription = LOCTEXT("RigVMEditorGraphExplorer_ViewMenu_Desc", "Graph Explorer");
	ViewMenuTooltip = LOCTEXT("RigVMEditorGraphExplorer_ViewMenu_ToolTip", "Show the RigVM Editor Graph Explorer tab");
}

TSharedRef<SWidget> FRigVMEditorGraphExplorerTabSummoner::CreateTabBody(const FWorkflowTabSpawnInfo& Info) const
{
	if (TSharedPtr<IRigVMEditor> Editor = RigVMEditor.Pin())
	{
		TSharedRef<SRigVMEditorGraphExplorer> Explorer = SNew(SRigVMEditorGraphExplorer, Editor);
		Editor->SetGraphExplorerWidget(Explorer);
		return Explorer;
	}
	return SNullWidget::NullWidget;
}

#undef LOCTEXT_NAMESPACE 
