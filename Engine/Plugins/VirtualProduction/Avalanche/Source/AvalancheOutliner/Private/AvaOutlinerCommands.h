// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "AvaOutlinerCommands"

class FAvaOutlinerCommands
	: public TCommands<FAvaOutlinerCommands>
{
public:
	FAvaOutlinerCommands()
		: TCommands<FAvaOutlinerCommands>(TEXT("AvaOutliner")
		, LOCTEXT("MotionDesignOutliner", "Motion Design Outliner")
		, NAME_None
		, FAppStyle::GetAppStyleSetName())
	{
	}

	virtual void RegisterCommands() override;

	TSharedPtr<FUICommandInfo> Refresh;
	
	TSharedPtr<FUICommandInfo> SelectAllChildren;
	
	TSharedPtr<FUICommandInfo> SelectImmediateChildren;
	
	TSharedPtr<FUICommandInfo> SelectParent;
	
	TSharedPtr<FUICommandInfo> SelectFirstChild;

	TSharedPtr<FUICommandInfo> SelectPreviousSibling;
	
	TSharedPtr<FUICommandInfo> SelectNextSibling;

	TSharedPtr<FUICommandInfo> ExpandAll;
	
	TSharedPtr<FUICommandInfo> CollapseAll;

	TSharedPtr<FUICommandInfo> ExpandSelection;
	
	TSharedPtr<FUICommandInfo> CollapseSelection;

	TSharedPtr<FUICommandInfo> ScrollNextSelectionIntoView;
	
	TSharedPtr<FUICommandInfo> ToggleMutedHierarchy;

	TSharedPtr<FUICommandInfo> ToggleAutoExpandToSelection;
};

#undef LOCTEXT_NAMESPACE
