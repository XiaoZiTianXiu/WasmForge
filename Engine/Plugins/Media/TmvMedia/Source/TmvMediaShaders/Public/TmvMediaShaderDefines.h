// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Vector.h"

/**
 * Defines the memory layout of a planar tile buffer.
 * When using tiled memory layout, the size of tiles per plane is defined in
 * FTmvMediaFrameMipInfo::Planes (FTmvMediaFramePlaneInfo).
 * @remark For YUV color components, each plane can have different strides because of chroma subsampling.
 */
struct FTmvMediaShaderTileDesc
{
	/** Offset of each component plane. Includes padding if any. */
	FIntVector4 Offsets;

	/** Stride of each component plane. */
	FIntVector4 Strides;
};
