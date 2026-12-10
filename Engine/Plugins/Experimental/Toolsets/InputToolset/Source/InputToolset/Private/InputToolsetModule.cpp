// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

#include "InputToolset.h"

class FInputToolsetModule : public IModuleInterface
{
	virtual void StartupModule() override
	{
		UToolsetRegistry::RegisterToolsetClass(UInputToolset::StaticClass());
		// Bound for the module's lifetime. StartHandlerEvents states the thread-safety limit of the engine event.
		UE::InputToolset::Private::StartHandlerEvents();
	}

	virtual void ShutdownModule() override
	{
		UE::InputToolset::Private::StopHandlerEvents();
		UToolsetRegistry::UnregisterToolsetClass(UInputToolset::StaticClass());
	}
};

IMPLEMENT_MODULE(FInputToolsetModule, InputToolset)
