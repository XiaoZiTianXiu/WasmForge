// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "UObject/ObjectKey.h"
#include "UObject/StrongObjectPtr.h"

class UMaterial;
class UMaterialInstanceDynamic;
class UObject;

class FDMPreviewMaterialManager
{
public:
	UMaterial* CreatePreviewMaterial(UObject* InPreviewing);

	void FreePreviewMaterial(UObject* InPreviewing);

	UMaterialInstanceDynamic* CreatePreviewMaterialDynamic(UMaterial* InMaterialBase);

	void FreePreviewMaterialDynamic(UMaterial* InMaterialBase);

private:
	TMap<FObjectKey, TStrongObjectPtr<UMaterial>> PreviewMaterials;
	TMap<FObjectKey, TStrongObjectPtr<UMaterialInstanceDynamic>> PreviewMaterialDynamics;
};
