// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GlobalShader.h"
#include "ShaderParameterUtils.h"
#include "ShaderParameterStruct.h"
#include "TmvMediaShaderParameters.h"

/**
 * Pixel shader swizzle multi-component planar texture buffer into a packed RGBA texture.
 */
class FTmvTextureBufferSwizzlePS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FTmvTextureBufferSwizzlePS, TMVMEDIASHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FTmvTextureBufferSwizzlePS, FGlobalShader);

	/** Defines the number of components in the input buffer */
	class FNumComponents : SHADER_PERMUTATION_INT("PERMUTATION_CHANNELS", 4);
	using FPermutationDomain = TShaderPermutationDomain<FNumComponents>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_SRV(Texture2D, InPlaneTexture0)
		SHADER_PARAMETER_SRV(Texture2D, InPlaneTexture1)
		SHADER_PARAMETER_SRV(Texture2D, InPlaneTexture2)
		SHADER_PARAMETER_SRV(Texture2D, InPlaneTexture3)
		SHADER_PARAMETER_SAMPLER(SamplerState, InPlaneTextureSampler)
		// Tile-border overlay (driven by TmvConverter.TileBorderOpacity).
		SHADER_PARAMETER(FIntPoint, TileSize)
		SHADER_PARAMETER(FIntPoint, DestTextureSize)
		SHADER_PARAMETER(int32, TileBorderThickness)
		SHADER_PARAMETER_STRUCT_INCLUDE(FTmvMediaShaderColorParameters, ColorParams)
	END_SHADER_PARAMETER_STRUCT()
};