// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DMTextureChannelMask.h"
#include "UObject/SoftObjectPtr.h"

#include "DMMaterialTexture.generated.h"

class UTexture;

USTRUCT(BlueprintType)
struct FDMMaterialTexture
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Material Designer")
	TSoftObjectPtr<UTexture> Texture;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Material Designer")
	EDMTextureChannelMask TextureChannel = EDMTextureChannelMask::RGBA;
};
