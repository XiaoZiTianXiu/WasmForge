// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaStreamTextureConfig.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MediaStreamTextureConfig)

bool FMediaStreamTextureConfig::operator==(const FMediaStreamTextureConfig& InOther) const
{
	return bEnableMipGen == InOther.bEnableMipGen;
}

void FMediaStreamTextureConfig::ApplyConfig(UMediaTexture& InMediaTexture) const
{
	if (InMediaTexture.EnableGenMips == bEnableMipGen)
	{
		return;
	}

	InMediaTexture.EnableGenMips = bEnableMipGen;
	InMediaTexture.UpdateResource();
}
