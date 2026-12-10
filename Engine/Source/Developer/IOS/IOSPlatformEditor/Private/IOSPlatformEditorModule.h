// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "IOSCustomIconProjectBuildMutatorFeature.h"

/**
 * Module for iOS as a target platform
 */
class FIOSPlatformEditorModule : public IModuleInterface
{
	// IModuleInterface interface
public:
	virtual void StartupModule();
	virtual void ShutdownModule();

	virtual void HandleSelectIOSSection();

	// Delegate to notify interested parties when the client sources have changed
	static FSimpleMulticastDelegate OnSelect;

private:
	FIOSCustomIconProjectBuildMutatorFeature ProjectBuildMutator;
};

