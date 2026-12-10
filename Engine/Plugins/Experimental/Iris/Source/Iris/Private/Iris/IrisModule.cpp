// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"

class FIrisModule : public IModuleInterface
{
private:
	virtual void StartupModule() override
	{
		FModuleManager::Get().LoadModule("IrisCore", ELoadModuleFlags::None);
	}
};

IMPLEMENT_MODULE(FIrisModule, Iris);
