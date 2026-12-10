// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OSCModule.h"

#include "OSCLog.h"

DEFINE_LOG_CATEGORY(LogOSC);


namespace UE::OSC
{
	void FModule::StartupModule()
	{
		if (!FModuleManager::Get().LoadModule(TEXT("Networking")))
		{
			UE_LOGF(LogOSC, Error, "Required module 'Networking' failed to load. OSC service disabled.");
		}
	}
} // namespace UE::OSC

IMPLEMENT_MODULE(UE::OSC::FModule, OSC)
