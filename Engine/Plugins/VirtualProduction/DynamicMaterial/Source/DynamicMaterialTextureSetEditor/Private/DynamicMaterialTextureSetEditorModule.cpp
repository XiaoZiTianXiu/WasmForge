// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicMaterialTextureSetEditorModule.h"

#include "DMTextureSetContentBrowserIntegrationPrivate.h"
#include "DMTextureSetStyle.h"
#include "Modules/ModuleManager.h"

void FDynamicMaterialTextureSetEditorModule::StartupModule()
{
	FDMTextureSetStyle::Get();
	FDMTextureSetContentBrowserIntegrationPrivate::Integrate();
}

void FDynamicMaterialTextureSetEditorModule::ShutdownModule()
{
	FDMTextureSetContentBrowserIntegrationPrivate::Disintegrate();
}

IMPLEMENT_MODULE(FDynamicMaterialTextureSetEditorModule, DynamicMaterialTextureSetEditor)
