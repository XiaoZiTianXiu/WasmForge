// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class FSceneViewFamily;
class FViewFamilyInfo;
class FViewInfo;
class FRHIRayTracingShader;
class FLumenPTFrameTemporaries;
class FRDGBuilder;
struct FSceneTextures;
struct FScreenMessageWriter;
enum EShaderPlatform : uint16;

namespace LumenPT
{
	bool IsEnabled(const FSceneViewFamily& ViewFamily);
	bool IsEnabledInProject(EShaderPlatform ShaderPlatform);

	bool IsEnabledForDirectLighting(const FSceneViewFamily& ViewFamily);
	bool IsEnabledForIndirectLighting(const FSceneViewFamily& ViewFamily);

	bool UseAsyncCompute(const FViewFamilyInfo& ViewFamily);
	bool IsUsingRayTracingLightingGrid(const FViewInfo& View);
	bool IsUsingClosestHZB(const FSceneViewFamily& ViewFamily);

	bool WriteWarnings(const FSceneViewFamily& ViewFamily, FScreenMessageWriter* Writer);

	void PrepareHardwareRayTracing(const FViewInfo& View, TArray<FRHIRayTracingShader*>& OutRayGenShaders);

	TSharedPtr<FLumenPTFrameTemporaries> InitFrameTemporaries(FRDGBuilder& GraphBuilder, TArrayView<FViewInfo> Views, const FSceneTextures& SceneTextures);
}
