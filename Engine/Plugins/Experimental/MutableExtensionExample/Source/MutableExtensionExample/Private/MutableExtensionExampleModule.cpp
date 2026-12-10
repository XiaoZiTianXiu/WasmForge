// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MutableExtensionExampleModule.h"

#include "MeshClipSphere.h"
#include "MeshIdentity.h"
#include "MeshNoise.h"
#include "MuCO/ICustomizableObjectModule.h"


IMPLEMENT_MODULE(FMutableExtensionExampleModule, MutableExtensionExample);


void FMutableExtensionExampleModule::StartupModule()
{
	ICustomizableObjectModule& Module = ICustomizableObjectModule::Get();

	Module.RegisterExternalOperation(FMeshIdentity::StaticStruct());
	Module.RegisterExternalOperation(FMeshNoise::StaticStruct());
	Module.RegisterExternalOperation(FMeshClipSphere::StaticStruct());
}


void FMutableExtensionExampleModule::ShutdownModule()
{
	ICustomizableObjectModule& Module = ICustomizableObjectModule::Get();

	Module.UnregisterExternalOperation(FMeshIdentity::StaticStruct());
	Module.UnregisterExternalOperation(FMeshNoise::StaticStruct());
	Module.UnregisterExternalOperation(FMeshClipSphere::StaticStruct());
}
