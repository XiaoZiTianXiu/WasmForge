// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// #include "ToolkitStyle.h"

#pragma once

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

// @TODO: ~enable ToolkitStyle set 

class FWidgetRegistrationModule
	: public IModuleInterface
{
public:

	// IModuleInterface interface
	
	virtual void StartupModule() override;
	
	virtual void ShutdownModule() override;

};