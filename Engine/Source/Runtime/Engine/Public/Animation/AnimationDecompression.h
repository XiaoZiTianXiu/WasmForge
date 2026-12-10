// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

struct FCompactPose;
struct FCompressedAnimSequence;
struct FAnimExtractContext;
struct FAnimSequenceDecompressionContext;
struct FRootMotionReset;

namespace UE::Anim::Decompression
{
	ENGINE_API void DecompressPose(FCompactPose& OutPose,
				const FCompressedAnimSequence& CompressedData,
				const FAnimExtractContext& ExtractionContext,
				FAnimSequenceDecompressionContext& DecompressionContext,
				const TArray<FTransform>& RetargetTransforms,
				const FRootMotionReset& RootMotionReset);
	
	ENGINE_API void DecompressPose(FCompactPose& OutPose, 
				const FCompressedAnimSequence& CompressedData,
				const FAnimExtractContext& ExtractionContext,
				FAnimSequenceDecompressionContext& DecompressionContext,
				FName RetargetSource,
				const FRootMotionReset& RootMotionReset);
}