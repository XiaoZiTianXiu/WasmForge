// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "TestCommon/Initialization.h"
#include "TestRunner.h"

class FUAFAnimNodeTestsModule : public IModuleInterface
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
IMPLEMENT_MODULE(FUAFAnimNodeTestsModule, UAFAnimNodeTests)

// When not combined, each module has its own entry point
#ifndef UAF_COMBINED_TARGET
namespace
{
	void SetupUAFAnimNodeTests()
	{
		InitAll(/*bAllowLogging=*/false, /*bMultithreaded=*/false);

		FModuleManager::Get().LoadModule("UAFAnimNodeTests");
	}
	void TeardownUAFAnimNodeTests()
	{
		FModuleManager::Get().UnloadModule("UAFAnimNodeTests");

		CleanupAll();
	}
	struct FUAFAnimNodeTestsGlobalSetup
	{
		FUAFAnimNodeTestsGlobalSetup()
		{
			FTestDelegates::GetGlobalSetup().BindStatic(&SetupUAFAnimNodeTests);
			FTestDelegates::GetGlobalTeardown().BindStatic(&TeardownUAFAnimNodeTests);
		}
	} GUAFAnimNodeTestsGlobalSetup;
}
#endif
