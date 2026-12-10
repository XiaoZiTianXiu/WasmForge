// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RenderGraphFwd.h"
#include "SceneTexturesConfig.h"
#include "ScreenPass.h"
#include "ShaderParameterMacros.h"

struct FMegaLightsFrameTemporaries;

namespace MegaLights
{
	FScreenPassTexture AddVisualizePass(
		FRDGBuilder& GraphBuilder,
		const FViewInfo& View,
		int32 ViewIndex,
		FScreenPassTexture SceneColor,
		FScreenPassTexture SceneDepth,
		FScreenPassRenderTarget OverrideOutput,
		const TSharedPtr<FMegaLightsFrameTemporaries>& MegaLightsFrameTemporaries);
}