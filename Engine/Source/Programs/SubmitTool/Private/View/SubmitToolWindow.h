// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SWindow.h"
#include "Widgets/Docking/SDockTab.h"

class FModelInterface;
class FSubmitToolOutputLogHistory;

class SubmitToolWindow
{
public:
	SubmitToolWindow(FModelInterface* modelInterface);

	TSharedRef<SDockTab> BuildMainTab(TSharedPtr<SWindow> InParentWindow, TSharedPtr<FSubmitToolOutputLogHistory> InLogHistory);

private:
	TSharedPtr<SDockTab> MainTab;
	
	bool OnCanCloseTab();
	
	void CreateAutoUpdateSubmitToolContent(TSharedPtr<SWindow> InParentWindow, TSharedPtr<FSubmitToolOutputLogHistory> InLogHistory);
	void CreateMainSubmitToolContent(TSharedPtr<SWindow> InParentWindow, TSharedPtr<FSubmitToolOutputLogHistory> InLogHistory);

	FModelInterface* ModelInterface;
};
