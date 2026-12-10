// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IShaderRuntime.h"
#include "ShaderRuntimeGroupCompressionDXIL.h"
#include "D3D/ShaderRuntimeMaterializerDXIL.h"

class FShaderRuntimeD3D final : public IShaderRuntime
{
public:
	FShaderRuntimeD3D()
	{
		
	}
	
	virtual IShaderRuntimeMaterializer* GetMaterializer() override
	{ 
		return &Materializer;
	}

	virtual IShaderRuntimeGroupCompression* GetGroupCompression() override
	{
		return &GroupCompression;
	}

private:
	FShaderRuntimeMaterializerDXIL Materializer;
	FShaderRuntimeGroupCompressionDXIL GroupCompression;
};
