// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class FControlRigEditMode;
class FUICommandList;
enum class EControlRigConstrainTab : uint8;

namespace UE::ControlRigEditor
{
class FConstraintsApp;
class FRigSelectionViewModel;
class SInlineTabPanel;

DECLARE_DELEGATE_OneParam(FOnTabSelected, EControlRigConstrainTab);

/**
 * Coordinator widget that contains
 * - SControlRigSnapper
 * - SRigSpacePickerWidget
 * - SConstraintsEdition
 * and ranges them under a tab-like structure.
 */
class SConstrainToolsRoot : public SCompoundWidget
{
public:
	
	SLATE_BEGIN_ARGS(SConstrainToolsRoot){}
		/** Invoked when one of the named tabs is selected. */
		SLATE_EVENT(FOnTabSelected, OnTabSelected)
		/** The root command list this widget processes; the constraints command binder is linked into it. */
		SLATE_ARGUMENT(TSharedPtr<FUICommandList>, CommandList)
	SLATE_END_ARGS()

	void Construct(
		const FArguments& InArgs,
		FControlRigEditMode& InOwningEditMode,
		const TSharedRef<FRigSelectionViewModel>& InSelectionViewModel,
		FConstraintsApp& InApp
		);

	/** Opens the specified tab. */
	void OpenTab(EControlRigConstrainTab InTab) const;

	//~ Begin SWidget Interface
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	//~ End SWidget Interface

private:

	/** Manages the tabs. */
	TSharedPtr<SInlineTabPanel> InlineTabs;

	/** Invoked when one of the named tabs is selected. */
	FOnTabSelected OnTabSelectedDelegate;

	/** The root command list this widget processes (the edit mode toolkit's); the app's command binder is linked into it. */
	TSharedPtr<FUICommandList> CommandList;

	TSharedRef<SWidget> CreateSpacesContent(FControlRigEditMode& InOwningEditMode, const TSharedRef<FRigSelectionViewModel>& InSelectionViewModel);
	TSharedRef<SWidget> CreateSnapperContent();

	/** Invoked when one of the named tabs is selected. */
	void BroadcastOnTabSelected(EControlRigConstrainTab ControlRigConstrainTab) const { OnTabSelectedDelegate.ExecuteIfBound(ControlRigConstrainTab); }
};
}
