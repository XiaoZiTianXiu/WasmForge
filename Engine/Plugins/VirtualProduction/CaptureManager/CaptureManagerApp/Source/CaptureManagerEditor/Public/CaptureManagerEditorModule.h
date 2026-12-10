// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"
#include "LiveLinkHubApplicationMode.h"

class FLiveLinkHubCaptureManagerMode;

class CAPTUREMANAGEREDITOR_API FCaptureManagerEditorModule : public IModuleInterface, public ILiveLinkHubApplicationModeFactory
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	//~ Begin ILiveLinkHubApplicationModeFactory
	virtual TSharedRef<FLiveLinkHubApplicationMode> CreateLiveLinkHubAppMode(TSharedPtr<class FLiveLinkHubApplicationBase> InApp) override;
	//~ End ILiveLinkHubApplicationModeFactory
};
