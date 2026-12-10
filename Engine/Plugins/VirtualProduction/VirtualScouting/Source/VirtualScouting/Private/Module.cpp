// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Module.h"
#include "VirtualScoutingLog.h"


#define LOCTEXT_NAMESPACE "FVirtualScoutingModule"


DEFINE_LOG_CATEGORY(LogVirtualScouting);


void FVirtualScoutingModule::StartupModule()
{
}


void FVirtualScoutingModule::ShutdownModule()
{
}


IMPLEMENT_MODULE(FVirtualScoutingModule, VirtualScouting)


#undef LOCTEXT_NAMESPACE
