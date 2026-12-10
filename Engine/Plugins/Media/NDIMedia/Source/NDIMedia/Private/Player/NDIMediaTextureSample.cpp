// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NDIMediaTextureSample.h"

#include "Async/ParallelFor.h"
#include "ColorManagement/ColorSpace.h"
#include "IMediaTextureSample.h"
#include "MediaShaders.h"
#include "NDIMediaAPI.h"
#include "NDIMediaTextureSampleConverter.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Stats/Stats.h"

DECLARE_CYCLE_STAT(TEXT("NDIMedia Sample Initialize"), STAT_NDIMedia_SampleInitialize, STATGROUP_Media);
DECLARE_CYCLE_STAT(TEXT("NDIMedia Sample Initialize From Fields"), STAT_NDIMedia_SampleInitializeFromFields, STATGROUP_Media);
DECLARE_CYCLE_STAT(TEXT("NDIMedia Sample Extract Field"), STAT_NDIMedia_SampleExtractField, STATGROUP_Media);

namespace UE::NDIMediaTextureSample::Private
{
	const FMatrix& GetYuvToRgbNarrow16Bit(bool bRec2020)
	{
		// P216/PA16 store 10-bit codes in the high bits of a 16-bit word.
		constexpr double CodeStep = 64.0 / 65535.0;

		static const FMatrix Rec709Matrix = MediaShaders::MakeNarrowRange10BitYuvToRgb(MediaShaders::YuvToRgbRec709Unscaled, CodeStep);
		static const FMatrix Rec2020Matrix = MediaShaders::MakeNarrowRange10BitYuvToRgb(MediaShaders::YuvToRgbRec2020Unscaled, CodeStep);
		return bRec2020 ? Rec2020Matrix : Rec709Matrix;
	}

	// Fold a YUV offset into a sample-to-RGB matrix by pre-subtracting the offset from
	// incoming YUV samples, then applying the YUV-to-RGB basis.
	FMatrix44f BuildSampleToRGB(const FMatrix& YuvToRgb, const FVector& YuvOffset)
	{
		FMatrix Pre = FMatrix::Identity;
		Pre.M[0][3] = -YuvOffset.X;
		Pre.M[1][3] = -YuvOffset.Y;
		Pre.M[2][3] = -YuvOffset.Z;
		return FMatrix44f(YuvToRgb * Pre);
	}

	/** One plane of a sample buffer: where it starts and the bytes per row. */
	struct FPlane
	{
		uint32 Offset;
		uint32 Pitch;
	};

	/** One row of a [1 2 1] / 4 vertical filter. */
	template <typename TElement>
	void FilterRow(const TElement* InAbove, const TElement* InCenter, const TElement* InBelow, TElement* OutRow, uint32 InCount)
	{
		for (uint32 Index = 0; Index < InCount; ++Index)
		{
			OutRow[Index] = static_cast<TElement>((InAbove[Index] + 2 * InCenter[Index] + InBelow[Index] + 2) >> 2);
		}
	}

	/** The planes of a buffer laid out as FNDIMediaTextureSample::Initialize copies it, each InHeight rows high. */
	TArray<FPlane, TInlineAllocator<3>> GetPlanes(FNDIMediaTextureSample::ECustomConversionMode InMode, uint32 InStride, uint32 InWidth, uint32 InHeight)
	{
		using ECustomConversionMode = FNDIMediaTextureSample::ECustomConversionMode;

		const uint32 PlaneSize = InStride * InHeight;
		switch (InMode)
		{
		case ECustomConversionMode::UYVA8:
			return { { 0, InStride }, { PlaneSize, InWidth } };
		case ECustomConversionMode::P216:
			return { { 0, InStride }, { PlaneSize, InStride } };
		case ECustomConversionMode::PA16:
			return { { 0, InStride }, { PlaneSize, InStride }, { 2 * PlaneSize, InStride } };
		default:
			return { { 0, InStride } };
		}
	}
}

bool FNDIMediaTextureSample::Initialize(const NDIlib_video_frame_v2_t& InVideoFrame, TSharedPtr<FNativeMediaSourceColorSettings, ESPMode::ThreadSafe> InSourceColorSettings, const FTimespan& InTime, const TOptional<FTimecode>& InTimecode, const TSharedPtr<FNDIReceivedVideoFrame>& InReceivedFrame)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FNDIMediaTextureSample::Initialize);
	SCOPE_CYCLE_COUNTER(STAT_NDIMedia_SampleInitialize);

	bIsCustomFormat = false;
	CustomConversionMode = ECustomConversionMode::None;
	FieldLayout = EFieldLayout::Progressive;

	uint32 FrameBufferSize = 0;
	uint32 FrameStride = InVideoFrame.line_stride_in_bytes;
	EMediaTextureSampleFormat FrameSampleFormat;
	bool bNeedConverter = false;
	ECustomConversionMode DesiredConversionMode = ECustomConversionMode::None;
	ECustomConversionMode FieldConversionMode = ECustomConversionMode::None;
	const void* FrameBuffer = InVideoFrame.p_data;

	if (InVideoFrame.FourCC == NDIlib_FourCC_video_type_UYVY)
	{
		FrameBufferSize = InVideoFrame.line_stride_in_bytes * InVideoFrame.yres;
		FrameSampleFormat = EMediaTextureSampleFormat::CharUYVY;
		FieldConversionMode = ECustomConversionMode::UYVY8;
	}
	else if (InVideoFrame.FourCC == NDIlib_FourCC_video_type_BGRA
		|| InVideoFrame.FourCC == NDIlib_FourCC_video_type_BGRX)
	{
		FrameBufferSize = InVideoFrame.line_stride_in_bytes * InVideoFrame.yres;
		FrameSampleFormat = EMediaTextureSampleFormat::CharBGRA;
		FieldConversionMode = ECustomConversionMode::RGBA8;
	}
	else if (InVideoFrame.FourCC == NDIlib_FourCC_video_type_RGBA
		|| InVideoFrame.FourCC == NDIlib_FourCC_video_type_RGBX)
	{
		FrameBufferSize = InVideoFrame.line_stride_in_bytes * InVideoFrame.yres;
		FrameSampleFormat = EMediaTextureSampleFormat::CharRGBA;
		FieldConversionMode = ECustomConversionMode::RGBA8;
	}
	else if (InVideoFrame.FourCC == NDIlib_FourCC_video_type_UYVA)
	{
		// UYVA format needs a custom converter.
		bNeedConverter = true;
		DesiredConversionMode = ECustomConversionMode::UYVA8;
		FrameBufferSize = InVideoFrame.line_stride_in_bytes * InVideoFrame.yres + InVideoFrame.xres*InVideoFrame.yres;
		FrameSampleFormat = EMediaTextureSampleFormat::CharRGBA; // Resulting texture needs to be RGBA.
	}
	else if (InVideoFrame.FourCC == NDIlib_FourCC_video_type_P216)
	{
		if (InVideoFrame.line_stride_in_bytes < InVideoFrame.xres * static_cast<int32>(sizeof(uint16)))
		{
			return false;
		}

		// Keep P216 as raw 16-bit 2-plane data and convert on GPU.
		// Request FloatRGBA so MediaTextureResource allocates a PF_FloatRGBA intermediate,
		// preserving 16-bit precision and HDR range. PF_FloatRGB (R11G11B10) would clip
		// alpha and quantize near reference white (~1.6% cliff at signal=0.75 HLG).
		bNeedConverter = true;
		DesiredConversionMode = ECustomConversionMode::P216;
		FrameBufferSize = InVideoFrame.line_stride_in_bytes * InVideoFrame.yres * 2;
		FrameSampleFormat = EMediaTextureSampleFormat::FloatRGBA;
	}
	else if (InVideoFrame.FourCC == NDIlib_FourCC_video_type_PA16)
	{
		if (InVideoFrame.line_stride_in_bytes < InVideoFrame.xres * static_cast<int32>(sizeof(uint16)))
		{
			return false;
		}

		// Keep PA16 as raw 16-bit 3-plane data and convert on GPU.
		bNeedConverter = true;
		DesiredConversionMode = ECustomConversionMode::PA16;
		FrameBufferSize = InVideoFrame.line_stride_in_bytes * InVideoFrame.yres * 3;
		FrameSampleFormat = EMediaTextureSampleFormat::FloatRGBA;
	}
	else
	{
		return false;
	}

	EFieldLayout FrameFieldLayout;
	switch (InVideoFrame.frame_format_type)
	{
		case NDIlib_frame_format_type_progressive:
			FrameFieldLayout = EFieldLayout::Progressive;
			break;

		// NDI delivers each field on its own, yres lines high, with every plane at that height, so it is copied whole.
		case NDIlib_frame_format_type_field_0:
			FrameFieldLayout = EFieldLayout::Field0;
			break;
		case NDIlib_frame_format_type_field_1:
			FrameFieldLayout = EFieldLayout::Field1;
			break;
		default:
			return false;
	}

	// The custom converter places fields on the rows of the frame they belong to, which the base path cannot do.
	if (FrameFieldLayout != EFieldLayout::Progressive && !bNeedConverter)
	{
		bNeedConverter = true;
		DesiredConversionMode = FieldConversionMode;
	}

	// Custom converter is recycled. We keep a backup to avoid it being reset by FreeSample (called by the base class's Initialize).
	TSharedPtr<FNDIMediaTextureSampleConverter> ConverterBackup = CustomConverter;

	bool bInitSuccess = false;
	if (InReceivedFrame)
	{
		// Shown from the received frame's buffers, without a copy.
		FreeSample();
		bInitSuccess = SetProperties(FrameStride
			, InVideoFrame.xres
			, InVideoFrame.yres
			, FrameSampleFormat
			, InTime
			, FFrameRate(InVideoFrame.frame_rate_N, InVideoFrame.frame_rate_D)
			, InTimecode
			, InSourceColorSettings);
		if (bInitSuccess)
		{
			SetBuffer(InVideoFrame.p_data);
			ReceivedFrame = InReceivedFrame;
			ReceivedFrameSize = FrameBufferSize;
		}
	}
	else
	{
		bInitSuccess = Super::Initialize(FrameBuffer
			, FrameBufferSize
			, FrameStride
			, InVideoFrame.xres
			, InVideoFrame.yres
			, FrameSampleFormat
			, InTime
			, FFrameRate(InVideoFrame.frame_rate_N, InVideoFrame.frame_rate_D)
			, InTimecode
			, InSourceColorSettings);
	}

	if (bInitSuccess)
	{
		FieldLayout = FrameFieldLayout;
		if (bNeedConverter)
		{
			CommitConversionMode(DesiredConversionMode, ConverterBackup);
		}
	}

	return bInitSuccess;
}

bool FNDIMediaTextureSample::InitializeFromFields(const FNDIMediaTextureSample& InFirstField, const FNDIMediaTextureSample& InSecondField, bool bInBlend, TSharedPtr<FNativeMediaSourceColorSettings, ESPMode::ThreadSafe> InSourceColorSettings, const FFrameRate& InFrameRate)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FNDIMediaTextureSample::InitializeFromFields);
	SCOPE_CYCLE_COUNTER(STAT_NDIMedia_SampleInitializeFromFields);

	auto IsField = [](EFieldLayout InLayout)
	{
		return InLayout == EFieldLayout::Field0 || InLayout == EFieldLayout::Field1;
	};

	if (!IsField(InFirstField.FieldLayout) || !IsField(InSecondField.FieldLayout) || InFirstField.FieldLayout == InSecondField.FieldLayout
		|| InFirstField.CustomConversionMode != InSecondField.CustomConversionMode || InFirstField.SampleFormat != InSecondField.SampleFormat
		|| InFirstField.Stride != InSecondField.Stride || InFirstField.Width != InSecondField.Width || InFirstField.Height != InSecondField.Height
		|| InFirstField.GetPixelsSize() != InSecondField.GetPixelsSize())
	{
		return false;
	}

	const FNDIMediaTextureSample& Field0 = InFirstField.FieldLayout == EFieldLayout::Field0 ? InFirstField : InSecondField;
	const FNDIMediaTextureSample& Field1 = InFirstField.FieldLayout == EFieldLayout::Field0 ? InSecondField : InFirstField;
	const ECustomConversionMode FieldMode = InFirstField.CustomConversionMode;
	const int64 FieldBufferSize = Field0.GetPixelsSize();
	const uint32 FieldHeight = InFirstField.Height;
	const uint32 FrameHeight = 2 * FieldHeight;

	using UE::NDIMediaTextureSample::Private::FPlane;
	const TArray<FPlane, TInlineAllocator<3>> Planes = UE::NDIMediaTextureSample::Private::GetPlanes(FieldMode, InFirstField.Stride, InFirstField.Width, FieldHeight);
	if (static_cast<uint64>(Planes.Last().Offset) + static_cast<uint64>(Planes.Last().Pitch) * FieldHeight > static_cast<uint64>(FieldBufferSize))
	{
		return false;
	}

	// Each plane of the frame takes its rows from field 0 and field 1 in turn.
	auto GetFrameRow = [&Field0, &Field1](const FPlane& InPlane, uint32 InRow)
	{
		const FNDIMediaTextureSample& Field = (InRow & 1) ? Field1 : Field0;
		return Field.GetPixels() + InPlane.Offset + (InRow / 2) * InPlane.Pitch;
	};

	// The base path handles whole frames of the formats that only need the custom converter as fields.
	const ECustomConversionMode FrameMode = (FieldMode == ECustomConversionMode::UYVY8 || FieldMode == ECustomConversionMode::RGBA8) ? ECustomConversionMode::None : FieldMode;

	TSharedPtr<FNDIMediaTextureSampleConverter> ConverterBackup = CustomConverter;

	if (2 * FieldBufferSize > TNumericLimits<uint32>::Max())
	{
		return false;
	}

	// The frame is written straight into the sample's buffer, which keeps its allocation while the sample is pooled.
	uint8* const FrameBuffer = static_cast<uint8*>(RequestBuffer(static_cast<uint32>(2 * FieldBufferSize)));
	const bool b16Bit = FieldMode == ECustomConversionMode::P216 || FieldMode == ECustomConversionMode::PA16;
	for (const FPlane& Plane : Planes)
	{
		uint8* const FramePlane = FrameBuffer + 2 * Plane.Offset;
		ParallelFor(static_cast<int32>(FrameHeight), [&Plane, &GetFrameRow, FramePlane, FrameHeight, bInBlend, b16Bit](int32 InRow)
		{
			const uint32 Row = static_cast<uint32>(InRow);
			uint8* const Destination = FramePlane + Row * Plane.Pitch;
			if (!bInBlend)
			{
				FMemory::Memcpy(Destination, GetFrameRow(Plane, Row), Plane.Pitch);
				return;
			}

			// Blend filters the woven frame vertically by [1 2 1] / 4: no combing, and every row stays distinct.
			const uint8* const Above = GetFrameRow(Plane, Row > 0 ? Row - 1 : Row);
			const uint8* const Center = GetFrameRow(Plane, Row);
			const uint8* const Below = GetFrameRow(Plane, Row + 1 < FrameHeight ? Row + 1 : Row);
			if (b16Bit)
			{
				UE::NDIMediaTextureSample::Private::FilterRow(reinterpret_cast<const uint16*>(Above), reinterpret_cast<const uint16*>(Center), reinterpret_cast<const uint16*>(Below), reinterpret_cast<uint16*>(Destination), Plane.Pitch / 2);
			}
			else
			{
				UE::NDIMediaTextureSample::Private::FilterRow(Above, Center, Below, Destination, Plane.Pitch);
			}
		});
	}

	const bool bInitSuccess = SetProperties(InFirstField.Stride
		, InFirstField.Width
		, FrameHeight
		, InFirstField.SampleFormat
		, InFirstField.Time
		, InFrameRate
		, InFirstField.Timecode
		, InSourceColorSettings);

	if (bInitSuccess)
	{
		FieldLayout = EFieldLayout::Progressive;
		if (FrameMode != ECustomConversionMode::None)
		{
			CommitConversionMode(FrameMode, ConverterBackup);
		}
	}

	return bInitSuccess;
}

bool FNDIMediaTextureSample::ExtractField(const NDIlib_video_frame_v2_t& InFrame, int32 InFieldIndex, TArray<uint8>& OutBuffer, NDIlib_video_frame_v2_t& OutField)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FNDIMediaTextureSample::ExtractField);
	SCOPE_CYCLE_COUNTER(STAT_NDIMedia_SampleExtractField);

	if (!InFrame.p_data || InFrame.xres <= 0 || InFrame.yres < 2 || (InFrame.yres & 1) || InFrame.line_stride_in_bytes <= 0)
	{
		return false;
	}

	ECustomConversionMode PlaneLayout = ECustomConversionMode::None;
	if (InFrame.FourCC == NDIlib_FourCC_video_type_UYVA)
	{
		PlaneLayout = ECustomConversionMode::UYVA8;
	}
	else if (InFrame.FourCC == NDIlib_FourCC_video_type_P216)
	{
		PlaneLayout = ECustomConversionMode::P216;
	}
	else if (InFrame.FourCC == NDIlib_FourCC_video_type_PA16)
	{
		PlaneLayout = ECustomConversionMode::PA16;
	}

	// Every plane of the frame is yres rows high, so the field's planes start at half the frame's offsets.
	using UE::NDIMediaTextureSample::Private::FPlane;
	const uint32 FieldHeight = static_cast<uint32>(InFrame.yres) / 2;
	const TArray<FPlane, TInlineAllocator<3>> Planes = UE::NDIMediaTextureSample::Private::GetPlanes(PlaneLayout, InFrame.line_stride_in_bytes, InFrame.xres, InFrame.yres);
	OutBuffer.SetNumUninitialized((Planes.Last().Offset + Planes.Last().Pitch * InFrame.yres) / 2, EAllowShrinking::No);

	const uint8* const Frame = static_cast<const uint8*>(InFrame.p_data);
	uint8* const Field = OutBuffer.GetData();
	for (const FPlane& Plane : Planes)
	{
		ParallelFor(static_cast<int32>(FieldHeight), [&Plane, Frame, Field, InFieldIndex](int32 InRow)
		{
			const uint32 Row = static_cast<uint32>(InRow);
			FMemory::Memcpy(Field + Plane.Offset / 2 + Row * Plane.Pitch, Frame + Plane.Offset + (2 * Row + InFieldIndex) * Plane.Pitch, Plane.Pitch);
		});
	}

	OutField = InFrame;
	OutField.p_data = Field;
	OutField.yres = static_cast<int>(FieldHeight);
	OutField.frame_format_type = InFieldIndex ? NDIlib_frame_format_type_field_1 : NDIlib_frame_format_type_field_0;
	return true;
}

void FNDIMediaTextureSample::CommitConversionMode(ECustomConversionMode InMode, const TSharedPtr<FNDIMediaTextureSampleConverter>& InConverterBackup)
{
	bIsCustomFormat = true;

	// Super::Initialize calls FreeSample() which resets CustomConversionMode through our override.
	// Commit the desired mode after the base init has completed.
	CustomConversionMode = InMode;

	// Either recycle or allocate a new custom sample converter.
	CustomConverter = InConverterBackup.IsValid() ? InConverterBackup : MakeShared<FNDIMediaTextureSampleConverter>();
}

FIntPoint FNDIMediaTextureSample::GetOutputDim() const
{
	// A field is shown at the height of the frame it belongs to.
	const FIntPoint BufferDim = GetBufferDim();
	return FieldLayout == EFieldLayout::Progressive ? BufferDim : FIntPoint(BufferDim.X, BufferDim.Y * 2);
}

FMatrix44f FNDIMediaTextureSample::GetSampleToRGBMatrix() const
{
	// P216/PA16 carry 10-bit narrow range codes packed into the high 10 bits of 16-bit
	// samples (BT.2100 "10-bit<<6" convention). Pair a packing-exact narrow-range matrix
	// with YUVOffset16bits so BT.2408 reference white decodes to scene-linear 1.0
	// mathematically exactly (the 8-bit scaled matrices alone give ~1.6% error at 75%
	// signal after HLG's steep decode; the pure 10-bit scale + 16-bit offset gives ~0.1%).
	if (CustomConversionMode == ECustomConversionMode::P216 || CustomConversionMode == ECustomConversionMode::PA16)
	{
		const bool bRec2020 = GetSourceColorSpace().Equals(UE::Color::FColorSpace::GetRec2020());
		return UE::NDIMediaTextureSample::Private::BuildSampleToRGB(
			UE::NDIMediaTextureSample::Private::GetYuvToRgbNarrow16Bit(bRec2020),
			MediaShaders::YUVOffset16bits);
	}

	return Super::GetSampleToRGBMatrix();
}

IMediaTextureSampleConverter* FNDIMediaTextureSample::GetMediaTextureSampleConverter()
{
	if (bIsCustomFormat)
	{
		return CustomConverter.Get();
	}
	return Super::GetMediaTextureSampleConverter();
}

void FNDIMediaTextureSample::CopyConfiguration(const TSharedPtr<FMediaIOCoreTextureSampleBase>& SourceSample)
{
	if (FNDIMediaTextureSample* SourceSampleNdi = static_cast<FNDIMediaTextureSample*>(SourceSample.Get()))
	{
		bIsCustomFormat = SourceSampleNdi->bIsCustomFormat;
		CustomConversionMode = SourceSampleNdi->CustomConversionMode;
		FieldLayout = SourceSampleNdi->FieldLayout;
		CustomConverter = SourceSampleNdi->CustomConverter;
	}

	// We need to preserve the JITR converter and player so we don't lose them.
	TSharedPtr<FMediaIOCoreTextureSampleConverter> ProxyConverterBackup = Converter;
	TWeakPtr<FMediaIOCorePlayerBase> ProxyPlayerBackup = Player;

	// NDI source samples don't have a JITR converter or player and will reset the JITR proxy sample's.
	FMediaIOCoreTextureSampleBase::CopyConfiguration(SourceSample);

	// Restore the JITR converter and player, which the player's sample pick may need before JITR renders the proxy.
	Converter = ProxyConverterBackup;
	Player = ProxyPlayerBackup;
}

void FNDIMediaTextureSample::FreeSample()
{
	// Note: FMediaIOCoreTextureSampleBase::Initialize calls this virtually at entry, so any
	// derived fields reset here will be cleared mid-Initialize. Assign such fields only
	// after Super::Initialize returns.
	bIsCustomFormat = false;
	CustomConversionMode = ECustomConversionMode::None;
	CustomConverter.Reset();

	// A pooled sample may come back as a JITR proxy, sized to the whole frame, before any frame is copied into it.
	FieldLayout = EFieldLayout::Progressive;
	bPickedToRender = false;

	// The frame goes back to the runtime, from whichever thread releases the sample.
	ReceivedFrame.Reset();
	ReceivedFrameSize = 0;
	FMediaIOCoreTextureSampleBase::FreeSample();
}
