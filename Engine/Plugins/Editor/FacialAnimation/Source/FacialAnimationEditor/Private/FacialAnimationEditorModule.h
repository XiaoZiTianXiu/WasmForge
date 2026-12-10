// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once 

#include "Delegates/IDelegateInstance.h"
#include "Modules/ModuleInterface.h"

class FFacialAnimationEditorModule : public IModuleInterface
{
public:
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	/** Handle modules being loaded/unloaded */
	void HandleModulesChanged(FName InModuleName, EModuleChangeReason InModuleChangeReason);

private:
	/** Delegate for hooking into module loading */
	FDelegateHandle OnModulesChangedDelegate;

	/** Delegate for hooking into preview scene creation */
	FDelegateHandle OnPreviewSceneCreatedDelegate;
};
