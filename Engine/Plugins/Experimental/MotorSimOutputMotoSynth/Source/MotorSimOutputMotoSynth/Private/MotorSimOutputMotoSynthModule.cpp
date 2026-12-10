// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MotorSimOutputMotoSynthModule.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FMotorSimOutputMotoSynthModule, MotorSimOutputMotoSynth)

void FMotorSimOutputMotoSynthModule::StartupModule()
{
	FModuleManager::Get().LoadModuleChecked(TEXT("SignalProcessing"));
}

void FMotorSimOutputMotoSynthModule::ShutdownModule()
{
}


