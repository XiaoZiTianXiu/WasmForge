// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RenderGraph.h"
#include "ScreenSpaceDenoise.h"
#include "IndirectLightRendering.h"
#include "ScreenSpaceRayTracing.h"

class FViewInfo;

#define SSR_TILE_SIZE_XY (8U)

struct FScreenSpaceReflectionTileClassification
{
	FTiledReflection TiledReflection = FTiledReflection{ nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, SSR_TILE_SIZE_XY};
	FRDGBufferRef TileMaskBuffer = nullptr;
	FIntPoint TiledViewRes = FIntPoint{ 0, 0 };
};

bool IsDefaultSSRTileEnabled(const FViewInfo& View);
bool ShouldVisualizeTiledScreenSpaceReflection();

FScreenSpaceReflectionTileClassification ClassifySSRTiles(
	FRDGBuilder& GraphBuilder, 
	const FViewInfo& View, 
	const FSceneTextures& SceneTextures, 
	const FRDGTextureRef& DepthPrepassTexture);
