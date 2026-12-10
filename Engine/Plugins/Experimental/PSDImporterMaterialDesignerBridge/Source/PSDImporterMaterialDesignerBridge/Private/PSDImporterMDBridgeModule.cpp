// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PSDImporterMDBridgeModule.h"

#include "Engine/Texture.h"
#include "Materials/MaterialInterface.h"
#include "Modules/ModuleManager.h"
#include "PSDQuadMeshActor.h"
#include "PSDImporterMDBridgeUtils.h"
#include "PSDImporterMDContentBrowserIntegration.h"

void FPSDImporterMaterialDesignerBridgeModule::StartupModule()
{
	FPSDImporterMaterialDesignerContentBrowserIntegration::Get().Integrate();

	if (!TextureResetDelegate.IsValid())
	{
		TextureResetDelegate = APSDQuadMeshActor::GetTextureResetDelegate().AddStatic(&FPSDImporterMDBridgeUtils::ResetTexture);
	}
}
	
void FPSDImporterMaterialDesignerBridgeModule::ShutdownModule()
{
	FPSDImporterMaterialDesignerContentBrowserIntegration::Get().Disintegrate();

	if (TextureResetDelegate.IsValid())
	{
		APSDQuadMeshActor::GetTextureResetDelegate().Remove(TextureResetDelegate);
		TextureResetDelegate.Reset();
	}
}

IMPLEMENT_MODULE(FPSDImporterMaterialDesignerBridgeModule, PSDImporterMaterialDesignerBridge);
