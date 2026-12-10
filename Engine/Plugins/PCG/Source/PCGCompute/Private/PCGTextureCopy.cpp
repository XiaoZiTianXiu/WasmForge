// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PCGTextureCopy.h"

#include "GlobalShader.h"
#include "PixelShaderUtils.h"
#include "RenderGraphUtils.h"

#include "PCGComputeModule.h"

class FPCGTextureCopyPS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FPCGTextureCopyPS);
	SHADER_USE_PARAMETER_STRUCT(FPCGTextureCopyPS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2DArray, InputTexture)
		SHADER_PARAMETER(uint32, InputSlice)
		SHADER_PARAMETER(uint32, InputMip)
		SHADER_PARAMETER(FIntPoint, InputOffset)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
};

IMPLEMENT_GLOBAL_SHADER(FPCGTextureCopyPS, "/PCGComputeShaders/PCGTextureCopy.usf", "CopyTextureWithSamplingPS", SF_Pixel);

namespace PCGTextureCopy
{
	void AddCopyTextureArraySlicePass(FRDGBuilder& GraphBuilder, const FGlobalShaderMap* ShaderMap, FRDGTextureRef InputTexture, FRDGTextureRef OutputTexture, const FRDGDrawTextureInfo& DrawInfo)
	{
		if (InputTexture == OutputTexture)
		{
			return;
		}

		const FRDGTextureDesc& OutputDesc = OutputTexture->Desc;

		// Always copy via the sampling pixel shader, including when the formats match. A hardware copy (AddCopyTexturePass -> RHICopyTexture)
		// uses glCopyImageSubData on OpenGL, which requires ES 3.2; on an ES 3.1 device that function pointer is null and the call crashes.
		// Point-sampling and writing to the render target is an exact copy for matching formats and works on all platforms.
		const FIntPoint DrawSize = DrawInfo.Size == FIntPoint::ZeroValue ? OutputDesc.Extent : DrawInfo.Size;
		const ERenderTargetLoadAction LoadAction = (DrawInfo.DestPosition == FIntPoint::ZeroValue && DrawSize == OutputDesc.Extent) ? ERenderTargetLoadAction::ENoAction : ERenderTargetLoadAction::ELoad;

		TShaderMapRef<FPCGTextureCopyPS> PixelShader(ShaderMap);

		for (uint32 MipIndex = 0; MipIndex < DrawInfo.NumMips; ++MipIndex)
		{
			const int32 SourceMipIndex = MipIndex + DrawInfo.SourceMipIndex;
			const int32 DestMipIndex   = MipIndex + DrawInfo.DestMipIndex;

			// Bind the full mip chain and select the source mip in-shader via an explicit LOD. A single-mip SRV (CreateForMipLevel) is not
			// reliably supported by the OpenGL RHI (no texture views; the SRV must include the full mip tail), so it would break for SourceMip > 0.
			FRDGTextureSRVRef SourceSRV = GraphBuilder.CreateSRV(FRDGTextureSRVDesc::Create(InputTexture));

			for (uint32 SliceIndex = 0; SliceIndex < DrawInfo.NumSlices; ++SliceIndex)
			{
				const int32 SourceSliceIndex = SliceIndex + DrawInfo.SourceSliceIndex;
				const int32 DestSliceIndex   = SliceIndex + DrawInfo.DestSliceIndex;

				FPCGTextureCopyPS::FParameters* PassParameters = GraphBuilder.AllocParameters<FPCGTextureCopyPS::FParameters>();
				PassParameters->InputTexture = SourceSRV;
				PassParameters->InputSlice = (uint32)SourceSliceIndex;
				PassParameters->InputMip = (uint32)SourceMipIndex;
				PassParameters->InputOffset = DrawInfo.SourcePosition;
				PassParameters->RenderTargets[0] = FRenderTargetBinding(OutputTexture, LoadAction, DestMipIndex, DestSliceIndex);

				const FIntRect ViewRect(DrawInfo.DestPosition, DrawInfo.DestPosition + DrawSize);

				FPixelShaderUtils::AddFullscreenPass(
					GraphBuilder,
					ShaderMap,
					RDG_EVENT_NAME("PCGTextureCopy ([%s, Mip: %d, Slice: %d] -> [%s, Mip: %d, Slice: %d])", InputTexture->Name, SourceMipIndex, SourceSliceIndex, OutputTexture->Name, DestMipIndex, DestSliceIndex),
					PixelShader,
					PassParameters,
					ViewRect);
			}
		}
	}
}
