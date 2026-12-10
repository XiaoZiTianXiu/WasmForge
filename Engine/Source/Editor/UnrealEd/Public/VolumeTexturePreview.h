// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*==============================================================================
	VolumeTexturePreview.h: Definitions for previewing 2d textures.
==============================================================================*/

#pragma once

#include "CoreMinimal.h"
#include "BatchedElements.h"

/**
 * Batched element parameters for previewing 3d textures.
 */
class FBatchedElementVolumeTexturePreviewParameters : public FBatchedElementParameters
{
public:
	/** Must be constructed on the game thread */
	UNREALED_API FBatchedElementVolumeTexturePreviewParameters(bool InViewModeAsDepthSlices, float InMipLevel, float InOpacity, bool InShowSlices, const FRotator& InTraceOrientation, bool bInUsePointSampling);

	/** Binds vertex and pixel shaders for this element */
	UNREALED_API virtual void BindShaders(FRHICommandList& RHICmdList, FGraphicsPipelineStateInitializer& GraphicsPSOInit, EShaderPlatform InShaderPlatform, const FMatrix& InTransform, const float InGamma, const FMatrix& ColorWeights, const FTexture* Texture) override;

private:

	/** Whether to render depth slices or trace into the volume */
	bool bViewModeAsDepthSlices;
	
	/** The mip level to visualize */
	float MipLevel;

	float Opacity;

	/** Whether to show each depth slice of the volume */
	 bool bShowSlices;

	/** The orientation when tracing */
	FRotator TraceOrientation;

	/** Whether to use nearest-point sampling when rendering the volume */
	bool bUsePointSampling;

	/** Resource of the editor's bad texture, resolved at construction because loading it on first use must happen on the game thread */
	const FTexture* BadTextureResource = nullptr;
};
