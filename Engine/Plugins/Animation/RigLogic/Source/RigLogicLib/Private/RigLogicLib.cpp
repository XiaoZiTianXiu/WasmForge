// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#ifndef RIGLOGIC_MODULE_DISCARD

#include "RigLogicLib.h"

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "FRigLogicLib"

DEFINE_LOG_CATEGORY(LogRigLogicLib);

void FRigLogicLib::StartupModule()
{
}

void FRigLogicLib::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FRigLogicLib, RigLogicLib)

#endif  // RIGLOGIC_MODULE_DISCARD
