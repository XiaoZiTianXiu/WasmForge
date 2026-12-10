// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "RenderGraphFwd.h"

class FSceneViewFamily;
class FViewInfo;
class FRHIRayTracingShader;
class FLumenPTViewContext;

namespace LumenPTWorldCache
{
	bool IsEnabled(const FSceneViewFamily& ViewFamily);

	void PrepareHardwareRayTracing(const FViewInfo& View, TArray<FRHIRayTracingShader*>& OutRayGenShaders);

	void InitFrameTemporaries(
		FRDGBuilder& GraphBuilder,
		FViewInfo& View,
		FLumenPTViewContext& ViewContext,
		ERDGPassFlags ComputePassFlags);

	void Update(
		FRDGBuilder& GraphBuilder,
		FViewInfo& View,
		FLumenPTViewContext& ViewContext,
		ERDGPassFlags ComputePassFlags);
}