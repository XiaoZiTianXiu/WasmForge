// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Widgets/SCompoundWidget.h"

class FCompElementCollectionViewModel;

class SCompElementEdCommandsMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCompElementEdCommandsMenu)
		: _CloseWindowAfterMenuSelection(true) {}

		SLATE_ARGUMENT(bool, CloseWindowAfterMenuSelection)
	SLATE_END_ARGS()

	/** Construct this widget. Called by the SNew() Slate macro. */
	void Construct(const FArguments& InArgs, const TSharedRef<FCompElementCollectionViewModel> InViewModel);

private:
	/** The UI logic of the panel that is not Slate specific */
	TSharedPtr<FCompElementCollectionViewModel> ViewModel;
};

