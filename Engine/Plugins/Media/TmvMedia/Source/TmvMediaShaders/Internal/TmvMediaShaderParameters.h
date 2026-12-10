// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Matrix.h"
#include "ShaderParameterStruct.h"

/**
 * Definition of the common parameters for color management in the sample conversion shaders. 
 */
BEGIN_SHADER_PARAMETER_STRUCT(FTmvMediaShaderColorParameters, )
	SHADER_PARAMETER(uint32, bApplyColorTransform)
	SHADER_PARAMETER(uint32, EOTF)
	SHADER_PARAMETER(FMatrix44f, ColorSpaceMatrix)
	SHADER_PARAMETER(uint32, bConvertYUV)
	SHADER_PARAMETER(FMatrix44f, YUVMatrix)
	SHADER_PARAMETER(float, AlphaScale)
	SHADER_PARAMETER(FVector4f, MipTint)
	SHADER_PARAMETER(FVector4f, TileBorder)
END_SHADER_PARAMETER_STRUCT()
