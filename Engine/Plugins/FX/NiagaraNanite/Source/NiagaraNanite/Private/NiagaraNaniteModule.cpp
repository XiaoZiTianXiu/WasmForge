// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraNaniteModule.h"
#include "Renderer/NiagaraNaniteRendererProperties.h"

#define LOCTEXT_NAMESPACE "FNiagaraNaniteModule"

void FNiagaraNaniteModule::StartupModule()
{
	UNiagaraNaniteRendererProperties::InitCDOPropertiesAfterModuleStartup();
}

void FNiagaraNaniteModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FNiagaraNaniteModule, NiagaraNanite)
