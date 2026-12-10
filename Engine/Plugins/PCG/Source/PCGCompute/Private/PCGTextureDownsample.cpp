// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PCGTextureDownsample.h"

#include "PCGComputeModule.h"

#include "GlobalShader.h"
#include "PixelShaderUtils.h"
#include "RenderGraphUtils.h"

#define LOCTEXT_NAMESPACE "PCGCompute"

class FPCGTextureDownsamplePS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FPCGTextureDownsamplePS)
	SHADER_USE_PARAMETER_STRUCT(FPCGTextureDownsamplePS, FGlobalShader)

	class FDownsampleTextureArray : SHADER_PERMUTATION_BOOL("PCG_DOWNSAMPLE_TEXTUREARRAY");
	class FDownsampleSRGB : SHADER_PERMUTATION_BOOL("PCG_DOWNSAMPLE_SRGB");
	class FDownsampleMode : SHADER_PERMUTATION_INT("PCG_DOWNSAMPLE_MODE", 4);
	using FPermutationDomain = TShaderPermutationDomain<FDownsampleTextureArray, FDownsampleSRGB, FDownsampleMode>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(FUintVector2, MipOutSize)
		SHADER_PARAMETER(FVector2f, TexelSize)
		SHADER_PARAMETER(uint32, SrcMip)
		SHADER_PARAMETER(uint32, SrcSliceIndex)
		SHADER_PARAMETER_SAMPLER(SamplerState, MipSampler)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D, MipInSRV)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2DArray, MipArrayInSRV)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
};

IMPLEMENT_GLOBAL_SHADER(FPCGTextureDownsamplePS, "/PCGComputeShaders/PCGTexureDownsample.usf", "TextureDownsamplePS", SF_Pixel);

namespace PCGTextureDownsample
{
	// Generates each dest mip by rendering into it as a render target, reading the source mip via the full texture SRV with an explicit LOD.
	// A compute path writing each mip via a UAV image store is unreliable on platforms where binding an individual non-zero mip level as a
	// UAV image is unsupported (OpenGL ES 3.1 / Adreno), where it leaves the coarse mips unwritten. The render-target write works everywhere.
	void DownsampleTexture(FRDGBuilder& GraphBuilder, FParams& InParams)
	{
		FRDGTextureRef Texture = InParams.Texture;
		check(Texture);
		check(InParams.Sampler);

		FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(GMaxRHIShaderPlatform);

		const FRDGTextureDesc& TextureDesc = Texture->Desc;
		const bool bIsArray = InParams.NumSlices > 1;
		const bool bMipsSRGB = EnumHasAnyFlags(TextureDesc.Flags, TexCreate_SRGB);

		FPCGTextureDownsamplePS::FPermutationDomain PermutationVector;
		PermutationVector.Set<FPCGTextureDownsamplePS::FDownsampleTextureArray>(bIsArray);
		PermutationVector.Set<FPCGTextureDownsamplePS::FDownsampleSRGB>(bMipsSRGB);
		PermutationVector.Set<FPCGTextureDownsamplePS::FDownsampleMode>(static_cast<int>(InParams.Mode));
		TShaderMapRef<FPCGTextureDownsamplePS> PixelShader(ShaderMap, PermutationVector);

		// Read the whole mip chain through a single SRV (sampling an explicit LOD), so we never create a single-mip SRV (unsupported on OpenGL).
		FRDGTextureSRVRef SourceSRV = GraphBuilder.CreateSRV(FRDGTextureSRVDesc::Create(Texture));

		for (uint8 MipLevel = 1, MipCount = TextureDesc.NumMips; MipLevel < MipCount; ++MipLevel)
		{
			const FUintVector2 DestTextureSize(
				FMath::Max(TextureDesc.Extent.X >> MipLevel, 1),
				FMath::Max(TextureDesc.Extent.Y >> MipLevel, 1));

			const int32 NumSlices = FMath::Max(1, InParams.NumSlices);
			for (int32 SliceIndex = 0; SliceIndex < NumSlices; ++SliceIndex)
			{
				FPCGTextureDownsamplePS::FParameters* PassParameters = GraphBuilder.AllocParameters<FPCGTextureDownsamplePS::FParameters>();
				PassParameters->MipOutSize = DestTextureSize;
				PassParameters->TexelSize = FVector2f(1.0f / DestTextureSize.X, 1.0f / DestTextureSize.Y);
				PassParameters->SrcMip = MipLevel - 1;
				PassParameters->SrcSliceIndex = SliceIndex;
				PassParameters->MipSampler = InParams.Sampler;

				if (bIsArray)
				{
					PassParameters->MipArrayInSRV = SourceSRV;
					PassParameters->MipInSRV = nullptr;
				}
				else
				{
					PassParameters->MipInSRV = SourceSRV;
					PassParameters->MipArrayInSRV = nullptr;
				}

				const int16 RenderTargetArraySlice = bIsArray ? (int16)SliceIndex : (int16)INDEX_NONE;
				PassParameters->RenderTargets[0] = FRenderTargetBinding(Texture, ERenderTargetLoadAction::ENoAction, MipLevel, RenderTargetArraySlice);

				const FIntRect ViewRect(0, 0, DestTextureSize.X, DestTextureSize.Y);

				FPixelShaderUtils::AddFullscreenPass(
					GraphBuilder,
					ShaderMap,
					RDG_EVENT_NAME("PCGDownsample DstMip=%d Slice=%d", MipLevel, SliceIndex),
					PixelShader,
					PassParameters,
					ViewRect);
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE
