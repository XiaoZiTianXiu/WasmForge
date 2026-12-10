// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreMinimal.h"

#include "RenderResource.h"
#include "UnrealClient.h"

/**
 * A render targetable texture resource used to render the light cards to.
 */
class FDisplayClusterViewportLightCardResource
	: public FTexture
	, public FRenderTarget
{
public:
	FDisplayClusterViewportLightCardResource(const FIntPoint& InLightCardResourceSize)
		: LightCardResourceSize(InLightCardResourceSize)
	{ }

	virtual ~FDisplayClusterViewportLightCardResource() = default;

	virtual uint32 GetSizeX() const override { return LightCardResourceSize.X; }
	virtual uint32 GetSizeY() const override { return LightCardResourceSize.Y; }
	virtual FIntPoint GetSizeXY() const override { return LightCardResourceSize; }

	virtual void InitRHI(FRHICommandListBase& RHICmdList) override;

	virtual FString GetFriendlyName() const override { return TEXT("DisplayClusterViewportLightCardResource"); }

private:
	FIntPoint LightCardResourceSize;
};
