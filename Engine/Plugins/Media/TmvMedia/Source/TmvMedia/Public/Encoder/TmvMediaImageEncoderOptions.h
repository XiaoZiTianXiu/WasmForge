// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Encoder/TmvMediaEncoderOptions.h"

#include "TmvMediaImageEncoderOptions.generated.h"

#define UE_API TMVMEDIA_API

/** Still image formats the image encoder writes. */
UENUM(meta = (PythonType))
enum class ETmvMediaImageEncoderFormat : uint8
{
	Png,
	Jpeg,
	Bmp,
	Tga,
};

/**
 * Options of the image encoder, which writes each frame as an 8-bit sRGB still (one file per frame, through the file
 * sequence output). With a one-frame trim window, it extracts a single frame.
 */
USTRUCT(DisplayName = "Image Encoder Options", meta = (PythonType))
struct FTmvMediaImageEncoderOptions : public FTmvMediaEncoderOptions
{
	GENERATED_BODY()

	virtual ~FTmvMediaImageEncoderOptions() override = default;

	//~ Begin FTmvMediaEncoderOptions
	UE_API virtual FName GetEncoderName() const override;
	UE_API virtual FString GetFileSequenceExtension() const override;
	//~ End FTmvMediaEncoderOptions

	UPROPERTY(EditAnywhere, Category = "Image")
	ETmvMediaImageEncoderFormat Format = ETmvMediaImageEncoderFormat::Png;

	UPROPERTY(EditAnywhere, Category = "Image", meta = (ClampMin = 1, ClampMax = 100, EditCondition = "Format == ETmvMediaImageEncoderFormat::Jpeg", EditConditionHides))
	int32 JpegQuality = 90;

	/** Keep the frame's alpha, for formats that hold it (PNG, TGA). */
	UPROPERTY(EditAnywhere, Category = "Image")
	bool bWriteAlpha = true;
};

/**
 * Options of the BGRA8 encoder, which passes each frame on uncompressed: 8-bit sRGB, bytes in B, G, R, A order, rows
 * top-down with no padding. It is the input of container muxers that encode frames themselves.
 */
USTRUCT(DisplayName = "BGRA8 Encoder Options", meta = (PythonType))
struct FTmvMediaBgra8EncoderOptions : public FTmvMediaEncoderOptions
{
	GENERATED_BODY()

	virtual ~FTmvMediaBgra8EncoderOptions() override = default;

	//~ Begin FTmvMediaEncoderOptions
	UE_API virtual FName GetEncoderName() const override;
	virtual FString GetFileSequenceExtension() const override { return TEXT("bgra"); }
	UE_API virtual uint32 GetCodecFourCC() const override;
	//~ End FTmvMediaEncoderOptions
};

#undef UE_API
