// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

class FUICommandList;
class SText3DEditorFontSelector;

/** Widget to apply settings on font selector */
class SText3DEditorFontSearchSettingsMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SText3DEditorFontSearchSettingsMenu)
		{}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

protected:
	void BindCommands();

	bool ShowMonospacedToggle_IsChecked();
	bool ShowBoldToggle_IsChecked();
	bool ShowItalicToggle_IsChecked();

	void ShowMonospacedToggle_Execute();
	void ShowBoldToggle_Execute();
	void ShowItalicToggle_Execute();

	bool ShowMonospacedToggle_CanExecute() const
	{
		return true;
	}

	bool ShowBoldToggle_CanExecute() const
	{
		return true;
	}

	bool ShowItalicToggle_CanExecute() const
	{
		return true;
	}

	TSharedPtr<FUICommandList> CommandList;
};
