// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RHIDefinitions.h"

#if RHI_RAYTRACING

#include "SceneExtensions.h"
#include "Nanite/NaniteRayTracing.h"

/**
 * Per scene state of Nanite ray tracing. Nanite::GRayTracingManager is shared by every scene, so anything tied to one scene lives here.
 */
class FNaniteRayTracingSceneExtension : public ISceneExtension
{
	DECLARE_SCENE_EXTENSION(RENDERER_API, FNaniteRayTracingSceneExtension);

public:
	explicit FNaniteRayTracingSceneExtension(FScene& InScene);
	virtual ~FNaniteRayTracingSceneExtension() override;

	static bool ShouldCreateExtension(FScene& InScene);

	virtual ISceneExtensionRenderer* CreateRenderer(FSceneRendererBase& InSceneRenderer, const FEngineShowFlags& EngineShowFlags) override;

private:
	friend class FNaniteRayTracingSceneExtensionRenderer;
};

/**
 * Per render state of Nanite ray tracing.
 * RDG resources can't outlive the graph that created them, and a scene can be rendered several times per frame.
 */
class FNaniteRayTracingSceneExtensionRenderer : public ISceneExtensionRenderer
{
	DECLARE_SCENE_EXTENSION_RENDERER(FNaniteRayTracingSceneExtensionRenderer, FNaniteRayTracingSceneExtension);

public:
	FNaniteRayTracingSceneExtensionRenderer(FSceneRendererBase& InSceneRenderer, FNaniteRayTracingSceneExtension& InSceneExtension);

	// Must be called after the ray tracing scene is updated.
	void UpdateUniformBuffer(FRDGBuilder& GraphBuilder, bool bShouldRenderNanite);

	TRDGUniformBufferRef<FNaniteRayTracingUniformParameters> GetUniformBuffer() const { return UniformBuffer; }

private:
	FNaniteRayTracingSceneExtension& SceneExtension;

	TRDGUniformBufferRef<FNaniteRayTracingUniformParameters> UniformBuffer;
};

#endif // RHI_RAYTRACING
