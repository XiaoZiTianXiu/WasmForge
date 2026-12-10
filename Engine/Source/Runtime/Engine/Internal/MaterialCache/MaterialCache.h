// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RHIShaderPlatform.h"
#include "Misc/Optional.h"
#include "Math/IntPoint.h"

/** Get the width of a tile */
ENGINE_API uint32 GetMaterialCacheTileWidth();

/** Get the border width of a tile */
ENGINE_API uint32 GetMaterialCacheTileBorderWidth();

/** Is object space supported (e.g., cook data) for the given platform? */
ENGINE_API bool IsMaterialCacheSupported(FStaticShaderPlatform Platform);

/** Is object space enabled at runtime? May be toggled. */
ENGINE_API bool IsMaterialCacheEnabled(FStaticShaderPlatform Platform);

/** Get the number of tiles needed to represent a surface */
ENGINE_API FIntPoint GetMaterialCacheTileCount(float TriangleArea, float TexelSize, TOptional<FIntPoint> MaxTileCount = {});
