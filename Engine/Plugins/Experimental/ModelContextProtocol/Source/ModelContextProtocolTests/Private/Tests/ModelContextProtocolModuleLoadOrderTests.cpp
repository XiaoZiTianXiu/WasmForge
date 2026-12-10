// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolModule.h"

#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FModelContextProtocolModuleLoadOrderTests, "AIAssistant.ModelContextProtocol.ModuleLoadOrder", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
END_DEFINE_SPEC(FModelContextProtocolModuleLoadOrderTests)

void FModelContextProtocolModuleLoadOrderTests::Define()
{
	// Guards the load-order invariant that FToolsetRegistryToolAdapterManager::Initialize() enforces via
	// FModuleManager::LoadModule("ToolsetRegistry"). ModelContextProtocol and ToolsetRegistry are
	// both LoadingPhase Default across separate plugins, so the declared PrivateDependencyModuleNames
	// does not guarantee load ordering. If MCP loads first, FToolsetRegistry::Get() returns null
	// during MCP's StartupModule and FToolsetRegistryToolAdapterManager::Initialize() silently drops
	// its OnToolsetRegistered binding, making every future toolset registration invisible to MCP.
	//
	// Checking IsModuleLoaded at test time would be a weak canary -- ToolsetRegistry gets loaded by
	// other consumers before automation tests run. We instead read the delegate handle validity that
	// Initialize() captured at startup: it stays false forever if the subscription failed to bind.
	It("Adapter bound its OnToolsetRegistered subscription during MCP module startup", [this]()
	{
		FModelContextProtocolModule& Module = FModuleManager::LoadModuleChecked<FModelContextProtocolModule>(TEXT("ModelContextProtocol"));
		TestTrue("OnToolsetRegistered subscription bound during Initialize", Module.IsToolsetRegistrySubscriptionBound());
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
