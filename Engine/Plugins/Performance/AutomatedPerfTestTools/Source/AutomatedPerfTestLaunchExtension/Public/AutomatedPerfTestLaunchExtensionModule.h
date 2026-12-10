// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "ProjectLauncherModule.h"
#include "AutomatedPerfTestLaunchExtension.h"

class FAutomatedPerfTestLaunchExtensionModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	TArray<TSharedRef<ProjectLauncher::FLaunchExtension>> Extensions;
};



