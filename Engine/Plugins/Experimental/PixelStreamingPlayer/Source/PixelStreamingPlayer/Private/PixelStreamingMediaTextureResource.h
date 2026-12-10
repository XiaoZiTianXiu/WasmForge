// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TextureResource.h"
#include "PixelStreamingMediaTexture.h"

/**
 * The actual texture resource for a FPixelStreamingMediaTexture. Contains the RHI Texture and
 * Sampler information.
 */
class PIXELSTREAMINGPLAYER_API FPixelStreamingMediaTextureResource : public FTextureResource
{
public:
	FPixelStreamingMediaTextureResource(UPixelStreamingMediaTexture* Owner);
	virtual ~FPixelStreamingMediaTextureResource() override { TextureRHI.SafeRelease(); }

	virtual void InitRHI(FRHICommandListBase& RHICmdList) override;
	virtual void ReleaseRHI() override;
	virtual uint32 GetSizeX() const override;
	virtual uint32 GetSizeY() const override;

	SIZE_T GetResourceSize();

private:
	UPixelStreamingMediaTexture* MediaTexture = nullptr;
};
