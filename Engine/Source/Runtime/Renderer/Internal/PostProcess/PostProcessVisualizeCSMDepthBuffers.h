// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "RHI.h"
#include "RenderTargetPool.h"
#include "ScreenPass.h"
#include "SceneView.h"
#include "DebugViewModeHelpers.h"

class FViewInfo;
struct FSortedShadowMapAtlas;

struct FVisualizeCSMDepthBufferTile
{
	TRefCountPtr<IPooledRenderTarget> DepthTarget;  // atlas this cascade lives in
	FIntRect                          AtlasSubRect;  // pixel rect within the atlas
	FString                           Label;
	int32                             SortKey = 0;   // cascade index; INT32_MAX for far shadow
};

#if WITH_DEBUG_VIEW_MODES
bool IsVisualizeCSMDepthBuffersEnabled(EShaderPlatform Platform);

TArray<FVisualizeCSMDepthBufferTile> CollectVisualizeCSMDepthBufferTiles(TArrayView<const FSortedShadowMapAtlas> ShadowMapAtlases);

// Renders on screen tiles showing the contents of the different CSM shadow depth buffers (including far shadow)
FScreenPassTexture AddVisualizeCSMDepthBuffersPass(
	FRDGBuilder& GraphBuilder,
	const FViewInfo& View,
	FScreenPassTexture                              SceneColor,
	TArrayView<const FVisualizeCSMDepthBufferTile>  Tiles);
#else
inline bool IsVisualizeCSMDepthBuffersEnabled(EShaderPlatform) { return false; }
inline TArray<FVisualizeCSMDepthBufferTile> CollectVisualizeCSMDepthBufferTiles(TArrayView<const FSortedShadowMapAtlas>) { return {}; }
inline FScreenPassTexture AddVisualizeCSMDepthBuffersPass(FRDGBuilder&, const FViewInfo&, FScreenPassTexture SceneColor, TArrayView<const FVisualizeCSMDepthBufferTile>) { return SceneColor; }
#endif // WITH_DEBUG_VIEW_MODES

inline bool ShouldVisualizeCSMDepthBuffers(const FSceneView& View)
{
	return IsVisualizeCSMDepthBuffersEnabled(View.GetShaderPlatform()) && View.Family->EngineShowFlags.DynamicShadows;
}
