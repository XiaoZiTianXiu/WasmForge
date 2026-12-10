// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MotoSynthModule.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogMotoSynth);

IMPLEMENT_MODULE(FMotoSynthModule, MotoSynth)

void FMotoSynthModule::StartupModule()
{
	FModuleManager::Get().LoadModuleChecked(TEXT("SignalProcessing"));
}

void FMotoSynthModule::ShutdownModule()
{
}


