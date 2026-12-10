// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioMotorSimModule.h"
#include "AudioMotorSimLogs.h"
#include "Modules/ModuleManager.h"

class FAudioMotorSimModule : public IModuleInterface
{
public:
	virtual void StartupModule() override {};
	virtual void ShutdownModule() override {};
};

IMPLEMENT_MODULE(FAudioMotorSimModule, AudioMotorSim);

DEFINE_LOG_CATEGORY(LogAudioMotorSim)