// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ExtensionsSystem/ChaosVDExtensionsManager.h"
#include "Modules/ModuleManager.h"

class FChaosVDExtension;

class FChaosVDBuiltInExtensionsModule : public IModuleInterface
{
public:
    virtual void StartupModule() override;
    virtual void ShutdownModule() override;

private:
	template <typename ExtensionType>
	void CreateAndRegisterExtensionInstance();
	
	void UnregisterCreatedExtensions();
	
	TArray<TWeakPtr<FChaosVDExtension>> AvailableExtensions;
};

template <typename ExtensionType>
void FChaosVDBuiltInExtensionsModule::CreateAndRegisterExtensionInstance()
{
	TSharedRef<ExtensionType> NewExtension = MakeShared<ExtensionType>();
	FChaosVDExtensionsManager::Get().RegisterExtension(NewExtension);
	AvailableExtensions.Add(NewExtension);
}
