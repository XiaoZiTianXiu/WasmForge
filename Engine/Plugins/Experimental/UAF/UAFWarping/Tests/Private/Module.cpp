// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "TestCommon/Initialization.h"
#include "TestRunner.h"

class FUAFWarpingTestsModule : public IModuleInterface
{
	virtual void StartupModule() override
	{
		FModuleManager::Get().LoadModule("UAF");
	}

	virtual void ShutdownModule() override
	{
		FModuleManager::Get().UnloadModule("UAF");
	}
};
IMPLEMENT_MODULE(FUAFWarpingTestsModule, UAFWarpingTests)

// When not combined, each module has its own entry point
#ifndef UAF_COMBINED_TARGET
namespace
{
	void SetupUAFWarpingTests()
	{
		InitAll(/*bAllowLogging=*/false, /*bMultithreaded=*/false);

		FModuleManager::Get().LoadModule("UAFWarpingTests");
	}
	void TeardownUAFWarpingTests()
	{
		FModuleManager::Get().UnloadModule("UAFWarpingTests");

		CleanupAll();
	}
	struct FUAFWarpingTestsGlobalSetup
	{
		FUAFWarpingTestsGlobalSetup()
		{
			FTestDelegates::GetGlobalSetup().BindStatic(&SetupUAFWarpingTests);
			FTestDelegates::GetGlobalTeardown().BindStatic(&TeardownUAFWarpingTests);
		}
	} GUAFWarpingTestsGlobalSetup;
}
#endif
