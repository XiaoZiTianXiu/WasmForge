// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NNEHlslShadersConvMatmulCS.h"
#include "NNE.h"

namespace UE::NNEHlslShaders::Internal
{
	FIntVector FConvMatmulCS::GetGroupCount(TConstArrayView<uint32> OutputShape)
	{
		constexpr int32 NUM_PIXEL_PER_THREADGROUP = 32 ;
		constexpr int32 NUM_CHANNEL_PER_THREADGROUP = 32 ;

		check(OutputShape.Num() == 4);

		int32 NumBatch = OutputShape[0];
		int32 NumChannel = OutputShape[1];
		int32 NumPixel = OutputShape[2] * OutputShape[3];

		return FIntVector(
			FMath::DivideAndRoundUp(NumPixel, NUM_PIXEL_PER_THREADGROUP),
			FMath::DivideAndRoundUp(NumChannel, NUM_CHANNEL_PER_THREADGROUP),
			NumBatch);
	}

	IMPLEMENT_GLOBAL_SHADER(FConvMatmulCS, "/NNEHlslShaders/NNEHlslShadersConvMatmul.usf", "ConvMatmul", SF_Compute);
} // UE::NNEHlslShaders::Internal