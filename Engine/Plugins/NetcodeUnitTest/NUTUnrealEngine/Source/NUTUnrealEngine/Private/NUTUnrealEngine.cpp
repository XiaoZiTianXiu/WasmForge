// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Includes
#include "INUTUnrealEngine.h"

#include "UnrealEngineEnvironment.h"

/**
 * Module implementation
 */
class FNUTUnrealEngine : public INUTUnrealEngine
{
public:
	virtual void StartupModule() override
	{
		FNUTModuleInterface::StartupModule();

		FShooterGameEnvironment::Register();
		FQAGameEnvironment::Register();
		FUTEnvironment::Register();
	}

	virtual void ShutdownModule() override
	{
		FNUTModuleInterface::ShutdownModule();
	}
};


IMPLEMENT_MODULE(FNUTUnrealEngine, NUTUnrealEngine);

