// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositePlane.h"
#include "CompositePlanePlacement.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "FCompositePlaneModule"

void FCompositePlaneModule::StartupModule()
{
	FCompositePlanePlacement::RegisterPlacement();
}

void FCompositePlaneModule::ShutdownModule()
{
	FCompositePlanePlacement::UnregisterPlacement();
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FCompositePlaneModule, CompositePlane)
