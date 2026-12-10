// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ScreenPass.h"

struct FLODColorationLegendInputs
{
	FScreenPassRenderTarget OverrideOutput;
	FScreenPassTexture SceneColor;
	TArrayView<const FLinearColor> Colors;

	/** Optional title text displayed above the legend bar. */
	FString Title;
	/** Optional label for the left end of the legend (deficit 0). */
	FString LeftLabel;
	/** Optional label for the right end of the legend (max deficit). */
	FString RightLabel;
};

FScreenPassTexture AddLODColorationLegendPass(FRDGBuilder& GraphBuilder, const FViewInfo& View, const FLODColorationLegendInputs& Inputs);