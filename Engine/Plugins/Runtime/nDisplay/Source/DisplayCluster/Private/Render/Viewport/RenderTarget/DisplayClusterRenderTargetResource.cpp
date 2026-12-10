// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Render/Viewport/RenderTarget/DisplayClusterRenderTargetResource.h"

#include "RHI.h"
#include "RenderResource.h"
#include "UnrealClient.h"

////////////////////////////////////////////////////////////////////////
// FDisplayClusterViewportTextureResource
////////////////////////////////////////////////////////////////////////
FDisplayClusterViewportTextureResource::FDisplayClusterViewportTextureResource(const FDisplayClusterViewportResourceSettings& InResourceSettings)
	: FDisplayClusterViewportResource(InResourceSettings)
{
	bSRGB = EnumHasAnyFlags(GetResourceSettings().GetResourceFlags(), EDisplayClusterViewportResourceSettingsFlags::ShouldUseSRGB);
	bGreyScaleFormat = false;
}

void FDisplayClusterViewportTextureResource::InitRHI(FRHICommandListBase& RHICmdList)
{
	FTextureRHIRef NewTextureRHI;

	if (GetResourceSettings().GetNumMips() > 1)
	{
		FTextureRHIRef DummyTextureRHI;
		ImplInitDynamicRHI_RenderTargetResource2D(RHICmdList, NewTextureRHI, DummyTextureRHI);
	}
	else
	{
		ImplInitDynamicRHI_TextureResource2D(RHICmdList, NewTextureRHI);
	}

	TextureRHI = (FTextureRHIRef&)NewTextureRHI;
}

////////////////////////////////////////////////////////////////////////
// FDisplayClusterViewportRenderTargetResource
////////////////////////////////////////////////////////////////////////
void FDisplayClusterViewportRenderTargetResource::InitRHI(FRHICommandListBase& RHICmdList)
{
	// Create RTT and shader resources
	FTextureRHIRef NewTextureRHI;
	ImplInitDynamicRHI_RenderTargetResource2D(RHICmdList, RenderTargetTextureRHI, NewTextureRHI);
	TextureRHI = (FTextureRHIRef&)NewTextureRHI;

	// Create the sampler state RHI resource.
	FSamplerStateInitializerRHI SamplerStateInitializer
	(
		SF_Bilinear,
		AM_Clamp,
		AM_Clamp,
		AM_Clamp
	);
	SamplerStateRHI = GetOrCreateSamplerState(SamplerStateInitializer);
}
