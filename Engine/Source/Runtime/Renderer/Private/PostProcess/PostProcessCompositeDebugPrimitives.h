// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "PostProcess/PostProcessCompositePrimitivesCommon.h"

class FVirtualShadowMapArray;

#if UE_ENABLE_DEBUG_DRAWING
FScreenPassTexture AddDebugPrimitivePass(FRDGBuilder& GraphBuilder, const FViewInfo& View, int32 ViewIndex, FSceneUniformBuffer& SceneUniformBuffer, FVirtualShadowMapArray* VirtualShadowMapArray, const FCompositePrimitiveInputs& Inputs);
#endif

bool IsDebugPrimitivePassEnabled(const FViewInfo& View);
