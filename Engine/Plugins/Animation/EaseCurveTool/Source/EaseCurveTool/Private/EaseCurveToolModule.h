// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/IDelegateInstance.h"
#include "Misc/Optional.h"
#include "Modules/ModuleManager.h"
#include "ToolsetCore/ToolsetRegistration.h"

class FEaseCurveToolModule : public IModuleInterface
{
public:
	//~ Begin IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface

private:
	void RegisterContentBrowserExtender();
	void UnregisterContentBrowserExtender();

	void RegisterCurveEditorExtender();
	void UnregisterCurveEditorExtender();

	FDelegateHandle CurveEditorExtenderHandle;

	/** Keeps the scripting subsystem registered as a toolset, so its AICallable functions dispatch over MCP, for as long
	 * as the module is loaded */
	TOptional<UE::Toolset::FToolsetRegistration> SubsystemToolsetRegistration;
};
