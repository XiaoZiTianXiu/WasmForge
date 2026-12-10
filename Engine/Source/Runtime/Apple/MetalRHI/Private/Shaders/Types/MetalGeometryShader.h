// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	MetalGeometryShader.h: Metal RHI Geometry Shader Class Definition.
=============================================================================*/

#pragma once

#include "MetalRHIPrivate.h"
#include "Shaders/Types/Templates/MetalBaseShader.h"


//------------------------------------------------------------------------------

#pragma mark - Metal RHI Geometry Shader Class


class FMetalGeometryShader : public TMetalBaseShader<FRHIGeometryShader, SF_Geometry>
{
#if METAL_USE_METAL_SHADER_CONVERTER
public:
    FMetalGeometryShader(FMetalDevice& Device, const FRHICreateShaderDesc& CreateShaderDesc);
    FMetalGeometryShader(FMetalDevice& Device, const FRHICreateShaderDesc& CreateShaderDesc, MTLLibraryPtr InLibrary);
#endif
};
