// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SConstrainToolsRoot.h"

#include "ControlRigEditorStyle.h"
#include "EditMode/ControlRigEditMode.h"
#include "EditMode/SControlRigSnapper.h"
#include "EditMode/Settings/ConstraintsTabRestoreState.h"
#include "Editor/Constraints/ConstraintsApp.h"
#include "Framework/Commands/UICommandList.h"
#include "Misc/RigEditModeUtils.h"
#include "Misc/Tab/SInlineTabPanel.h"
#include "SpacePicker/Views/SRigLevelEditorSpacePicker.h"

#define LOCTEXT_NAMESPACE "SConstrainToolsRoot"

namespace UE::ControlRigEditor
{
void SConstrainToolsRoot::Construct(
	const FArguments& InArgs,
	FControlRigEditMode& InOwningEditMode,
	const TSharedRef<FRigSelectionViewModel>& InSelectionViewModel,
	FConstraintsApp& InApp
	)
{
	static_assert(
		static_cast<int32>(EControlRigConstrainTab::Spaces) == 0
		&& static_cast<int32>(EControlRigConstrainTab::Constraints) == 1
		&& static_cast<int32>(EControlRigConstrainTab::Snapper) == 2,
		"Open tab relies on this order. Update the code accordingly."
		);

	OnTabSelectedDelegate = InArgs._OnTabSelected;
	CommandList = InArgs._CommandList;

	ChildSlot
	[
		SAssignNew(InlineTabs, SInlineTabPanel)
		.Tabs({
			FInlineTabArgs()
				.SetLabel(LOCTEXT("Spaces", "Spaces"))
				.SetContent(CreateSpacesContent(InOwningEditMode, InSelectionViewModel))
				.SetOnTabSelected(FSimpleDelegate::CreateSP(this, &SConstrainToolsRoot::BroadcastOnTabSelected, EControlRigConstrainTab::Spaces))
				.SetIcon(FSlateIcon(FControlRigEditorStyle::Get().GetStyleSetName(), "ControlRig.Constrain.Spaces")),

			FInlineTabArgs()
				.SetLabel(LOCTEXT("Constraints", "Constraints"))
				.SetContent(InApp.GetViews().ConstraintsEditionWidget)
				.SetOnTabSelected(FSimpleDelegate::CreateSP(this, &SConstrainToolsRoot::BroadcastOnTabSelected, EControlRigConstrainTab::Constraints))
				.SetIcon(FSlateIcon(FControlRigEditorStyle::Get().GetStyleSetName(), "ControlRig.Constrain.Constraints")),
			
			FInlineTabArgs()
				.SetLabel(LOCTEXT("Snapper", "Snapper"))
				.SetContent(CreateSnapperContent())
				.SetOnTabSelected(FSimpleDelegate::CreateSP(this, &SConstrainToolsRoot::BroadcastOnTabSelected, EControlRigConstrainTab::Snapper))
				.SetIcon(FSlateIcon(FControlRigEditorStyle::Get().GetStyleSetName(), "ControlRig.Constrain.Snapper")),
		})
	];
}

void SConstrainToolsRoot::OpenTab(EControlRigConstrainTab InTab) const
{
	// The enumeration is declared in display order.
	InlineTabs->SwitchToTab(static_cast<int32>(InTab));
}

FReply SConstrainToolsRoot::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (CommandList && CommandList->ProcessCommandBindings(InKeyEvent))
	{
		return FReply::Handled();
	}

	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

TSharedRef<SWidget> SConstrainToolsRoot::CreateSpacesContent(FControlRigEditMode& InOwningEditMode, const TSharedRef<FRigSelectionViewModel>& InSelectionViewModel)
{
	using namespace UE::ControlRigEditor;
	const FInitialSpacePickerSelection InitialSelection = DetermineInitialSpacePickerSelection(InOwningEditMode);

	return SNew(SRigLevelEditorSpacePicker, InOwningEditMode, InSelectionViewModel)
		.InitialSelection(InitialSelection.WeakHierarchyToControlsMap);
}

TSharedRef<SWidget> SConstrainToolsRoot::CreateSnapperContent()
{
	return SNew(SControlRigSnapper);
}
}

#undef LOCTEXT_NAMESPACE