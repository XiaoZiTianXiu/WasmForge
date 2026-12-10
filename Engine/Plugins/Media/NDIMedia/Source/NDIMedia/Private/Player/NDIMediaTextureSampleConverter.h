// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IMediaTextureSampleConverter.h"

class FNDIMediaTextureSample;

class FNDIMediaTextureSampleConverter : public IMediaTextureSampleConverter
{
public:
	/** Configures settings to convert incoming sample */
	void Setup(const TSharedPtr<FNDIMediaTextureSample>& InSample);

	//~ Begin IMediaTextureSampleConverter
	virtual uint32 GetConverterInfoFlags() const override;
	virtual bool Convert(FRHICommandListImmediate& InRHICmdList, FTextureRHIRef& InDstTexture, const FConversionHints& InHints) override;
	//~ End IMediaTextureSampleConverter
	
private:
	/** Prepare the input textures from the sample buffer. */
	bool UpdateInputTextures(FRHICommandList& InRHICmdList, const TSharedPtr<FNDIMediaTextureSample>& InSample);

	/** Converts the input textures to RGBA into InTarget, sampling them InVOffset lower. bInEncodedOnly stops before decoding the encoding and converting the color space. */
	bool DrawConversion(FRHICommandListImmediate& InRHICmdList, const TSharedPtr<FNDIMediaTextureSample>& InSample, const FTextureRHIRef& InTarget, float InVOffset, bool bInEncodedOnly);

	/** Stretches a field converted to encoded RGBA to the height of InTarget with bilinear filtering, sampling it InVOffset lower, and finishes its conversion. */
	void DrawFieldStretch(FRHICommandListImmediate& InRHICmdList, const TSharedPtr<FNDIMediaTextureSample>& InSample, const FTextureRHIRef& InField, const FTextureRHIRef& InTarget, float InVOffset);
	
	/** Keep a reference to the sample to retrieve frame info and buffer. */
	TWeakPtr<FNDIMediaTextureSample> SampleWeak;

	/** Cache the last frame size of the texture objects. */
	FIntPoint PreviousFrameSize = FIntPoint(0, 0);

	/** Cache the previous conversion mode (FNDIMediaTextureSample::ECustomConversionMode as uint8). */
	uint8 PreviousConversionMode = 0;

	/** Source texture for UYVA converter path. */
	FTextureRHIRef SourceYUVTexture;

	/** Source alpha texture for UYVA converter path. */
	FTextureRHIRef SourceAlphaTexture;

	/** Source luma texture for P216/PA16 converter paths. */
	FTextureRHIRef SourceYTexture;

	/** Source chroma texture for P216/PA16 converter paths. */
	FTextureRHIRef SourceUVTexture;

	/** Source alpha texture for PA16 converter path. */
	FTextureRHIRef SourceA16Texture;

	/** Source texture for the UYVY and RGBA field converter paths. */
	FTextureRHIRef SourcePackedTexture;

	/** A field converted at its own size, before it is stretched to the output height. */
	FTextureRHIRef FieldTexture;
};
