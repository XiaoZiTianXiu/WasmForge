// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IOverlayEditorModule.h"
#include "Logging/LogMacros.h"
#include "Modules/ModuleManager.h"
#include "OverlayEditorPrivate.h"

DEFINE_LOG_CATEGORY(LogOverlayEditor);

/**
 * Implements the OverlayEditor module
 */
class FOverlayEditorModule
	: public IOverlayEditorModule
{
public:

	// IModuleInterface interface

	virtual void StartupModule() override { }

	virtual void ShutdownModule() override { }

	// End IModuleInterface interface
};

IMPLEMENT_MODULE(FOverlayEditorModule, OverlayEditor);