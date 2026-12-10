// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/CustomizableObjectPreviewScene.h"


FCustomizableObjectPreviewScene::FCustomizableObjectPreviewScene(ConstructionValues CVS, float InFloorOffset)
	: FAdvancedPreviewScene(CVS, InFloorOffset)
{

}


FCustomizableObjectPreviewScene::~FCustomizableObjectPreviewScene()
{

}


UStaticMeshComponent* FCustomizableObjectPreviewScene::GetSkyComponent()
{
	return SkyComponent;
}
