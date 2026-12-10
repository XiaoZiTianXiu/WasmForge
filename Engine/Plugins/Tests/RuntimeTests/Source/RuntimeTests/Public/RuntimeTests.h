// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Misc/AutomationTest.h"

class FCompareBasepassShaders;

class FRuntimeTestsModule : public IModuleInterface
{
#if WITH_AUTOMATION_TESTS

public:
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	FCompareBasepassShaders* FCompareBasepassShadersAutomationTestInstance;

#endif // WITH_AUTOMATION_TESTS
};
