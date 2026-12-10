// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RenderGraphUtils.h"

class FGlobalShaderMap;

namespace PCGTextureCopy
{
	/** Copies one or more slices from a source texture array to a target texture array. */
	UE_EXPERIMENTAL(6.0, "This may be removed in the future.")
	PCGCOMPUTE_API void AddCopyTextureArraySlicePass(FRDGBuilder& GraphBuilder, const FGlobalShaderMap* ShaderMap, FRDGTextureRef InputTexture, FRDGTextureRef OutputTexture, const FRDGDrawTextureInfo& DrawInfo);
}
