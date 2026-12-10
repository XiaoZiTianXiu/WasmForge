// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	HairStrandsComposition.h: Hair strands pixel composition implementation.
=============================================================================*/

#pragma once

#include "Containers/ContainersFwd.h"
#include "RenderGraphFwd.h"

class FViewInfo;
struct FSingleLayerWaterPrePassResult;

void RenderHairComposition(
	FRDGBuilder& GraphBuilder,
	const FViewInfo& View,
	FRDGTextureRef SceneColorTexture,
	FRDGTextureRef SceneDepthTexture, 
	FRDGTextureRef VelocityTexture,
	const FSingleLayerWaterPrePassResult* SingleLayerWaterPrePassResult = nullptr);

void RenderHairComposition(
	FRDGBuilder& GraphBuilder, 
	const TArray<FViewInfo>& Views,
	FRDGTextureRef SceneColorTexture,
	FRDGTextureRef SceneDepthTexture,
	FRDGTextureRef VelocityTexture,
	struct FTranslucencyPassResourcesMap& TranslucencyResourceMap,
	const FSingleLayerWaterPrePassResult* SingleLayerWaterPrePassResult = nullptr);

void RenderHairCompositionForSLW(
	FRDGBuilder& GraphBuilder,
	TArrayView<const FViewInfo> Views,
	FRDGTextureRef SLWDepthTexture,
	FRDGTextureRef SceneColorTexture,
	FRDGTextureRef SceneDepthTexture);
