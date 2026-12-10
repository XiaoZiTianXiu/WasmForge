// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"

class FCEEditorInputPreprocessor;
class FCEEditorThrottleManager;

class FCEEditorModule : public IModuleInterface
{
public:
	//~ Begin IModuleInterface
    virtual void StartupModule() override;
    virtual void ShutdownModule() override;
	//~ End IModuleInterface

	static TSharedPtr<FCEEditorInputPreprocessor> GetInputPreprocessor();

protected:
	FDelegateHandle ClonerTrackCreateEditorHandle;
	TSharedPtr<FCEEditorThrottleManager> ThrottleManager;
	TSharedPtr<FCEEditorInputPreprocessor> InputPreprocessor;
	TArray<FName> CustomizationNames;
};
