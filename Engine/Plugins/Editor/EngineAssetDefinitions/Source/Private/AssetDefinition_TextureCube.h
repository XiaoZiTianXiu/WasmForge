// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/TextureCube.h"
#include "AssetDefinition_Texture.h"

#include "AssetDefinition_TextureCube.generated.h"

UCLASS(MinimalAPI)
class UAssetDefinition_TextureCube : public UAssetDefinition_Texture
{
	GENERATED_BODY()

public:
	// UAssetDefinition Begin
	virtual FText GetAssetDisplayName() const override { return NSLOCTEXT("AssetTypeActions", "AssetTypeActions_TextureCube", "Texture Cube"); }
	virtual FLinearColor GetAssetColor() const override { return FLinearColor(FColor(192,64,128)); }
	virtual TSoftClassPtr<UObject> GetAssetClass() const override { return UTextureCube::StaticClass(); }
	// UAssetDefinition End
};
