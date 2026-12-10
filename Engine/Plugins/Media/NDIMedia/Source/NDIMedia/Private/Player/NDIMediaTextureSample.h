// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MediaIOCoreTextureSampleBase.h"

#include <atomic>

class FNDIMediaTextureSampleConverter;
class FNDIReceivedVideoFrame;
struct NDIlib_video_frame_v2_t;

/**
 * Implements a media texture sample for NDIMedia.
 */
class FNDIMediaTextureSample : public FMediaIOCoreTextureSampleBase
{
	using Super = FMediaIOCoreTextureSampleBase;

public:
	/**
	 * Selects which pixel shader FNDIMediaTextureSampleConverter dispatches for this sample.
	 *
	 * Progressive frames in formats that the base media pipeline already handles (UYVY, BGRA, RGBA/RGBX) use
	 * ECustomConversionMode::None and go through the default IMediaTextureSample path; no
	 * custom converter is involved. The modes below identify the NDI FourCCs that require
	 * NDIMedia-specific shaders (alpha plane layouts and 16-bit YUV), and fields of the other formats,
	 * which the converter places on the rows of the frame they belong to.
	 */
	enum class ECustomConversionMode : uint8
	{
		/** No custom conversion; sample is rendered by the base media shader path. */
		None,

		/** NDI FourCC 'UYVA': 8-bit UYVY plane followed by an 8-bit alpha plane. Converted by FNDIMediaShaderUYVAtoBGRAPS. */
		UYVA8,

		/** NDI FourCC 'P216': 16-bit 4:2:2 two-plane (Y + interleaved UV). Converted by FNDIMediaShaderP216toBGRAPS. */
		P216,

		/** NDI FourCC 'PA16': 16-bit 4:2:2 three-plane (Y + interleaved UV + A). Converted by FNDIMediaShaderPA16toBGRAPS. */
		PA16,

		/** A field of NDI FourCC 'UYVY'. Converted by FYUVv216ConvertPS. */
		UYVY8,

		/** A field of NDI FourCC 'BGRA', 'BGRX', 'RGBA' or 'RGBX'. Converted by FRGBConvertPS. */
		RGBA8
	};

	/** What the sample's buffer holds, and so where its rows go in the output frame. */
	enum class EFieldLayout : uint8
	{
		/** A whole frame. */
		Progressive,

		/** Field 0, the even lines of the frame, shown at the frame's height. */
		Field0,

		/** Field 1, the odd lines of the frame, shown at the frame's height. */
		Field1
	};

	//~ Begin IMediaTextureSample
	virtual FIntPoint GetOutputDim() const override;
	virtual FMatrix44f GetSampleToRGBMatrix() const override;
#if WITH_ENGINE
	virtual IMediaTextureSampleConverter* GetMediaTextureSampleConverter() override;
#endif
	//~ End IMediaTextureSample

	//~ Begin FMediaIOCoreTextureSampleBase
	void CopyConfiguration(const TSharedPtr<FMediaIOCoreTextureSampleBase>& SourceSample) override;
	virtual void FreeSample() override;
	//~ End FMediaIOCoreTextureSampleBase

	/**
	 * Initialize the sample.
	 * 
	 * @param InVideoFrame Received Video frame data from NDI.
	 * @param InSourceColorSettings Information about the texture color encoding and color space.
	 * @param InTime Current playback time of the sample.
	 * @param InReceivedFrame If set, the received frame InVideoFrame is, which the sample keeps and shows instead of a copy.
	 * @return true if the sample was correctly initialized, false otherwise.
	 */
	bool Initialize(const NDIlib_video_frame_v2_t& InVideoFrame, TSharedPtr<FNativeMediaSourceColorSettings, ESPMode::ThreadSafe> InSourceColorSettings, const FTimespan& InTime, const TOptional<FTimecode>& InTimecode, const TSharedPtr<FNDIReceivedVideoFrame>& InReceivedFrame = nullptr);

	/**
	 * Initialize the sample with one frame made from its two fields, taking the time and timecode of the first field.
	 *
	 * @param InFirstField The field shown first, field 0 or field 1.
	 * @param InSecondField The other field of the same frame, in the same format.
	 * @param bInBlend Filter the woven frame vertically, so that it shows no combing where the picture moves.
	 * @param InSourceColorSettings Information about the texture color encoding and color space.
	 * @param InFrameRate Frame rate of the source.
	 * @return true if the sample was correctly initialized, false otherwise.
	 */
	bool InitializeFromFields(const FNDIMediaTextureSample& InFirstField, const FNDIMediaTextureSample& InSecondField, bool bInBlend, TSharedPtr<FNativeMediaSourceColorSettings, ESPMode::ThreadSafe> InSourceColorSettings, const FFrameRate& InFrameRate);

	/**
	 * Extracts one field of an interleaved frame, which holds both fields woven line by line, as NDI delivers interlaced
	 * video in some color formats.
	 *
	 * @param InFrame The interleaved frame.
	 * @param InFieldIndex 0 for the even lines, 1 for the odd lines.
	 * @param OutBuffer Receives the field's planes; reused between calls.
	 * @param OutField The field, pointing into OutBuffer, to pass to Initialize.
	 * @return true if the frame could be split.
	 */
	static bool ExtractField(const NDIlib_video_frame_v2_t& InFrame, int32 InFieldIndex, TArray<uint8>& OutBuffer, NDIlib_video_frame_v2_t& OutField);

	/** Size of the picture in the buffer: a whole frame, or one field. */
	FIntPoint GetBufferDim() const
	{
		return FIntPoint(Width, Height);
	}

	/** The sample's pixels, in its own buffer or in the received frame it keeps. */
	const uint8* GetPixels() const
	{
		return static_cast<const uint8*>(ExternalBuffer ? ExternalBuffer : Buffer.GetData());
	}

	/** Size in bytes of the pixels returned by GetPixels. */
	int64 GetPixelsSize() const
	{
		return ExternalBuffer ? ReceivedFrameSize : Buffer.Num();
	}

	/** What the buffer holds. */
	EFieldLayout FieldLayout = EFieldLayout::Progressive;

	/** Set when Just-In-Time Rendering picks the sample to render, on the render thread. */
	std::atomic<bool> bPickedToRender = false;

	/** Needs a custom conversion. */
	bool bIsCustomFormat = false;

	/** Custom conversion path to use for the current sample. */
	ECustomConversionMode CustomConversionMode = ECustomConversionMode::None;

	/** Custom converter. */
	TSharedPtr<FNDIMediaTextureSampleConverter> CustomConverter;

private:
	/** The received frame the sample shows the buffers of, given back to the runtime when the sample is freed. */
	TSharedPtr<FNDIReceivedVideoFrame> ReceivedFrame;
	int64 ReceivedFrameSize = 0;

	/** Selects the custom converter path, keeping the converter the sample already had. */
	void CommitConversionMode(ECustomConversionMode InMode, const TSharedPtr<FNDIMediaTextureSampleConverter>& InConverterBackup);
};
