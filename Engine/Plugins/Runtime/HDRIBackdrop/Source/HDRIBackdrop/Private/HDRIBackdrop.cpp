// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HDRIBackdrop.h"
#include "HDRIBackdropPlacement.h"
#include "HDRIBackdropStyle.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "FHDRIBackdropModule"

void FHDRIBackdropModule::StartupModule()
{
	FHDRIBackdropStyle::Initialize();
	FHDRIBackdropPlacement::RegisterPlacement();
}

void FHDRIBackdropModule::ShutdownModule()
{
	FHDRIBackdropStyle::Shutdown();
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FHDRIBackdropModule, HDRIBackdrop)
