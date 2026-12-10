// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "RenderGraphFwd.h"
#include "ScreenPass.h"

class FViewInfo;
class FRHIRayTracingShader;
class FLumenPTFrameTemporaries;

namespace LumenPTVisualize
{
	void PrepareHardwareRayTracing(const FViewInfo& View, TArray<FRHIRayTracingShader*>& OutRayGenShaders);
}

namespace LumenPT
{
	int32 GetVisualizeMode();
	bool ShouldAddVisualizePass(const FSceneViewFamily& ViewFamily);
	bool ShouldAddVisualizePostProcessingPass(const FViewInfo& View, int32 ViewIndex, const TSharedPtr<FLumenPTFrameTemporaries>& FrameTemporaries, bool bOverview);

	FScreenPassTexture AddVisualizePass(
		FRDGBuilder& GraphBuilder,
		const FViewInfo& View,
		int32 ViewIndex,
		FScreenPassTexture SceneColor,
		FScreenPassTexture SceneDepth,
		FScreenPassRenderTarget OverrideOutput,
		const TSharedPtr<FLumenPTFrameTemporaries>& LumenPTFrameTemporaries);
}
