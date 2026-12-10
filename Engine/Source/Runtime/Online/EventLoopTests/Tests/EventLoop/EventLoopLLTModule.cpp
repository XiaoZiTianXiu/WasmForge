// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Modules/ModuleManager.h"
#include "TestRunner.h"

namespace UE::EventLoop
{

TArray<FString> GetRequiredModules()
{
	static TArray<FString> Modules({
		FString("EventLoop"),
		FString("Sockets")
	});

	return Modules;
}

void InitializeEventLoopTests()
{
	for (const FString& ModuleName : GetRequiredModules())
	{
		FModuleManager::LoadModulePtr<IModuleInterface>(*ModuleName);
	}
}

void CleanupEventLoopTests()
{
	for (const FString& ModuleName : GetRequiredModules())
	{
		if (IModuleInterface* Module = FModuleManager::Get().GetModule(*ModuleName))
		{
			Module->ShutdownModule();
		}
	}
}

class EventLoopTestGlobalSetup
{
public:
	EventLoopTestGlobalSetup()
	{
		FTestDelegates::GetGlobalSetup().BindStatic(&InitializeEventLoopTests);
		FTestDelegates::GetGlobalTeardown().BindStatic(&CleanupEventLoopTests);
	}
} GEventLoopTestGlobalSetup;

} // UE::EventLoop
