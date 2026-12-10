// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RenderGraphFwd.h"

class FRDGBuilder;

namespace PCGDilate
{
	/** Grows valid data (alpha == 1) outward by one texel per iteration into uncovered neighbors. */
	PCGCOMPUTE_API bool AddDilatePass(FRDGBuilder& GraphBuilder, FRDGTextureRef OutputTexture, int32 Iterations);
}
