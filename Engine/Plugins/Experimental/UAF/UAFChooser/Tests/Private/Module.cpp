// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "TestCommon/Initialization.h"
#include "TestRunner.h"

class FUAFChooserTestsModule : public IModuleInterface
{
};
IMPLEMENT_MODULE(FUAFChooserTestsModule, UAFChooserTests)

// When not combined, each module has its own entry point
#ifndef UAF_COMBINED_TARGET
namespace
{
	void SetupUAFChooserTests()
	{
		InitAll(/*bAllowLogging=*/false, /*bMultithreaded=*/false);

		FModuleManager::Get().LoadModule("UAFChooserTests");
	}
	void TeardownUAFChooserTests()
	{
		FModuleManager::Get().UnloadModule("UAFChooserTests");

		CleanupAll();
	}
	struct FUAFChooserTestsGlobalSetup
	{
		FUAFChooserTestsGlobalSetup()
		{
			FTestDelegates::GetGlobalSetup().BindStatic(&SetupUAFChooserTests);
			FTestDelegates::GetGlobalTeardown().BindStatic(&TeardownUAFChooserTests);
		}
	} GUAFChooserTestsGlobalSetup;
}
#endif
