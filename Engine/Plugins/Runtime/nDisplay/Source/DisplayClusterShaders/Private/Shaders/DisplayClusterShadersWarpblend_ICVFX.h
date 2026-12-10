// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RHI.h"
#include "RHICommandList.h"

class FDisplayClusterShaderParameters_ICVFX;
struct FDisplayClusterShaderParameters_WarpBlend;

#define MAX_INNER_CAMERAS_AMOUNT 10

class FDisplayClusterShadersWarpblend_ICVFX
{
public:
	static bool RenderWarpBlend_ICVFX(FRHICommandListImmediate& RHICmdList, const FDisplayClusterShaderParameters_WarpBlend& InWarpBlendParameters, const FDisplayClusterShaderParameters_ICVFX& InICVFXParameters);
};
