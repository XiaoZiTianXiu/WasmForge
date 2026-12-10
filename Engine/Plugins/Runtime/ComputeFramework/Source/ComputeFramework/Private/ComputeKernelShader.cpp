// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ComputeFramework/ComputeKernelShader.h"

#include "ComputeFramework/ComputeKernelShaderType.h"

IMPLEMENT_SHADER_TYPE(, FComputeKernelShader, TEXT("/Plugin/ComputeFramework/Private/ComputeKernel.usf"), TEXT("__"), SF_Compute)

FComputeKernelShader::FComputeKernelShader(const FComputeKernelShaderType::CompiledShaderInitializerType& Initializer)
	: FShader(Initializer)
{
	const FShaderParametersMetadata& ShaderParametersMetadata = 
		static_cast<const FComputeKernelShaderType::FParameters*>(Initializer.Parameters)->ShaderParamMetadata;

	Bindings.BindForLegacyShaderParameters(
		this, 
		Initializer.PermutationId, 
		Initializer.ParameterMap, 
		ShaderParametersMetadata,
		true
		);
}
