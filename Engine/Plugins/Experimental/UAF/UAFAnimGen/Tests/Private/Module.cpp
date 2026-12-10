// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "TestCommon/Initialization.h"
#include "TestRunner.h"

class FUAFAnimGenTestsModule : public IModuleInterface
{
	virtual void StartupModule() override
	{
		FModuleManager::Get().LoadModule("UAFAnimGen");
	}

	virtual void ShutdownModule() override
	{
		FModuleManager::Get().UnloadModule("UAFAnimGen");
	}
};
IMPLEMENT_MODULE(FUAFAnimGenTestsModule, UAFAnimGenTests)

// When not combined, each module has its own entry point
#ifndef UAF_COMBINED_TARGET
namespace
{
	void SetupUAFAnimGenTests()
	{
		InitAll(/*bAllowLogging=*/false, /*bMultithreaded=*/false);

		FModuleManager::Get().LoadModule("UAFAnimGenTests");
	}
	void TeardownUAFAnimGenTests()
	{
		FModuleManager::Get().UnloadModule("UAFAnimGenTests");

		CleanupAll();
	}
	struct FUAFAnimGenTestsGlobalSetup
	{
		FUAFAnimGenTestsGlobalSetup()
		{
			FTestDelegates::GetGlobalSetup().BindStatic(&SetupUAFAnimGenTests);
			FTestDelegates::GetGlobalTeardown().BindStatic(&TeardownUAFAnimGenTests);
		}
	} GUAFAnimGenTestsGlobalSetup;
}
#endif
