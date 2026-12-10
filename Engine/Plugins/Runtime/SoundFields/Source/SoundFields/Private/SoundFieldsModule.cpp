// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SoundFieldsModule.h"
#include "Modules/ModuleManager.h"


void FSoundFieldsModule::StartupModule()
{
}

void FSoundFieldsModule::ShutdownModule()
{
	// Nothing done here for now.
}

IMPLEMENT_MODULE(FSoundFieldsModule, SoundFields)
