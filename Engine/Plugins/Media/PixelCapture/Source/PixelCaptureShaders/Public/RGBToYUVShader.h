// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RHI.h"
#include "RHIResources.h"
#include "RHICommandList.h"
#include "RHIStaticStates.h"

#define UE_API PIXELCAPTURESHADERS_API

struct FRGBToYUVShaderParameters
{
	FTextureRHIRef SourceTexture;

	FIntPoint DestPlaneYDimensions;
	FIntPoint DestPlaneUVDimensions;

	FUnorderedAccessViewRHIRef DestPlaneY;
	FUnorderedAccessViewRHIRef DestPlaneU;
	FUnorderedAccessViewRHIRef DestPlaneV;
};

class FRGBToYUVShader
{
public:
	static UE_API void Dispatch(FRHICommandListImmediate& RHICmdList, const FRGBToYUVShaderParameters& InParameters);
};

#undef UE_API
