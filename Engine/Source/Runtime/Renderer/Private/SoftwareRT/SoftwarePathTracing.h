// Copyright Epic Games, Inc. All Rights Reserved.

/*=============================================================================
	SoftwarePathTracing.h: Layer 2 Progressive Compute Software Path Tracer.
	Hooks cleanly in DeferredShadingRenderer when ShowFlag.PathTracing is active
	and HW Ray Tracing PathTracing is not used.
=============================================================================*/

#pragma once

#include "CoreMinimal.h"
#include "RHIShaderPlatform.h"

class FRDGBuilder;
class FScene;
class FViewInfo;
struct FSceneTextures;
struct FLumenSceneFrameTemporaries;

namespace SoftwarePathTracing
{
	/** Returns true when the progressive compute software path tracer should run for View. */
	bool IsEnabled(const FViewInfo& View);

	/** Returns true if SoftwarePathTracing shaders should compile for Platform. */
	bool ShouldCompileShaders(EShaderPlatform Platform);

	/**
	 * Dispatches the progressive compute software path tracer (8x8 threads, <= 8 storage buffers,
	 * <= 2 storage textures), updates RGBA32F accumulation history with camera-motion invalidation,
	 * and writes converged HDR radiance into SceneTextures.Color.Target.
	 */
	void Render(
		FRDGBuilder& GraphBuilder,
		const FScene& Scene,
		const FViewInfo& View,
		const FSceneTextures& SceneTextures,
		const FLumenSceneFrameTemporaries& LumenFrameTemporaries);
}
