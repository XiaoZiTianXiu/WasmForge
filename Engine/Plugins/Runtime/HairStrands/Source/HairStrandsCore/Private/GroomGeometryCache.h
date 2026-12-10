// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HairStrandsMeshProjection.h"
#include "CachedGeometry.h"

struct FCachedGeometry;
class FGlobalShaderMap;
class FRDGBuilder;
class FGeometryCacheSceneProxy;

void BuildCacheGeometry(
	FRDGBuilder& GraphBuilder,
	FGlobalShaderMap* ShaderMap, 
	const FGeometryCacheSceneProxy* Proxy,
	const bool bOutputTriangleData,
	FCachedGeometry& OutCachedGeometry);