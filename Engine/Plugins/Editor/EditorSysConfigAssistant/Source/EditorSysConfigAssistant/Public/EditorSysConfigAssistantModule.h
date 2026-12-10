// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

class IEditorSysConfigAssistantModule : public IModuleInterface
{
public:
	static FORCEINLINE IEditorSysConfigAssistantModule& Get()
	{
		return FModuleManager::LoadModuleChecked<IEditorSysConfigAssistantModule>("EditorSysConfigAssistant");
	}

	/** Checks if it is possible to show the system configuration assistant UI to the user */
	virtual bool CanShowSystemConfigAssistant() = 0;

	/** Attempts to present the system configuration assistant UI to the user */
	virtual void ShowSystemConfigAssistant() = 0;
};

