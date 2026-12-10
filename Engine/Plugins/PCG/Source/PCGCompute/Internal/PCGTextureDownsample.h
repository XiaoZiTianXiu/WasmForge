// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RHI.h"
#include "RendererInterface.h"

#include "PCGTextureDownsample.generated.h"

UENUM()
enum class EPCGTextureDownsampleMode : uint8
{
	Average = 0,
	Min = 1,
	Max = 2,
	Sum = 3,
};

namespace PCGTextureDownsample
{
	struct FParams
	{
		FRDGTextureRef Texture = nullptr;
		FRHISamplerState* Sampler = nullptr;
		int SliceIndex = 0;
		int NumSlices = 1;
		EPCGTextureDownsampleMode Mode = EPCGTextureDownsampleMode::Average;
	};

	PCGCOMPUTE_API void DownsampleTexture(FRDGBuilder& GraphBuilder, FParams& InParams);
};
