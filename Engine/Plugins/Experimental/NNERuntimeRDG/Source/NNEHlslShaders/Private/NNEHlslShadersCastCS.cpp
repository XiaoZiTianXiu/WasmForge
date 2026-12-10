// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NNEHlslShadersCastCS.h"

#include "NNE.h"
#include "NNEHlslShadersTypeHelper.h"
#include "ShaderCompilerCore.h"

namespace UE::NNEHlslShaders::Internal
{
	bool TCastCS::ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		if (!FHlslShaderBase::ShouldCompilePermutation(Parameters))
		{
			return false;
		}

		static TArray<ENNEShaderDataType> SupportedTypes =
		{
			ENNEShaderDataType::FLOAT16,
			ENNEShaderDataType::FLOAT32,
			ENNEShaderDataType::INT32
		};

		FPermutationDomain PermutationVector(Parameters.PermutationId);
		ENNEShaderDataType InputType = PermutationVector.Get<TCastCS::FInputType>();
		ENNEShaderDataType OutputType = PermutationVector.Get<TCastCS::FOutputType>();

		return SupportedTypes.Contains(InputType) && SupportedTypes.Contains(OutputType);
	}

	void TCastCS::ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(InParameters, OutEnvironment);

		OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE_X"), FCastConstants::NUM_GROUP_THREADS);

		FPermutationDomain PermutationVector(InParameters.PermutationId);
		ENNEShaderDataType InputType = PermutationVector.Get<TCastCS::FInputType>();
		ENNEShaderDataType OutputType = PermutationVector.Get<TCastCS::FOutputType>();
		OutEnvironment.SetDefine(TEXT("INPUT_TYPE"),  ShaderDataTypeToName(InputType));
		OutEnvironment.SetDefine(TEXT("OUTPUT_TYPE"), ShaderDataTypeToName(OutputType));

		OutEnvironment.CompilerFlags.Add(CFLAG_AllowRealTypes);
	}

	IMPLEMENT_GLOBAL_SHADER(TCastCS, "/NNEHlslShaders/NNEHlslShadersCast.usf", "Cast", SF_Compute);
} // UE::NNEHlslShaders::Internal
