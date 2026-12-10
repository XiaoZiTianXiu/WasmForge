// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	MetalGeometryShader.cpp: Metal RHI Geometry Shader Class Implementation.
=============================================================================*/

#include "MetalGeometryShader.h"

//------------------------------------------------------------------------------

#pragma mark - Metal RHI Geometry Shader Class

#if METAL_USE_METAL_SHADER_CONVERTER
FMetalGeometryShader::FMetalGeometryShader(FMetalDevice& MetalDevice, const FRHICreateShaderDesc& CreateShaderDesc) :
	TMetalBaseShader<FRHIGeometryShader, SF_Geometry>(MetalDevice)
{
	FMetalCodeHeader Header;
	Init(CreateShaderDesc, Header, MTLLibraryPtr());
}

FMetalGeometryShader::FMetalGeometryShader(FMetalDevice& MetalDevice, const FRHICreateShaderDesc& CreateShaderDesc, MTLLibraryPtr InLibrary) :
	TMetalBaseShader<FRHIGeometryShader, SF_Geometry>(MetalDevice)
{
	FMetalCodeHeader Header;
	Init(CreateShaderDesc, Header, InLibrary);
}

#endif
