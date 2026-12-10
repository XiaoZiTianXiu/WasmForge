// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GlobalShader.h"
#include "ShaderParameterStruct.h"

/**
 * Pixel shader that draws a cropped, scaled, flipped and rotated picture over a flat background, one canvas pixel
 * per invocation. Output is linear RGBA with straight alpha.
 */
class FTmvTextureTransformPS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FTmvTextureTransformPS, TMVMEDIASHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FTmvTextureTransformPS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D, InTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, InTextureSampler)
		/** Source size in pixels (mip 0). */
		SHADER_PARAMETER(FVector2f, SourceSize)
		/** Kept region: origin (xy) and size (zw), in source pixels. */
		SHADER_PARAMETER(FVector4f, CropRect)
		SHADER_PARAMETER(FVector2f, LayerSize)
		/** Rotated layer's bounding box: size (xy) and its top-left on the canvas (zw). */
		SHADER_PARAMETER(FVector4f, Box)
		/** Sine and cosine of the clockwise rotation. */
		SHADER_PARAMETER(FVector2f, RotationSinCos)
		/** 1 or 0 per axis. */
		SHADER_PARAMETER(FVector2f, Flip)
		/** Linear background colour, straight alpha. */
		SHADER_PARAMETER(FVector4f, BackgroundColor)
		SHADER_PARAMETER(float, MaxSourceMip)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
};
