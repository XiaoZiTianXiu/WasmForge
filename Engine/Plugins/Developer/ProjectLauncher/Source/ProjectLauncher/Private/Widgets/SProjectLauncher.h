// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Widgets/SCompoundWidget.h"
#include "Model/ProjectLauncherModel.h"
#include "ILauncherWorker.h"

class SWidgetSwitcher;
class SCustomLaunchLaunchPanel;
class SCustomLaunchProfilesPanel;

class SProjectLauncher : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SProjectLauncher) { }
	SLATE_END_ARGS()

public:
	SProjectLauncher();
	~SProjectLauncher();

public:
	void Construct(const FArguments& InArgs, const TSharedRef<ProjectLauncher::FModel>& InModel);

private:
	void OnProfileRun(const ILauncherProfilePtr& Profile);
	FReply OnProgressClose();
	FReply OnRerunClicked();

	ILauncherWorkerPtr LauncherWorker;
	ILauncherProfilePtr LauncherProfile;
	TSharedPtr<ProjectLauncher::FModel> Model;

	enum EPanel
	{
		Panel_Profiles = 0,
		Panel_Progress = 1,
	};

	TSharedPtr<SWidgetSwitcher> LauncherPanelWidgetSwitcher;
	TSharedPtr<SCustomLaunchProfilesPanel> ProfileSelectorPanel;
	TSharedPtr<SCustomLaunchLaunchPanel> LaunchProgressPanel;
};
