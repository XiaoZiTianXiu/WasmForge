// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RHIShaderPlatform.h"

class IShaderRuntime;

class FShaderRuntimeRegistry
{
public:
	/** Get the instance */
	SHADERRUNTIME_API static FShaderRuntimeRegistry& Get();
	
	/** Debug dump to console */
	SHADERRUNTIME_API void Dump(bool bDetailed);
	
	/** Register a new platform runtime */
	void Register(EShaderPlatform Platform, IShaderRuntime* Runtime)
	{
		check(!Runtimes.Contains(Platform));
		Runtimes.Add(Platform, Runtime);
	}
	
	/** Remove a platform runtime */
	void Deregister(EShaderPlatform Platform)
	{
		check(Runtimes.Contains(Platform));
		Runtimes.Remove(Platform);
	}
	
	/** Get the runtime associated with the platform, may be nullptr */
	IShaderRuntime* GetRuntime(EShaderPlatform Platform)
	{
		if (auto It = Runtimes.Find(Platform))
		{
			return *It;
		}
		
		return nullptr;
	}
	
	/** Get the runtime associated with the platform */
	IShaderRuntime* GetRuntimeChecked(EShaderPlatform Platform)
	{
		IShaderRuntime* Runtime = GetRuntime(Platform);
		checkf(Runtime, TEXT("Failed to find shader platform runtime"));
		return Runtime;
	}
	
private:
	/** All runtimes */
	TMap<EShaderPlatform, IShaderRuntime*> Runtimes;
};
