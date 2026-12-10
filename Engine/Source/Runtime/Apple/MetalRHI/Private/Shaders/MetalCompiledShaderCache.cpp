// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	MetalCompiledShaderCache.cpp: Metal RHI Compiled Shader Cache.
=============================================================================*/

#include "MetalCompiledShaderCache.h"
#include "MetalCompiledShaderKey.h"
#include "MetalCompiledShaderCache.h"

FMetalCompiledShaderCache& GetMetalCompiledShaderCache()
{
	static FMetalCompiledShaderCache CompiledShaderCache;
	return CompiledShaderCache;
}
