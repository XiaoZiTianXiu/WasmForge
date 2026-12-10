// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AmbientCubemapParameters.h"
#include "Engine/Texture.h"
#include "GlobalRenderResources.h"
#include "TextureResource.h"

void SetupAmbientCubemapParameters(const FFinalPostProcessSettings::FCubemapEntry& Entry, FAmbientCubemapParameters* OutParameters)
{
	// Fetch the cubemap texture if valid.
	const FTexture* AmbientCubemapTexture = nullptr;
	if (Entry.AmbientCubemap)
	{
		if (const FTextureResource* Resource = Entry.AmbientCubemap->GetResource())
		{
			if (Resource->TextureRHI.IsValid() && Resource->SamplerStateRHI.IsValid())
			{
				AmbientCubemapTexture = Resource;
			}
		}
	}

	// Otherwise fallback to a default black texture.
	if (!AmbientCubemapTexture)
	{
		AmbientCubemapTexture = GBlackTextureCube;
	}

	// Compute mip count.
	int32 CubemapWidth = AmbientCubemapTexture->GetSizeX();
	float MipCount = FMath::Log2(static_cast<float>(CubemapWidth)) + 1.0f;

	// Set all the valid parameters
	OutParameters->AmbientCubemapColor = Entry.AmbientCubemapTintMulScaleValue;

	OutParameters->AmbientCubemapMipAdjust.X = 1.0f - GDiffuseConvolveMipLevel / MipCount;
	OutParameters->AmbientCubemapMipAdjust.Y = (MipCount - 1.0f) * OutParameters->AmbientCubemapMipAdjust.X;
	OutParameters->AmbientCubemapMipAdjust.Z = MipCount - GDiffuseConvolveMipLevel;
	OutParameters->AmbientCubemapMipAdjust.W = MipCount;

	OutParameters->AmbientCubemap = AmbientCubemapTexture->TextureRHI;
	OutParameters->AmbientCubemapSampler = AmbientCubemapTexture->SamplerStateRHI;
}