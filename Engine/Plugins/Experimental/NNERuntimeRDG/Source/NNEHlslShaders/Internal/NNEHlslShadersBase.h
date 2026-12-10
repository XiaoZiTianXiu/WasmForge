// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GlobalShader.h"

namespace UE::NNEHlslShaders::Internal
{
	class FHlslShaderBase : public FGlobalShader
	{
	public:

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters);

		FHlslShaderBase() {}
		FHlslShaderBase(const ShaderMetaType::CompiledShaderInitializerType& initType) : FGlobalShader(initType) {}
	};
	
} // UE::NNEHlslShaders::Internal