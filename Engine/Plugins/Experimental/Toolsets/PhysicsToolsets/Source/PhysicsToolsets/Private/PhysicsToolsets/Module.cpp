// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PhysicsToolsets/Module.h"

#include "Modules/ModuleManager.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

#include "PhysicsToolsets/PhysicsAssetToolset.h"

#define LOCTEXT_NAMESPACE "FPhysicsToolsetsModule"

void FPhysicsToolsetsModule::StartupModule()
{
	UToolsetRegistry::RegisterToolsetClass(UPhysicsAssetToolset::StaticClass());
}

void FPhysicsToolsetsModule::ShutdownModule()
{
	UToolsetRegistry::UnregisterToolsetClass(UPhysicsAssetToolset::StaticClass());
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FPhysicsToolsetsModule, PhysicsToolsets);
DEFINE_LOG_CATEGORY(LogPhysicsToolsets);
