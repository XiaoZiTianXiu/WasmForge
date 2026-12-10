// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "TypeFamily/ChannelTypeFamily.h"

class FAudioChannelAgnosticCoreModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		Audio::RegisterCatBaseClassesWithChannelRegistry();
	}
	
	virtual void ShutdownModule() override
	{
		Audio::UnregisterCatBaseClassesWithChannelRegistry();
	}
};
    
IMPLEMENT_MODULE(FAudioChannelAgnosticCoreModule, AudioChannelAgnosticCore);