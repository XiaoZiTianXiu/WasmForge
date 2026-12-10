// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DMXPixelMappingRenderInputTextureProxy.h"

#include "Engine/Texture.h"


namespace UE::DMXPixelMapping::Rendering::Preprocess::Private
{
	FDMXPixelMappingRenderInputTextureProxy::FDMXPixelMappingRenderInputTextureProxy(UTexture* InTexture)
		:  WeakInputTexture(InTexture)
	{
		if (InTexture)
		{
			InTexture->WaitForStreaming();
		}
	}

	void FDMXPixelMappingRenderInputTextureProxy::Render()
	{
		// No rendering required
	}

	UTexture* FDMXPixelMappingRenderInputTextureProxy::GetRenderedTexture() const
	{
		return WeakInputTexture.Get();
	}

	FVector2D FDMXPixelMappingRenderInputTextureProxy::GetSize2D() const
	{
		return WeakInputTexture.IsValid() ?
			FVector2D(WeakInputTexture->GetSurfaceWidth(), WeakInputTexture->GetSurfaceHeight()) :
			FVector2D{ 0.0, 0.0 };
	}
}
