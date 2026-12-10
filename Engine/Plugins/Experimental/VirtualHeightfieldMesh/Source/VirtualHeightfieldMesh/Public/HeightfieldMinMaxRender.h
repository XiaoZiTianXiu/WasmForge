// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/MathFwd.h"

class FRDGBuilder;
class FRDGTexture;
class FRDGTextureUAV;

namespace VirtualHeightfieldMesh
{
	/**
	 * Utility funtion to downsample a height texture and then pack and write the MinMax values to a texel in the destination texture.
	 * SrcTexture is expected to by G16 and DstTexture is expected to be RGBA8 packed as 16 bit min and max split across the 8 bit channels.
	 */
	VIRTUALHEIGHTFIELDMESH_API void DownsampleMinMaxAndCopy(FRDGBuilder& GraphBuilder, FRDGTexture* SrcTexture, FIntPoint SrcSize, FRDGTextureUAV* DstTexture, FIntPoint DstCoord);

	/** Utility function to generate all additional mips from mip0 for a MinMax height texture already packed in RGBA8. */
	VIRTUALHEIGHTFIELDMESH_API void GenerateMinMaxTextureMips(FRDGBuilder& GraphBuilder, FRDGTexture* Texture, FIntPoint SrcSize, int32 NumMips);
};
