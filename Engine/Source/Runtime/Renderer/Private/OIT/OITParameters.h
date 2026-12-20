// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RendererInterface.h"
#include "ShaderParameters.h"
#include "RenderGraphResources.h"

// Uniform buffer used for translucent material shader
BEGIN_SHADER_PARAMETER_STRUCT(FOITBasePassUniformParameters, )
	SHADER_PARAMETER(uint32, bOITEnable)
	SHADER_PARAMETER(uint32, OITMethod)
	SHADER_PARAMETER(uint32, MaxSideSamplePerPixel)
	SHADER_PARAMETER(uint32, MaxSamplePerPixel)
	SHADER_PARAMETER(float, TransmittanceThreshold)
	SHADER_PARAMETER(FIntPoint, OITBufferExtent)
	SHADER_PARAMETER(uint32, OITMaxNodes)
	SHADER_PARAMETER_RDG_TEXTURE_UAV(RasterizerOrderedTexture2D<uint>, OutOITSampleCount)
	SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<uint>, OutOITSampleData)
	SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, OutOITHeadPointer)
	SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, OutOITNodeCounter)
	SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint4>, OutOITNodeBuffer)
END_SHADER_PARAMETER_STRUCT()

class FViewInfo;
struct FOITData;

namespace OIT
{
	void SetOITParameters(FRDGBuilder& GraphBuilder, const FViewInfo& View, FOITBasePassUniformParameters& OutOIT, const FOITData& InOITData);
}