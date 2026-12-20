// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NNEHlslShadersCumSumCS.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "NNE.h"
#include "RenderGraphBuilder.h"

namespace UE::NNEHlslShaders::Internal
{
	void TInitCumSumCS::ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(InParameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("INIT_THREADGROUP_SIZE"), FCumSumConstants::INIT_THREADGROUP_SIZE);
		OutEnvironment.SetDefine(TEXT("INIT_SHADER"), 1);
	}

	void TCumSumCS::ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(InParameters, OutEnvironment);

		OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE"), FCumSumConstants::THREADGROUP_SIZE);
		OutEnvironment.SetDefine(TEXT("VALUES_PER_THREAD"), FCumSumConstants::VALUES_PER_THREAD);

		FPermutationDomain PermutationVector(InParameters.PermutationId);
	}

	bool TCumSumExtractPartialsCS::ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return FHlslShaderBase::ShouldCompilePermutation(Parameters)
			&& IsWebGPUShaderPlatform(Parameters.Platform);
	}

	void TCumSumExtractPartialsCS::ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(InParameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("EXTRACT_THREADGROUP_SIZE"), FCumSumConstants::EXTRACT_THREADGROUP_SIZE);
		OutEnvironment.SetDefine(TEXT("EXTRACT_PARTIALS_SHADER"), 1);
	}

	bool TCumSumScanPartialsCS::ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return FHlslShaderBase::ShouldCompilePermutation(Parameters)
			&& IsWebGPUShaderPlatform(Parameters.Platform);
	}

	void TCumSumScanPartialsCS::ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(InParameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE"), FCumSumConstants::THREADGROUP_SIZE);
		OutEnvironment.SetDefine(TEXT("VALUES_PER_THREAD"), FCumSumConstants::VALUES_PER_THREAD);
		OutEnvironment.SetDefine(TEXT("SCAN_PARTIALS_SHADER"), 1);
	}

	bool TCumSumAddPartialsCS::ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return FHlslShaderBase::ShouldCompilePermutation(Parameters)
			&& IsWebGPUShaderPlatform(Parameters.Platform);
	}

	void TCumSumAddPartialsCS::ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(InParameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE"), FCumSumConstants::THREADGROUP_SIZE);
		OutEnvironment.SetDefine(TEXT("VALUES_PER_THREAD"), FCumSumConstants::VALUES_PER_THREAD);
		OutEnvironment.SetDefine(TEXT("ADD_PARTIALS_SHADER"), 1);
	}

	IMPLEMENT_GLOBAL_SHADER(TInitCumSumCS, "/NNEHlslShaders/NNEHlslShadersCumSum.usf", "InitCumSum", SF_Compute);
	IMPLEMENT_GLOBAL_SHADER(TCumSumCS, "/NNEHlslShaders/NNEHlslShadersCumSum.usf", "CumSum", SF_Compute);
	IMPLEMENT_GLOBAL_SHADER(TCumSumExtractPartialsCS, "/NNEHlslShaders/NNEHlslShadersCumSum.usf", "CumSumExtractPartials", SF_Compute);
	IMPLEMENT_GLOBAL_SHADER(TCumSumScanPartialsCS, "/NNEHlslShaders/NNEHlslShadersCumSum.usf", "CumSumScanPartials", SF_Compute);
	IMPLEMENT_GLOBAL_SHADER(TCumSumAddPartialsCS, "/NNEHlslShaders/NNEHlslShadersCumSum.usf", "CumSumAddPartials", SF_Compute);
} // UE::NNEHlslShaders::Internal
