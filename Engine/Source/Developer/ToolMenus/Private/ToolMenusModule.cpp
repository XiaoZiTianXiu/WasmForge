// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "IToolMenusModule.h"


/**
 * Implements the Tool menus module.
 */
class FToolMenusModule
	: public IToolMenusModule
{
public:

	// IToolMenusModule interface

	virtual void StartupModule( ) override
	{
	}

	virtual void ShutdownModule( ) override
	{
	}

	// End IToolInterface interface
};


IMPLEMENT_MODULE(FToolMenusModule, ToolMenus)
