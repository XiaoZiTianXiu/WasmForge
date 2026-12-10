// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	MetalCompiledShaderKey.h: Metal RHI Compiled Shader Key.
=============================================================================*/

#pragma once

#include "HAL/Platform.h"
#include "Templates/TypeHash.h"

struct FMetalCompiledShaderKey
{
	FMetalCompiledShaderKey(uint32 CodeSize, uint32 CodeCRC, bool bIsExtendedBytecode = false, uint64 InLibrarySeed = 0, uint32 InSpecConstHash = 0)
	{
		// Prevent multiple FRHIShaderLibrary from sharing MTLLibrary & MTLFunction by adding the LibrarySeed inside the hash
		Hash = HashCombine(GetTypeHash(CodeSize), GetTypeHash(CodeCRC), (uint32)bIsExtendedBytecode, GetTypeHash(InLibrarySeed), InSpecConstHash);
	}

	friend bool operator ==(const FMetalCompiledShaderKey& A, const FMetalCompiledShaderKey& B)
	{
		return A.Hash == B.Hash;
	}

	friend uint32 GetTypeHash(const FMetalCompiledShaderKey &Key)
	{
		return Key.Hash;
	}

	uint32 Hash;
};
