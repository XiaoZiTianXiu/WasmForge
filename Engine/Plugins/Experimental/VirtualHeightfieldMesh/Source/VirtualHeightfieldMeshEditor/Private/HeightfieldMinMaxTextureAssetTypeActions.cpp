// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HeightfieldMinMaxTextureAssetTypeActions.h"

#include "HeightfieldMinMaxTexture.h"

#define LOCTEXT_NAMESPACE "VirtualHeightfieldMeshEditorModule"

UClass* FAssetTypeActions_HeightfieldMinMaxTexture::GetSupportedClass() const
{
	return UHeightfieldMinMaxTexture::StaticClass();
}

FText FAssetTypeActions_HeightfieldMinMaxTexture::GetName() const
{
	return LOCTEXT("AssetTypeActions_HeightfieldMinMaxTextureBuilder", "Heightfield MinMax Texture"); 
}

FColor FAssetTypeActions_HeightfieldMinMaxTexture::GetTypeColor() const
{
	return FColor(128, 128, 128); 
}

uint32 FAssetTypeActions_HeightfieldMinMaxTexture::GetCategories()
{
	return EAssetTypeCategories::Textures; 
}

#undef LOCTEXT_NAMESPACE
