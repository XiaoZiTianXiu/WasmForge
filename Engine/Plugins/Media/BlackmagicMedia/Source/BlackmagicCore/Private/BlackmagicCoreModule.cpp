// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlackmagicCoreModule.h"
#include "BlackmagicLib.h"


DEFINE_LOG_CATEGORY(LogBlackmagicCore);

void FBlackmagicCoreModule::StartupModule()
{
	bCanForceBlackmagicUsage = FParse::Param(FCommandLine::Get(), TEXT("forceblackmagicusage"));

	if (CanUseBlackmagicCard())
	{
		bInitialized = BlackmagicDesign::ApiInitialization();
	}
}
void FBlackmagicCoreModule::ShutdownModule()
{
	if (bInitialized)
	{
		bInitialized = false;
		BlackmagicDesign::ApiUninitialization();
	}
}


IMPLEMENT_MODULE(FBlackmagicCoreModule, BlackmagicCore);
