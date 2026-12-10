// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IShaderRuntimeModule.h"
#include "ShaderRuntimeRegistry.h"
#include "Modules/ModuleManager.h"
#include "D3D/ShaderRuntimeD3D.h"

class FShaderRuntimeModule : public IShaderRuntimeModule
{
public:
	FShaderRuntimeModule()
	{
	}

	virtual void StartupModule() override
	{
		RuntimeD3D = MakeUnique<FShaderRuntimeD3D>();

		FShaderRuntimeRegistry& Registry = FShaderRuntimeRegistry::Get();
		Registry.Register(SP_PCD3D_SM6, RuntimeD3D.Get());
	}

	virtual void ShutdownModule() override
	{
		FShaderRuntimeRegistry& Registry = FShaderRuntimeRegistry::Get();
		Registry.Deregister(SP_PCD3D_SM6);
	}

private:
	TUniquePtr<FShaderRuntimeD3D> RuntimeD3D;
};

IMPLEMENT_MODULE(FShaderRuntimeModule, ShaderRuntime);
