// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MutableAssetUserDataModule.h"

#include "MeshAddAssetUserData.h"
#include "MuCO/ICustomizableObjectModule.h"


IMPLEMENT_MODULE(FMutableAssetUserDataModule, MutableAssetUserData);


void FMutableAssetUserDataModule::StartupModule()
{
	ICustomizableObjectModule& Module = ICustomizableObjectModule::Get();

	Module.RegisterExternalOperation(FMeshAddAssetUserData::StaticStruct());
}


void FMutableAssetUserDataModule::ShutdownModule()
{
	ICustomizableObjectModule& Module = ICustomizableObjectModule::Get();

	Module.UnregisterExternalOperation(FMeshAddAssetUserData::StaticStruct());
}
