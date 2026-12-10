// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Logging/LogMacros.h"

DECLARE_LOG_CATEGORY_EXTERN(LogPCGMegaMeshInteropEditor, Log, All);

class FPCGMegaMeshInteropEditorModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	void PreExit();
	void RegisterPinColors();
	void UnregisterPinColors();

	void RegisterDataVisualizations();
	void UnregisterDataVisualizations();

	void RegisterEditorToolTracking();
	void UnregisterEditorToolTracking();
};