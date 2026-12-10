// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraShaderFileHash.h"
#include "ShaderCore.h"

namespace FNiagaraShaderFileHash
{
	FSHAHash GetShaderFileHash(const TCHAR* VirtualFilePath)
	{
		return ::GetShaderFileHashPlatformInvariant(VirtualFilePath);
	}
}
