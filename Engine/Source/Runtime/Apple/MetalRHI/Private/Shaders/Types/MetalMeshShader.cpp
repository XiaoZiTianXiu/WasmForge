// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	MetalMeshShader.cpp: Metal RHI Mesh Shader Class Implementation.
=============================================================================*/

#include "MetalMeshShader.h"

//------------------------------------------------------------------------------

#pragma mark - Metal RHI Mesh Shader Class

#if PLATFORM_SUPPORTS_MESH_SHADERS
FMetalMeshShader::FMetalMeshShader(FMetalDevice& MetalDevice, const FRHICreateShaderDesc& CreateShaderDesc)
	: TMetalBaseShader<FRHIMeshShader, SF_Mesh>(MetalDevice)
{
	FMetalCodeHeader Header;
	Init(CreateShaderDesc, Header, MTLLibraryPtr());
}

FMetalMeshShader::FMetalMeshShader(FMetalDevice& MetalDevice, const FRHICreateShaderDesc& CreateShaderDesc, MTLLibraryPtr InLibrary)
	: TMetalBaseShader<FRHIMeshShader, SF_Mesh>(MetalDevice)
{
	FMetalCodeHeader Header;
	Init(CreateShaderDesc, Header, InLibrary);
}

#endif
