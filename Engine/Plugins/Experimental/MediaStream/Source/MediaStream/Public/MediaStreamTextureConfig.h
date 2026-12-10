// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MediaTexture.h"

#include "MediaStreamTextureConfig.generated.h"

class UMediaTexture;

USTRUCT(BlueprintType)
struct FMediaStreamTextureConfig
{
	GENERATED_BODY()

	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "Media Stream|Texture", DisplayName = "Enable Real Time Mips")
	bool bEnableMipGen = false;

	MEDIASTREAM_API bool operator==(const FMediaStreamTextureConfig& InOther) const;

	void ApplyConfig(UMediaTexture& InMediaTexture) const;
};
