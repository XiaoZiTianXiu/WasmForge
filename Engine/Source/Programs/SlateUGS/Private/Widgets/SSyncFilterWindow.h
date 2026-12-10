// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SWindow.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"

#include "Workspace.h"

#include "SCheckBoxList.h"

class UGSTab;

class SSyncFilterWindow final : public SWindow
{
public:
	SLATE_BEGIN_ARGS(SSyncFilterWindow) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UGSTab* InTab);

private:
	FReply OnShowCombinedFilterClicked();
	FReply OnCustomViewSyntaxClicked();
	FReply OnSaveClicked();
	FReply OnCancelClicked();

	void ConstructSyncFilters();
	void ConstructCustomSyncViewTextBoxes();

	UGSTab* Tab = nullptr;
	TArray<UGSCore::FWorkspaceSyncCategory> WorkspaceCategoriesCurrent;
	TArray<UGSCore::FWorkspaceSyncCategory> WorkspaceCategoriesAll;

	TSharedPtr<SCheckBoxList> SyncFiltersCurrent;
	TSharedPtr<SCheckBoxList> SyncFiltersAll;
	TSharedPtr<SMultiLineEditableTextBox> CustomSyncViewCurrent;
	TSharedPtr<SMultiLineEditableTextBox> CustomSyncViewAll;

};
