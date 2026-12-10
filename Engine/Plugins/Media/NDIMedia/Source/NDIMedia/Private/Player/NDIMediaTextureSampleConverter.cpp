// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NDIMediaTextureSampleConverter.h"

#include "MediaShaders.h"
#include "NDIMediaShaders.h"
#include "NDIMediaTextureSample.h"
#include "PipelineStateCache.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "RHIStaticStates.h"
#include "Stats/Stats.h"

DECLARE_CYCLE_STAT(TEXT("NDIMedia Converter Convert"), STAT_NDIMedia_ConverterConvert, STATGROUP_Media);
DECLARE_CYCLE_STAT(TEXT("NDIMedia Converter Update Input Textures"), STAT_NDIMedia_ConverterUpdateInputTextures, STATGROUP_Media);

namespace UE::NDIMediaTextureSampleConverter
{
	// Reference FMediaTextureResource::GetColorSpaceConversionMatrixForSample.
	FMatrix44f GetColorSpaceConversionMatrixForSample(const TSharedPtr<FNDIMediaTextureSample>& InSample)
	{
		FMatrix44f OutColorSpaceMatrix;
		
		const UE::Color::FColorSpace& Working = UE::Color::FColorSpace::GetWorking();

		if (InSample->GetMediaTextureSampleColorConverter())
		{
			OutColorSpaceMatrix = FMatrix44f::Identity;
		}
		else
		{
			OutColorSpaceMatrix = UE::Color::Transpose<float>(UE::Color::FColorSpaceTransform(InSample->GetSourceColorSpace(), Working, InSample->GetChromaticAdapationMethod()));
		}
	
		const float NormalizationFactor = InSample->GetHDRNitsNormalizationFactor();
		if (NormalizationFactor != 1.0f)
		{
			OutColorSpaceMatrix = OutColorSpaceMatrix.ApplyScale(NormalizationFactor);
		}

		return OutColorSpaceMatrix;
	}
}

void FNDIMediaTextureSampleConverter::Setup(const TSharedPtr<FNDIMediaTextureSample>& InSample)
{
	SampleWeak = InSample;
}

uint32 FNDIMediaTextureSampleConverter::GetConverterInfoFlags() const
{
	return ConverterInfoFlags_Default;
}

// Reference: FMediaTextureResource::ConvertTextureToOutput
bool FNDIMediaTextureSampleConverter::Convert(FRHICommandListImmediate& InRHICmdList, FTextureRHIRef& InDstTexture, const FConversionHints& InHints)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FNDIMediaTextureSampleConverter::Convert);
	SCOPE_CYCLE_COUNTER(STAT_NDIMedia_ConverterConvert);

	TSharedPtr<FNDIMediaTextureSample> Sample = SampleWeak.Pin();
	if (!Sample || !Sample->GetBuffer())
	{
		return false;
	}

	if (!UpdateInputTextures(InRHICmdList, Sample))
	{
		return false;
	}
	
	// A field is stretched to the output height with bilinear filtering and moved by a quarter of a buffer row, so that each
	// of its rows lands on the output row it came from (field 0 on the even rows, field 1 on the odd rows) and the rows in
	// between are interpolated.
	const FIntPoint BufferSize = Sample->GetBufferDim();
	float RowOffset = 0.f;
	if (Sample->FieldLayout == FNDIMediaTextureSample::EFieldLayout::Field0)
	{
		RowOffset = 0.25f;
	}
	else if (Sample->FieldLayout == FNDIMediaTextureSample::EFieldLayout::Field1)
	{
		RowOffset = -0.25f;
	}
	const float FieldVOffset = RowOffset / BufferSize.Y;

	// The RGBA conversion samples bilinearly, so it stretches the field itself. The others read whole texels: they convert
	// the field at its own size, and a second pass stretches it.
	if (Sample->FieldLayout != FNDIMediaTextureSample::EFieldLayout::Progressive && Sample->CustomConversionMode != FNDIMediaTextureSample::ECustomConversionMode::RGBA8)
	{
		if (!FieldTexture.IsValid() || FieldTexture->GetSizeXY() != BufferSize)
		{
			// Float, so HDR values and alpha survive until the stretch.
			const FRHITextureCreateDesc CreateDesc = FRHITextureCreateDesc::Create2D(TEXT("NDIMediaReceiverFieldTexture"))
				.SetExtent(BufferSize)
				.SetFormat(PF_FloatRGBA)
				.SetNumMips(1)
				.SetFlags(ETextureCreateFlags::RenderTargetable | ETextureCreateFlags::ShaderResource);
			FieldTexture = InRHICmdList.CreateTexture(CreateDesc);
		}

		// The stretch decodes the field, so that its rows are interpolated between encoded values, as for RGB formats.
		if (!DrawConversion(InRHICmdList, Sample, FieldTexture, 0.f, true))
		{
			return false;
		}
		DrawFieldStretch(InRHICmdList, Sample, FieldTexture, InDstTexture, FieldVOffset);
		return true;
	}

	if (Sample->FieldLayout == FNDIMediaTextureSample::EFieldLayout::Progressive)
	{
		FieldTexture.SafeRelease();
	}
	return DrawConversion(InRHICmdList, Sample, InDstTexture, FieldVOffset, false);
}

bool FNDIMediaTextureSampleConverter::DrawConversion(FRHICommandListImmediate& InRHICmdList, const TSharedPtr<FNDIMediaTextureSample>& InSample, const FTextureRHIRef& InTarget, float InVOffset, bool bInEncodedOnly)
{
	const UE::Color::EEncoding Encoding = bInEncodedOnly ? UE::Color::EEncoding::Linear : InSample->GetEncodingType();
	const FMatrix44f ColorSpaceMatrix = bInEncodedOnly ? FMatrix44f::Identity : UE::NDIMediaTextureSampleConverter::GetColorSpaceConversionMatrixForSample(InSample);
	const MediaShaders::EToneMapMethod ToneMapMethod = bInEncodedOnly ? MediaShaders::EToneMapMethod::None : InSample->GetToneMapMethod();

	// The shaders read the buffer at its own size, which for a field is half the height of the output.
	const FIntPoint BufferSize = InSample->GetBufferDim();
	const FNDIMediaTextureSample::ECustomConversionMode ConversionMode = InSample->CustomConversionMode;

	// Draw full size quad into render target
	// This needs to happen before we begin to setup the draw call, because on DX11, this might flush the command list more or less randomly
	FBufferRHIRef VertexBuffer = CreateTempMediaVertexBuffer(InRHICmdList, 0.f, 1.f, InVOffset, 1.f + InVOffset);

	FGraphicsPipelineStateInitializer GraphicsPSOInit;

	InRHICmdList.Transition(FRHITransitionInfo(InTarget, ERHIAccess::Unknown, ERHIAccess::RTV));
	ON_SCOPE_EXIT {InRHICmdList.Transition(FRHITransitionInfo(InTarget, ERHIAccess::RTV, ERHIAccess::SRVGraphics));};
	
	FRHIRenderPassInfo RPInfo(InTarget.GetReference(), ERenderTargetActions::DontLoad_Store);
	{
		InRHICmdList.BeginRenderPass(RPInfo, TEXT("ConvertMedia(NDI)"));
		ON_SCOPE_EXIT { InRHICmdList.EndRenderPass(); };
		
		InRHICmdList.ApplyCachedRenderTargets(GraphicsPSOInit);
		
		FIntPoint OutputSize(InTarget->GetSizeXYZ().X, InTarget->GetSizeXYZ().Y);
		InRHICmdList.SetViewport(0, 0, 0.0f, OutputSize.X, OutputSize.Y, 1.0f);
	
		GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
		GraphicsPSOInit.RasterizerState = TStaticRasterizerState<>::GetRHI();
		GraphicsPSOInit.BlendState = TStaticBlendStateWriteMask<CW_RGBA, CW_NONE, CW_NONE, CW_NONE, CW_NONE, CW_NONE, CW_NONE, CW_NONE>::GetRHI();
		GraphicsPSOInit.PrimitiveType = PT_TriangleStrip;

		// Configure media shaders
		FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(GMaxRHIShaderPlatform);
		TShaderMapRef<FMediaShadersVS> VertexShader(ShaderMap);
		GraphicsPSOInit.BoundShaderState.VertexDeclarationRHI = GMediaVertexDeclaration.VertexDeclarationRHI;
		GraphicsPSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();

		if (ConversionMode == FNDIMediaTextureSample::ECustomConversionMode::UYVA8)
		{
			TShaderMapRef<FNDIMediaShaderUYVAtoBGRAPS> ConvertShader(ShaderMap);
			GraphicsPSOInit.BoundShaderState.PixelShaderRHI = ConvertShader.GetPixelShader();

			// Ensure the pipeline state is set to the one we've configured.
			SetGraphicsPipelineState(InRHICmdList, GraphicsPSOInit, 0);

			FNDIMediaShaderUYVAtoBGRAPS::FParameters Params(
				SourceYUVTexture,
				SourceAlphaTexture,
				BufferSize,
				InSample->GetSampleToRGBMatrix(),
				Encoding,
				ColorSpaceMatrix,
				ToneMapMethod);

			SetShaderParametersLegacyPS(InRHICmdList, ConvertShader, Params);
		}
		else if (ConversionMode == FNDIMediaTextureSample::ECustomConversionMode::P216)
		{
			TShaderMapRef<FNDIMediaShaderP216toBGRAPS> ConvertShader(ShaderMap);
			GraphicsPSOInit.BoundShaderState.PixelShaderRHI = ConvertShader.GetPixelShader();

			// Ensure the pipeline state is set to the one we've configured.
			SetGraphicsPipelineState(InRHICmdList, GraphicsPSOInit, 0);

			FNDIMediaShaderP216toBGRAPS::FParameters Params(
				SourceYTexture,
				SourceUVTexture,
				BufferSize,
				InSample->GetSampleToRGBMatrix(),
				Encoding,
				ColorSpaceMatrix,
				ToneMapMethod);

			SetShaderParametersLegacyPS(InRHICmdList, ConvertShader, Params);
		}
		else if (ConversionMode == FNDIMediaTextureSample::ECustomConversionMode::PA16)
		{
			TShaderMapRef<FNDIMediaShaderPA16toBGRAPS> ConvertShader(ShaderMap);
			GraphicsPSOInit.BoundShaderState.PixelShaderRHI = ConvertShader.GetPixelShader();

			// Ensure the pipeline state is set to the one we've configured.
			SetGraphicsPipelineState(InRHICmdList, GraphicsPSOInit, 0);

			FNDIMediaShaderPA16toBGRAPS::FParameters Params(
				SourceYTexture,
				SourceUVTexture,
				SourceA16Texture,
				BufferSize,
				InSample->GetSampleToRGBMatrix(),
				Encoding,
				ColorSpaceMatrix,
				ToneMapMethod);

			SetShaderParametersLegacyPS(InRHICmdList, ConvertShader, Params);
		}
		else if (ConversionMode == FNDIMediaTextureSample::ECustomConversionMode::UYVY8)
		{
			// Same shader and parameters as FMediaTextureResource uses for whole UYVY frames, including the base sample's
			// matrix: FNDIMediaTextureSample's own is for the formats only the custom converter handles.
			TShaderMapRef<FYUVv216ConvertPS> ConvertShader(ShaderMap);
			GraphicsPSOInit.BoundShaderState.PixelShaderRHI = ConvertShader.GetPixelShader();
			SetGraphicsPipelineState(InRHICmdList, GraphicsPSOInit, 0);
			SetShaderParametersLegacyPS(InRHICmdList, ConvertShader, SourcePackedTexture, BufferSize, InSample->FMediaIOCoreTextureSampleBase::GetSampleToRGBMatrix(), Encoding,
				ColorSpaceMatrix,
				true,	// Cb first
				true,	// PF_B8G8R8A8 memory order
				false,	// No Cb / Cr swap
				ToneMapMethod,
				true);	// Bilinear chroma
		}
		else if (ConversionMode == FNDIMediaTextureSample::ECustomConversionMode::RGBA8)
		{
			// Same shader and parameters as FMediaTextureResource uses for whole RGBA and BGRA frames.
			TShaderMapRef<FRGBConvertPS> ConvertShader(ShaderMap);
			GraphicsPSOInit.BoundShaderState.PixelShaderRHI = ConvertShader.GetPixelShader();
			SetGraphicsPipelineState(InRHICmdList, GraphicsPSOInit, 0);
			SetShaderParametersLegacyPS(InRHICmdList, ConvertShader, SourcePackedTexture, BufferSize, Encoding,
				ColorSpaceMatrix, ToneMapMethod);
		}
		else
		{
			return false;
		}
	
		InRHICmdList.SetStreamSource(0, VertexBuffer, 0);

		// Set Viewport to RT size
		InRHICmdList.SetViewport(0, 0, 0.0f, OutputSize.X, OutputSize.Y, 1.0f);

		InRHICmdList.DrawPrimitive(0, 2, 1);
	}
	return true;
}

void FNDIMediaTextureSampleConverter::DrawFieldStretch(FRHICommandListImmediate& InRHICmdList, const TSharedPtr<FNDIMediaTextureSample>& InSample, const FTextureRHIRef& InField, const FTextureRHIRef& InTarget, float InVOffset)
{
	FBufferRHIRef VertexBuffer = CreateTempMediaVertexBuffer(InRHICmdList, 0.f, 1.f, InVOffset, 1.f + InVOffset);

	InRHICmdList.Transition(FRHITransitionInfo(InTarget, ERHIAccess::Unknown, ERHIAccess::RTV));
	ON_SCOPE_EXIT { InRHICmdList.Transition(FRHITransitionInfo(InTarget, ERHIAccess::RTV, ERHIAccess::SRVGraphics)); };

	FRHIRenderPassInfo RPInfo(InTarget.GetReference(), ERenderTargetActions::DontLoad_Store);
	InRHICmdList.BeginRenderPass(RPInfo, TEXT("StretchMediaField(NDI)"));
	ON_SCOPE_EXIT { InRHICmdList.EndRenderPass(); };

	FGraphicsPipelineStateInitializer GraphicsPSOInit;
	InRHICmdList.ApplyCachedRenderTargets(GraphicsPSOInit);
	GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
	GraphicsPSOInit.RasterizerState = TStaticRasterizerState<>::GetRHI();
	GraphicsPSOInit.BlendState = TStaticBlendStateWriteMask<CW_RGBA, CW_NONE, CW_NONE, CW_NONE, CW_NONE, CW_NONE, CW_NONE, CW_NONE>::GetRHI();
	GraphicsPSOInit.PrimitiveType = PT_TriangleStrip;

	FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(GMaxRHIFeatureLevel);
	TShaderMapRef<FMediaShadersVS> VertexShader(ShaderMap);
	TShaderMapRef<FRGBConvertPS> ConvertShader(ShaderMap);
	GraphicsPSOInit.BoundShaderState.VertexDeclarationRHI = GMediaVertexDeclaration.VertexDeclarationRHI;
	GraphicsPSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
	GraphicsPSOInit.BoundShaderState.PixelShaderRHI = ConvertShader.GetPixelShader();
	SetGraphicsPipelineState(InRHICmdList, GraphicsPSOInit, 0);

	// Same parameters as the RGBA conversion, as the field is now encoded RGBA.
	SetShaderParametersLegacyPS(InRHICmdList, ConvertShader, InField, InField->GetSizeXY(), InSample->GetEncodingType(),
		UE::NDIMediaTextureSampleConverter::GetColorSpaceConversionMatrixForSample(InSample), InSample->GetToneMapMethod());

	const FIntPoint OutputSize = InTarget->GetSizeXY();
	InRHICmdList.SetStreamSource(0, VertexBuffer, 0);
	InRHICmdList.SetViewport(0, 0, 0.0f, OutputSize.X, OutputSize.Y, 1.0f);
	InRHICmdList.DrawPrimitive(0, 2, 1);
}

bool FNDIMediaTextureSampleConverter::UpdateInputTextures(FRHICommandList& InRHICmdList, const TSharedPtr<FNDIMediaTextureSample>& InSample)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FNDIMediaTextureSampleConverter::UpdateInputTextures);
	SCOPE_CYCLE_COUNTER(STAT_NDIMedia_ConverterUpdateInputTextures);

	const uint8* Buffer = static_cast<const uint8*>(InSample->GetBuffer());
	
	if (!Buffer)
	{
		return false;
	}
	
	const FIntPoint FieldSize = InSample->GetBufferDim();
	const FNDIMediaTextureSample::ECustomConversionMode ConversionMode = InSample->CustomConversionMode;
	if (ConversionMode == FNDIMediaTextureSample::ECustomConversionMode::None)
	{
		return false;
	}

	const bool bModeChanged = PreviousConversionMode != static_cast<uint8>(ConversionMode);

	// Release textures belonging to paths not used by the new mode so they don't sit on the GPU
	// until the converter is destroyed.
	if (bModeChanged)
	{
		if (ConversionMode != FNDIMediaTextureSample::ECustomConversionMode::UYVA8)
		{
			SourceYUVTexture.SafeRelease();
			SourceAlphaTexture.SafeRelease();
		}
		if (ConversionMode != FNDIMediaTextureSample::ECustomConversionMode::P216
			&& ConversionMode != FNDIMediaTextureSample::ECustomConversionMode::PA16)
		{
			SourceYTexture.SafeRelease();
			SourceUVTexture.SafeRelease();
			SourceA16Texture.SafeRelease();
		}
		else if (ConversionMode == FNDIMediaTextureSample::ECustomConversionMode::P216)
		{
			SourceA16Texture.SafeRelease();
		}
		if (ConversionMode != FNDIMediaTextureSample::ECustomConversionMode::UYVY8
			&& ConversionMode != FNDIMediaTextureSample::ECustomConversionMode::RGBA8)
		{
			SourcePackedTexture.SafeRelease();
		}
	}

	if (ConversionMode == FNDIMediaTextureSample::ECustomConversionMode::UYVA8)
	{
		if (!SourceYUVTexture.IsValid() || !SourceAlphaTexture.IsValid() || FieldSize != PreviousFrameSize || bModeChanged)
		{
			const FRHITextureCreateDesc CreateDesc = FRHITextureCreateDesc::Create2D(TEXT("NDIMediaReceiverInterlacedAlphaSourceTexture"))
				.SetExtent(FieldSize.X / 2, FieldSize.Y)
				.SetFormat(PF_B8G8R8A8)
				.SetNumMips(1)
				.SetFlags(ETextureCreateFlags::RenderTargetable);
			SourceYUVTexture = InRHICmdList.CreateTexture(CreateDesc);

			const FRHITextureCreateDesc CreateAlphaDesc = FRHITextureCreateDesc::Create2D(TEXT("NDIMediaReceiverInterlacedAlphaSourceAlphaTexture"))
				.SetExtent(FieldSize.X, FieldSize.Y)
				.SetFormat(PF_G8)
				.SetNumMips(1)
				.SetFlags(ETextureCreateFlags::RenderTargetable);
			SourceAlphaTexture = InRHICmdList.CreateTexture(CreateAlphaDesc);
		}

		FUpdateTextureRegion2D YUVRegion(0, 0, 0, 0, FieldSize.X/2, FieldSize.Y);
		InRHICmdList.UpdateTexture2D(SourceYUVTexture, 0, YUVRegion, InSample->GetStride(), const_cast<uint8*>(Buffer));
		InRHICmdList.Transition(FRHITransitionInfo(SourceYUVTexture, ERHIAccess::Unknown, ERHIAccess::SRVMask));

		FUpdateTextureRegion2D AlphaRegion(0, 0, 0, 0, FieldSize.X, FieldSize.Y);
		InRHICmdList.UpdateTexture2D(SourceAlphaTexture, 0, AlphaRegion, FieldSize.X, const_cast<uint8*>(Buffer + (FieldSize.Y * InSample->GetStride())));
		InRHICmdList.Transition(FRHITransitionInfo(SourceAlphaTexture, ERHIAccess::Unknown, ERHIAccess::SRVMask));
	}
	else if (ConversionMode == FNDIMediaTextureSample::ECustomConversionMode::P216
		|| ConversionMode == FNDIMediaTextureSample::ECustomConversionMode::PA16)
	{
		const bool bHasAlphaPlane = (ConversionMode == FNDIMediaTextureSample::ECustomConversionMode::PA16);
		const uint32 PairWidth = static_cast<uint32>((FieldSize.X + 1) / 2);
		const uint32 LumaStride = InSample->GetStride();
		if (LumaStride < static_cast<uint32>(FieldSize.X * static_cast<int32>(sizeof(uint16))))
		{
			return false;
		}

		if (!SourceYTexture.IsValid() || !SourceUVTexture.IsValid() || (bHasAlphaPlane && !SourceA16Texture.IsValid()) || FieldSize != PreviousFrameSize || bModeChanged)
		{
			const FRHITextureCreateDesc CreateYDesc = FRHITextureCreateDesc::Create2D(TEXT("NDIMediaReceiverP216SourceYTexture"))
				.SetExtent(FieldSize.X, FieldSize.Y)
				.SetFormat(PF_G16)
				.SetNumMips(1)
				.SetFlags(ETextureCreateFlags::ShaderResource);
			SourceYTexture = InRHICmdList.CreateTexture(CreateYDesc);

			const FRHITextureCreateDesc CreateUVDesc = FRHITextureCreateDesc::Create2D(TEXT("NDIMediaReceiverP216SourceUVTexture"))
				.SetExtent(PairWidth, FieldSize.Y)
				.SetFormat(PF_G16R16)
				.SetNumMips(1)
				.SetFlags(ETextureCreateFlags::ShaderResource);
			SourceUVTexture = InRHICmdList.CreateTexture(CreateUVDesc);

			if (bHasAlphaPlane)
			{
				const FRHITextureCreateDesc CreateADesc = FRHITextureCreateDesc::Create2D(TEXT("NDIMediaReceiverPA16SourceATexture"))
					.SetExtent(FieldSize.X, FieldSize.Y)
					.SetFormat(PF_G16)
					.SetNumMips(1)
					.SetFlags(ETextureCreateFlags::ShaderResource);
				SourceA16Texture = InRHICmdList.CreateTexture(CreateADesc);
			}
		}

		FUpdateTextureRegion2D YRegion(0, 0, 0, 0, FieldSize.X, FieldSize.Y);
		InRHICmdList.UpdateTexture2D(SourceYTexture, 0, YRegion, LumaStride, const_cast<uint8*>(Buffer));
		InRHICmdList.Transition(FRHITransitionInfo(SourceYTexture, ERHIAccess::Unknown, ERHIAccess::SRVMask));

		const uint8* UVPlane = Buffer + (FieldSize.Y * LumaStride);
		FUpdateTextureRegion2D UVRegion(0, 0, 0, 0, PairWidth, FieldSize.Y);
		InRHICmdList.UpdateTexture2D(SourceUVTexture, 0, UVRegion, LumaStride, const_cast<uint8*>(UVPlane));
		InRHICmdList.Transition(FRHITransitionInfo(SourceUVTexture, ERHIAccess::Unknown, ERHIAccess::SRVMask));

		if (bHasAlphaPlane)
		{
			const uint8* APlane = UVPlane + (FieldSize.Y * LumaStride);
			FUpdateTextureRegion2D ARegion(0, 0, 0, 0, FieldSize.X, FieldSize.Y);
			InRHICmdList.UpdateTexture2D(SourceA16Texture, 0, ARegion, LumaStride, const_cast<uint8*>(APlane));
			InRHICmdList.Transition(FRHITransitionInfo(SourceA16Texture, ERHIAccess::Unknown, ERHIAccess::SRVMask));
		}
	}
	else if (ConversionMode == FNDIMediaTextureSample::ECustomConversionMode::UYVY8
		|| ConversionMode == FNDIMediaTextureSample::ECustomConversionMode::RGBA8)
	{
		// Four bytes per texel: a UYVY pixel pair, or one pixel. Same layouts as FMediaTextureResource uploads.
		const bool bUYVY = ConversionMode == FNDIMediaTextureSample::ECustomConversionMode::UYVY8;
		const EPixelFormat PixelFormat = (bUYVY || InSample->GetFormat() == EMediaTextureSampleFormat::CharBGRA) ? PF_B8G8R8A8 : PF_R8G8B8A8;
		const FIntPoint TextureSize(bUYVY ? FieldSize.X / 2 : FieldSize.X, FieldSize.Y);
		if (InSample->GetStride() < static_cast<uint32>(TextureSize.X * 4))
		{
			return false;
		}

		if (!SourcePackedTexture.IsValid() || SourcePackedTexture->GetFormat() != PixelFormat || FieldSize != PreviousFrameSize || bModeChanged)
		{
			const FRHITextureCreateDesc CreateDesc = FRHITextureCreateDesc::Create2D(TEXT("NDIMediaReceiverFieldSourceTexture"))
				.SetExtent(TextureSize)
				.SetFormat(PixelFormat)
				.SetNumMips(1)
				.SetFlags(ETextureCreateFlags::ShaderResource);
			SourcePackedTexture = InRHICmdList.CreateTexture(CreateDesc);
		}

		FUpdateTextureRegion2D Region(0, 0, 0, 0, TextureSize.X, TextureSize.Y);
		InRHICmdList.UpdateTexture2D(SourcePackedTexture, 0, Region, InSample->GetStride(), const_cast<uint8*>(Buffer));
		InRHICmdList.Transition(FRHITransitionInfo(SourcePackedTexture, ERHIAccess::Unknown, ERHIAccess::SRVMask));
	}
	else
	{
		return false;
	}

	PreviousConversionMode = static_cast<uint8>(ConversionMode);
	PreviousFrameSize = FieldSize;
	return true;
}
