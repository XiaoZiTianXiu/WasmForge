// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NNEHlslShadersConvWinogradWeightsCS.h"
#include "NNE.h"

namespace UE::NNEHlslShaders::Internal
{
	void FConvWinogradWeightsCS::ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE_X"), FConvWinogradWeightsConstants::THREADGROUP_SIZE_X);
	}

	IMPLEMENT_GLOBAL_SHADER(FConvWinogradWeightsCS, "/NNEHlslShaders/NNEHlslShadersConvWinogradWeights.usf", "ConvWinogradWeights", SF_Compute);
} // UE::NNEHlslShaders::Internal