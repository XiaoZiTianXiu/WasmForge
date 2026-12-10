// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

#include "TestCommon/Initialization.h"
#include "TestRunner.h"

#include <catch2/catch_test_macros.hpp>

class FUAFTestsModule : public IModuleInterface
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
IMPLEMENT_MODULE(FUAFTestsModule, UAFTests)

// When not combined, each module has its own entry point
#ifndef UAF_COMBINED_TARGET
namespace
{
	void SetupUAFTests()
	{
		InitAll(/*bAllowLogging=*/false, /*bMultithreaded=*/false);

		FModuleManager::Get().LoadModule("UAFTests");
	}
	void TeardownUAFTests()
	{
		FModuleManager::Get().UnloadModule("UAFTests");

		CleanupAll();
	}
	struct FUAFTestsGlobalSetup
	{
		FUAFTestsGlobalSetup()
		{
			FTestDelegates::GetGlobalSetup().BindStatic(&SetupUAFTests);
			FTestDelegates::GetGlobalTeardown().BindStatic(&TeardownUAFTests);
		}
	} GUAFTestsGlobalSetup;
}
#else
// When combined, we have a single entry point where we load the merged modules manually
namespace
{
	void SetupUAFTests()
	{
		InitAll(/*bAllowLogging=*/false, /*bMultithreaded=*/false);

		// Load our merged modules manually
		FModuleManager::Get().LoadModule("UAFTests");
		FModuleManager::Get().LoadModule("UAFAnimNodeTests");
		FModuleManager::Get().LoadModule("UAFAnimGraphTests");
		FModuleManager::Get().LoadModule("UAFChooserTests");
		FModuleManager::Get().LoadModule("UAFControlRigTests");
		FModuleManager::Get().LoadModule("UAFLayeringTests");
		FModuleManager::Get().LoadModule("UAFMassTests");
		FModuleManager::Get().LoadModule("UAFMirroringTests");
		FModuleManager::Get().LoadModule("UAFPoseSearchTests");
		FModuleManager::Get().LoadModule("UAFStateTreeTests");
		FModuleManager::Get().LoadModule("UAFWarpingTests");
	}
	void TeardownUAFTests()
	{
		// All loaded modules are automatically unloaded at shutdown
		CleanupAll();
	}

	GROUP_BEFORE_GLOBAL(Catch::DefaultGroup)
	{
		SetupUAFTests();
	}
	GROUP_AFTER_GLOBAL(Catch::DefaultGroup)
	{
		TeardownUAFTests();
	}
}
#endif

// UE5's LowLevelTestsRunner has no LLT_MAIN and provides main itself
#ifdef LLT_MAIN
LLT_MAIN
#endif

