// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GlobalShader.h"
#include "ShaderParameterStruct.h"

/**
 * Pixel shader that draws an overlay over a base of the same size by a blend mode and an opacity, blending the
 * sRGB-encoded values as image editors do. Inputs and output are linear RGBA with straight alpha.
 */
class FTmvTextureBlendPS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FTmvTextureBlendPS, TMVMEDIASHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FTmvTextureBlendPS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D, BaseTexture)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D, OverlayTexture)
		/** ETmvMediaTranscodeBlendMode. */
		SHADER_PARAMETER(uint32, BlendMode)
		/** Scales the overlay's alpha. */
		SHADER_PARAMETER(float, Opacity)
		/** 1 to keep the base's alpha, so a blend over a transparent base fades back to the plain overlay. */
		SHADER_PARAMETER(uint32, bKeepBaseAlpha)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
};
