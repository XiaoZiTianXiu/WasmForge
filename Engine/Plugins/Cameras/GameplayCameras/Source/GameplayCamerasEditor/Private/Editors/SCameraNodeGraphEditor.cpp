// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Editors/SCameraNodeGraphEditor.h"

#include "Compat/EditorCompat.h"
#include "Editors/CameraNodeGraphDragDropOp.h"
#include "SGraphPanel.h"

FReply SCameraNodeGraphEditor::OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	TSharedPtr<FCameraNodeGraphInterfaceParameterDragDropOp> InterfaceParameterOp = 
		DragDropEvent.GetOperationAs<FCameraNodeGraphInterfaceParameterDragDropOp>();
	if (InterfaceParameterOp)
	{
		return InterfaceParameterOp->ExecuteDragOver(GraphEditor);
	}

	return SObjectTreeGraphEditor::OnDragOver(MyGeometry, DragDropEvent);
}

FReply SCameraNodeGraphEditor::OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	TSharedPtr<FCameraNodeGraphInterfaceParameterDragDropOp> InterfaceParameterOp = 
		DragDropEvent.GetOperationAs<FCameraNodeGraphInterfaceParameterDragDropOp>();
	if (InterfaceParameterOp)
	{
		SGraphPanel* GraphPanel = GraphEditor->GetGraphPanel();
		FSlateCompatVector2f NewLocation = GraphPanel->PanelCoordToGraphCoord(MyGeometry.AbsoluteToLocal(DragDropEvent.GetScreenSpacePosition()));

		return InterfaceParameterOp->ExecuteDrop(GraphEditor, NewLocation);
	}

	return SObjectTreeGraphEditor::OnDrop(MyGeometry, DragDropEvent);
}

