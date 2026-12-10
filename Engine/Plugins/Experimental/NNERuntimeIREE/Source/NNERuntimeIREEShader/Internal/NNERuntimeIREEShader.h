// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#ifdef WITH_NNE_RUNTIME_IREE_SHADER

#include "Shader.h"
#include "ShaderParameters.h"
#include "NNERuntimeIREEShaderType.h"
#include "NNERuntimeIREEShaderShared.h"

class NNERUNTIMEIREESHADER_API FNNERuntimeIREEShader : public FShader
{
	DECLARE_SHADER_TYPE(FNNERuntimeIREEShader, NNERuntimeIREE);

public:
	FNNERuntimeIREEShader() = default;
	FNNERuntimeIREEShader(const FNNERuntimeIREEShaderType::CompiledShaderInitializerType & Initializer);

	MS_ALIGN(SHADER_PARAMETER_STRUCT_ALIGNMENT) struct FParameters
	{
	};
};

#endif // WITH_NNE_RUNTIME_IREE_SHADER