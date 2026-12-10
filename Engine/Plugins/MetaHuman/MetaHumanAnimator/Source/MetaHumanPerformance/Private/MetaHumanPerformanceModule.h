// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"

class FMetaHumanPerformanceModule
	: public IModuleInterface
{
public:

	//~ IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	FDelegateHandle MediaTrackEditorBindingHandle;
	FDelegateHandle AudioTrackEditorBindingHandle;

	/** StaticClass is not safe on shutdown, so we cache the name, and use this to unregister on shut down */
	FName PerformanceClassName;
	FName ExportLevelSequenceCustomizationClassName;
};