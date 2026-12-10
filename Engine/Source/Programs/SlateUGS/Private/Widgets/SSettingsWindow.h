// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SWindow.h"

#include "SCheckBoxList.h"

class UGSTab;

namespace UGSCore
{
	struct FUserSettings;
}

class SSettingsWindow final: public SWindow
{
public:
	SLATE_BEGIN_ARGS(SSettingsWindow) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UGSTab* InTab);

private:
	/** Handle the check box enable or disabling for AfterSync settings */
	void HandleBuildChanged(ECheckBoxState InCheck);
	ECheckBoxState HandleGetBuildChecked() const;

	void HandleRunChanged(ECheckBoxState InCheck);
	ECheckBoxState HandleGetRunChecked() const;

	void HandleOpenSolutionChanged(ECheckBoxState InCheck);
	ECheckBoxState HandleGetOpenSolutionChecked() const;

	void HandleSyncCompiledEditor(ECheckBoxState InCheck);
	ECheckBoxState HandleGetSyncCompiledEditor() const;

	FReply OnOkClicked();
	FReply OnCancelClicked();

	UGSTab* Tab = nullptr;
	TSharedPtr<UGSCore::FUserSettings> UserSettings;
};
