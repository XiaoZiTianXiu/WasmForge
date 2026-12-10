// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HAL/Platform.h"
#include "Templates/RefCounting.h"

#define UE_API SHADERCOMPILERCOMMON_API

struct FDllHandle : public FRefCountedObject
{
private:
	void* Handle = nullptr;

public:
	FDllHandle(const TCHAR* InFilename);
	virtual ~FDllHandle();
};

class FDxcModuleWrapper
{
private:
	uint32 ModuleVersionHash = 0;
	/** This wrapper's references to the shared library handles; the libraries stay loaded while any wrapper holds them. */
	TRefCountPtr<FDllHandle> DxilHandle;
	TRefCountPtr<FDllHandle> DxcHandle;
protected:
	FORCEINLINE uint32 GetModuleVersionHash() const
	{
		return ModuleVersionHash;
	}
public:
	UE_API FDxcModuleWrapper();
	UE_API virtual ~FDxcModuleWrapper();
};

class FShaderConductorModuleWrapper : private FDxcModuleWrapper
{
private:
	uint32 ModuleVersionHash = 0;
	/** This wrapper's reference to the shared ShaderConductor library handle. */
	TRefCountPtr<FDllHandle> ShaderConductorHandle;
protected:
	FORCEINLINE uint32 GetModuleVersionHash() const
	{
		return ModuleVersionHash;
	}
public:
	UE_API FShaderConductorModuleWrapper();
	UE_API virtual ~FShaderConductorModuleWrapper();
};

#undef UE_API
