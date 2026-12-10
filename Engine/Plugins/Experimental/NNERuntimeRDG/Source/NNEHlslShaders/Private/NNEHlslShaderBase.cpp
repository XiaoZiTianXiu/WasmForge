// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NNEHlslShadersBase.h"
#include "DataDrivenShaderPlatformInfo.h"

namespace UE::NNEHlslShaders::Internal
{
	bool FHlslShaderBase::ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return FDataDrivenShaderPlatformInfo::GetSupportsNNEShaders(Parameters.Platform);
	}
	
} // UE::NNEHlslShaders::Internal