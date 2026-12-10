// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*================================================================================
	MeshPaintRendering.h: Mesh texture paint brush rendering
================================================================================*/

#pragma once

#include "CoreMinimal.h"

class FRHICommandList;
class UTextureRenderTarget2D;
class FGraphicsPipelineStateInitializer;
enum EShaderPlatform : uint16;
namespace ERHIFeatureLevel { enum Type : int; }

namespace MeshPaintRendering
{
	/** Batched element parameters for mesh paint shaders */
	struct FMeshPaintShaderParameters
	{

	public:

		// @todo MeshPaint: Should be serialized no?
		UTextureRenderTarget2D* CloneTexture;
		UTextureRenderTarget2D* PaintBrushTexture;

		FMatrix WorldToBrushMatrix;
		FVector2f PaintBrushDirectionVector;

		float BrushRadius;
		float BrushRadialFalloffRange;
		float BrushDepth;
		float BrushDepthFalloffRange;
		float BrushStrength;
		float PaintBrushRotationOffset;
		FLinearColor BrushColor;
		bool RedChannelFlag;
		bool BlueChannelFlag;
		bool GreenChannelFlag;
		bool AlphaChannelFlag;
		bool GenerateMaskFlag;
		bool bRotateBrushTowardsDirection;
		bool bUseFillBucket = false;
	};


	/** Batched element parameters for mesh paint dilation shaders used for seam painting */
	struct FMeshPaintDilateShaderParameters
	{

	public:

		UTextureRenderTarget2D* Texture0;
		UTextureRenderTarget2D* Texture1;
		UTextureRenderTarget2D* Texture2;

		float WidthPixelOffset;
		float HeightPixelOffset;

	};


	/** Binds the mesh paint vertex and pixel shaders to the graphics device */
	void UNREALED_API SetMeshPaintShaders(FRHICommandList& RHICmdList,
											FGraphicsPipelineStateInitializer& GraphicsPSOInit,
											EShaderPlatform InShaderPlatform,
											const FMatrix& InTransform,
											const float InGamma,
											const FMeshPaintShaderParameters& InShaderParams );

	/** Binds the mesh paint dilation vertex and pixel shaders to the graphics device */
	void UNREALED_API SetMeshPaintDilateShaders(FRHICommandList& RHICmdList,
													FGraphicsPipelineStateInitializer& GraphicsPSOInit,
													EShaderPlatform InShaderPlatform,
													const FMatrix& InTransform,
													const float InGamma,
													const FMeshPaintDilateShaderParameters& InShaderParams );

	UE_DEPRECATED(5.9, "Use the EShaderPlatform overload - the FeatureLevel overload will be removed in a future release.")
	void UNREALED_API SetMeshPaintShaders(FRHICommandList& RHICmdList,
											FGraphicsPipelineStateInitializer& GraphicsPSOInit,
											ERHIFeatureLevel::Type InFeatureLevel,
											const FMatrix& InTransform,
											const float InGamma,
											const FMeshPaintShaderParameters& InShaderParams );

	UE_DEPRECATED(5.9, "Use the EShaderPlatform overload - the FeatureLevel overload will be removed in a future release.")
	void UNREALED_API SetMeshPaintDilateShaders(FRHICommandList& RHICmdList,
													FGraphicsPipelineStateInitializer& GraphicsPSOInit,
													ERHIFeatureLevel::Type InFeatureLevel,
													const FMatrix& InTransform,
													const float InGamma,
													const FMeshPaintDilateShaderParameters& InShaderParams );

}
