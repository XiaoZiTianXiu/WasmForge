// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigStickySelectionFilterExtension.h"

#include "EditMode/ControlRigEditMode.h"
#include "EditorModeManager.h"
#include "Sequencer/ControlRigParameterTrackEditor.h"
#include "Sequencer/ControlRigSelectionUtils.h"
#include "Toolkits/IToolkitHost.h"

namespace UE::ControlRig::StickSelectionDetail
{
FEditorModeTools* GetEditorModeTools(const ISequencer& InSequencer)
{
	if (const TSharedPtr<IToolkitHost> ToolkitHost = InSequencer.GetToolkitHost())
	{
		return &ToolkitHost->GetEditorModeManager();
	}
	
	return nullptr;
}

static FControlRigEditMode* GetEditMode(const ISequencer& InSequencer)
{
	FEditorModeTools* EditorModeTools = GetEditorModeTools(InSequencer);
	const bool bActiveEditMode = EditorModeTools && EditorModeTools->IsModeActive(FControlRigEditMode::ModeName);
	return bActiveEditMode ? static_cast<FControlRigEditMode*>(EditorModeTools->GetActiveMode(FControlRigEditMode::ModeName)) : nullptr;
}
}

bool UControlRigStickySelectionFilterExtension::IsPerformingSelectionThatShouldClearStickySelection(const ISequencer& InSequencer)
{
	const FControlRigParameterTrackEditor* Editor = FControlRigParameterTrackEditor::CurrentEditor;
	const bool bEditorIsDoingSelection = Editor && Editor->IsDoingSelection();
	
	FControlRigEditMode* EditMode = UE::ControlRig::StickSelectionDetail::GetEditMode(InSequencer);
	const bool bIsAnimDetailsDoingSelection = EditMode && UE::ControlRig::IsAnimDetailsChangingSelection(*EditMode);

	// Covers systems that batch their selection changes, whose broadcast arrives after bIsDoingSelection has been reset.
	const bool bIsBatchedSystemDoingSelection = UE::ControlRig::IsChangingControlSelection();

	const bool bIsControlRigChangingSelection = bEditorIsDoingSelection || bIsAnimDetailsDoingSelection || bIsBatchedSystemDoingSelection;
	return bIsControlRigChangingSelection;
}
