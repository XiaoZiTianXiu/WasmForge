// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ApvEncoder.h"
#include "ApvMediaLog.h"
#include "ApvMediaSettings.h"
#include "ApvMediaTmvEncoderOptions.h"
#include "ApvMipBufferUtils.h"
#include "Encoder/ITmvMediaEncoder.h"
#include "Transcoder/TmvMediaFrameMips.h"
#include "Utils/TmvMediaMessageContext.h"
#include "Utils/TmvMediaTimeUtils.h"
#include "Utils/TmvMediaUtils.h"

#define LOCTEXT_NAMESPACE "ApvEncoderContext"

namespace UE::ApvMedia
{
	int32 GetProfileIdc(EApvMediaProfile InProfile)
	{
		switch (InProfile)
		{
		case EApvMediaProfile::YCbCr400_10:
			return OAPV_PROFILE_400_10;
		case EApvMediaProfile::YCbCr422_10:
			return OAPV_PROFILE_422_10;
		case EApvMediaProfile::YCbCr422_12:
			return OAPV_PROFILE_422_12;
		case EApvMediaProfile::YCbCr444_10:
			return OAPV_PROFILE_444_10;
		case EApvMediaProfile::YCbCr444_12:
			return OAPV_PROFILE_444_12;
		case EApvMediaProfile::YCbCr4444_10:
			return OAPV_PROFILE_4444_10;
		case EApvMediaProfile::YCbCr4444_12:
			return OAPV_PROFILE_4444_12;
		default:
			return OAPV_PROFILE_422_10;
		}
	}

	int32 GetPreset(EApvMediaPreset InPreset)
	{
		switch (InPreset)
		{
		case EApvMediaPreset::Fastest:
			return OAPV_PRESET_FASTEST;
		case EApvMediaPreset::Fast:
			return OAPV_PRESET_FAST;
		case EApvMediaPreset::Medium:
			return OAPV_PRESET_MEDIUM;
		case EApvMediaPreset::Slow:
			return OAPV_PRESET_SLOW;
		case EApvMediaPreset::Placebo:
			return OAPV_PRESET_PLACEBO;
		}
		return OAPV_PRESET_DEFAULT;
	}

	/**
	 * Promotes InOutParams to the matching UNCONST profile when its tile partitioning
	 * falls outside the RFC 9924 constraints, and returns true when it did.
	 *
	 * Without the promotion the encoder silently grows the tiles until the grid fits in
	 * 20x20 (or rejects tiles below 256x128 outright), which breaks the streaming path:
	 * TMV sizes its residency and upload granularity from the tile size it asked for.
	 */
	bool PromoteToUnconstrainedProfileIfNeeded(oapve_param_t& InOutParams)
	{
		if (InOutParams.tile_w <= 0 || InOutParams.tile_h <= 0)
		{
			return false;	// oapve_create rejects the tile size.
		}

		const int32 FrameWidth = Align(InOutParams.w, OAPV_MB_W);
		const int32 FrameHeight = Align(InOutParams.h, OAPV_MB_H);

		// A tile larger than the picture is clamped to the picture by the encoder, so the
		// grid is at worst 1x1 in that dimension and the RFC minimum tile size is moot.
		const int32 TileWidth = FMath::Min(InOutParams.tile_w, FrameWidth);
		const int32 TileHeight = FMath::Min(InOutParams.tile_h, FrameHeight);

		const bool bExceedsTileGrid =
			FMath::DivideAndRoundUp(FrameWidth, TileWidth) > OAPV_MAX_TILE_COLS
			|| FMath::DivideAndRoundUp(FrameHeight, TileHeight) > OAPV_MAX_TILE_ROWS;

		// The library validates the requested tile size against the RFC minimum before it
		// clamps it to the picture, so this test uses the requested size, not the clamped one.
		const bool bBelowMinimumTileSize = InOutParams.tile_w < OAPV_MIN_TILE_W || InOutParams.tile_h < OAPV_MIN_TILE_H;

		if (!bExceedsTileGrid && !bBelowMinimumTileSize)
		{
			return false;
		}

		const int32 UnconstrainedProfileIdc = GetUnconstrainedProfileIdc(InOutParams.profile_idc);
		if (UnconstrainedProfileIdc == InOutParams.profile_idc)
		{
			UE_LOGF(LogApvMedia, Warning,
				"Encoder: %dx%d with %dx%d tiles needs relaxed tile constraints, but profile %d has no UNCONST extension. "
				"The encoder will adjust the tile size instead.",
				InOutParams.w, InOutParams.h, InOutParams.tile_w, InOutParams.tile_h, InOutParams.profile_idc);
			return false;
		}

		InOutParams.profile_idc = UnconstrainedProfileIdc;
		return true;
	}

	int32 GetValidatedNumThreads(int32 InNumThreads)
	{
		int32 NumThreads = InNumThreads > 0 ? InNumThreads : FMath::Min(FPlatformMisc::NumberOfCores(), OAPV_MAX_THREADS);
		if (NumThreads > OAPV_MAX_THREADS)
		{
			UE_LOGF(LogApvMedia, Warning, "Explicitly requested number of threads (%d) exceeds maximum OpenAPV threads (%d).", NumThreads, OAPV_MAX_THREADS);
		}
		return FMath::Clamp(NumThreads, 1, OAPV_MAX_THREADS);
	}

	/**
	 * Worst-case size of an access unit holding every frame of InDescriptor, using OpenApv's own bound for a tile's
	 * bitstream: 4 bytes per sample of each component, plus the tile header.
	 */
	static uint64 ComputeWorstCaseAccessUnitBytes(const oapve_cdesc_t& InDescriptor, EApvMediaChromaFormat InChromaFormat)
	{
		const uint64 NumComponents = InChromaFormat == EApvMediaChromaFormat::YCbCr400 ? 1
			: InChromaFormat == EApvMediaChromaFormat::YCbCrA4444 ? 4 : 3;
		constexpr uint64 TileHeaderBytes = 4096;
		constexpr uint64 AccessUnitHeaderBytes = 64 * 1024;	// Access unit, frame and metadata headers.

		uint64 Bytes = AccessUnitHeaderBytes;
		for (int32 FrameIndex = 0; FrameIndex < InDescriptor.max_num_frms; ++FrameIndex)
		{
			const oapve_param_t& Params = InDescriptor.param[FrameIndex];
			if (Params.tile_w <= 0 || Params.tile_h <= 0)
			{
				return 0;	// oapve_create rejects the tile size.
			}
			const uint64 NumTiles = static_cast<uint64>(FMath::DivideAndRoundUp(Params.w, Params.tile_w))
				* static_cast<uint64>(FMath::DivideAndRoundUp(Params.h, Params.tile_h));
			Bytes += NumTiles * (static_cast<uint64>(Params.tile_w) * Params.tile_h * NumComponents * 4 + TileHeaderBytes);
		}
		return Bytes;
	}

	/** Log helper for displaying the name of an enum value as string. */
	template <typename InEnumType>
	FString GetEnumNameStringByValue(const int64 InValue)
	{
		FString ValueName = StaticEnum<InEnumType>()->GetNameStringByValue(InValue);
		return !ValueName.IsEmpty() ? ValueName : TEXT("<invalid_enum_value>");
	}

	FApvEncoderContext::FApvEncoderContext(
		const FApvMediaTmvEncoderOptions& InOptions,
		const FTmvMediaEncoderMipInfo& InMipInfo,
		const FTmvMediaFrameTimeInfo& InTimeInfo,
		FTmvMediaMessageContext* OutMessageContext)
	{
		// Remark:
		// we need to have all the encoder options when creating the encoder.
		// This includes the frame dimensions and number of mips.
		oapve_cdesc_t EncoderDescriptor;
		FMemory::Memzero(&EncoderDescriptor, sizeof(oapve_cdesc_t));

		// Configure Primary Frame Parameters (other frames will have the same config)
		oapve_param_t& PrimaryFrameParams = EncoderDescriptor.param[0];
		oapve_param_default(&PrimaryFrameParams);
		EncoderDescriptor.max_num_frms = 1;	// Keep track of the access unit frames we are using.

		// Report invalid frame dimensions.
		if (InMipInfo.Width <= 0 || InMipInfo.Height <= 0)
		{
			FText Message = FText::Format(
				LOCTEXT("InvalidFrameDim", "Invalid frame dimensions ({0} x {1})"), 
				FText::AsNumber(InMipInfo.Width), FText::AsNumber(InMipInfo.Height));
			UE_TMV_MEDIA_MESSAGE_LOG(OutMessageContext, LogApvMedia, Error, TEXT("ApvEncoderContext"), Message);
			return;
		}

		// Setup encoder options here.
		PrimaryFrameParams.w = InMipInfo.Width;
		PrimaryFrameParams.h = InMipInfo.Height;
		PrimaryFrameParams.tile_w = Align(InOptions.TileSize.X, OAPV_MB_W);
		PrimaryFrameParams.tile_h = Align(InOptions.TileSize.Y, OAPV_MB_H);
		PrimaryFrameParams.profile_idc = GetProfileIdc(InOptions.Profile);
		PrimaryFrameParams.band_idc = FMath::Clamp(static_cast<std::underlying_type_t<EApvMediaBand>>(InOptions.Band), 0, 3);
		PrimaryFrameParams.preset = GetPreset(InOptions.Preset);

		// Note: frame rate is not stored by OpenApv frame header.
		// todo: Could use metadata for this as an option (if no media container is used).
		const FFrameRate FrameRate = UE::TmvMedia::TimeUtils::ComputeFrameRateFromDuration(InTimeInfo.FrameDuration, FFrameRate(24, 1));
		PrimaryFrameParams.fps_den = FrameRate.Denominator;
		PrimaryFrameParams.fps_num = FrameRate.Numerator;

		// Rate control - Average bitrate vs constant qp.
		// Average bitrate: uses the frame rate to determine a target bit rate, see oapve_family_bitrate.
		const TOptional<int32> ConstantQP = InOptions.GetConstantQP();
		if (ConstantQP.IsSet())
		{
			const int32 MaxQP = 63 + (InOptions.GetBitDepth() - 10) * 6;
			PrimaryFrameParams.rc_type = OAPV_RC_CQP;
			PrimaryFrameParams.qp = static_cast<unsigned char>(FMath::Clamp(ConstantQP.GetValue(), 0, MaxQP));
		}
		else
		{
			PrimaryFrameParams.rc_type = OAPV_RC_ABR;	// rate control type - average bit rate
			// If target bitrate is not specified, the max coding rate of the specified band (and level) is used.
		}

		if (InMipInfo.ColorInfo.Encoding != UE::Color::EEncoding::None 
			|| InMipInfo.ColorInfo.ColorSpace != UE::Color::EColorSpace::None
			|| InMipInfo.ColorInfo.YuvMatrix != ETmvMediaFrameColorMatrix::None)
		{
			PrimaryFrameParams.color_description_present_flag = 1;	// enable writing color description in header.

			const TOptional<EApvMediaColorTransfer> ApvColorTransfer = GetApvColorTransfer(InMipInfo.ColorInfo.Encoding);
			if (ApvColorTransfer.IsSet())
			{
				PrimaryFrameParams.transfer_characteristics = ToUnderlyingType(ApvColorTransfer.GetValue());
			}
			else
			{
				UE_LOGF(LogApvMedia, Warning,
					"Encoder: Requested transfer function \"%ls\" doesn't exist in Apv, will remain \"unspecified\".",
					*GetEnumNameStringByValue<ETextureSourceEncoding>(ToUnderlyingType(InMipInfo.ColorInfo.Encoding)));
			}

			const TOptional<EApvMediaColorSpace> ApvColorSpace = GetApvColorSpace(InMipInfo.ColorInfo.ColorSpace);
			if (ApvColorSpace.IsSet())
			{
				PrimaryFrameParams.color_primaries = ToUnderlyingType(ApvColorSpace.GetValue());
			}
			else
			{
				UE_LOGF(LogApvMedia, Warning,
					"Encoder: Requested color space \"%ls\" doesn't exist in Apv, will remain \"unspecified\".",
					*GetEnumNameStringByValue<ETextureColorSpace>(ToUnderlyingType(InMipInfo.ColorInfo.ColorSpace)));
			}

			PrimaryFrameParams.matrix_coefficients = ToUnderlyingType(GetApvColorMatrix(InMipInfo.ColorInfo.YuvMatrix));
			PrimaryFrameParams.full_range_flag = ToUnderlyingType(GetApvColorMatrixRange(InMipInfo.ColorInfo.YuvMatrixRange));
		}

		// If the primary frame is already at the smallest possible size, don't add any extra mip frames.
		if (InMipInfo.bEnableMips && (PrimaryFrameParams.w > 1 || PrimaryFrameParams.h > 1))
		{
			const EApvMediaChromaFormat ChromaFormat = InOptions.GetChromaFormat();
			
			const int32 MaxNumMips = FTmvMediaUtils::GetMaxMipCountFromDimensions(PrimaryFrameParams.w, PrimaryFrameParams.h);

			// Note: start at frame index 1 because we have already done frame 0 as PrimaryFrame.
			for (int32 MipIndex = 1; MipIndex < MaxNumMips; ++MipIndex)
			{
				const int32 MipWidth = FMath::Max(1, PrimaryFrameParams.w >> MipIndex);
				const int32 MipHeight = FMath::Max(1, PrimaryFrameParams.h >> MipIndex);

				if (GetSubWidthC(ChromaFormat) == 2 && MipWidth & 0x1)
				{
					UE_LOGF(LogApvMedia, Warning, "Can't generate mip of width %d. Not a multiple of two (YUC 422/420 constraint)", MipWidth);
					break;
				}

				if (GetSubHeightC(ChromaFormat) == 2 && MipHeight & 0x1)
				{
					UE_LOGF(LogApvMedia, Warning, "Can't generate mip of height %d. Not a multiple of two (YUC 420 constraint)", MipHeight);
					break;
				}

				const int32 FrameIndex = EncoderDescriptor.max_num_frms;

				if (FrameIndex >= OAPV_MAX_NUM_FRAMES)
				{
					UE_LOGF(LogApvMedia, Warning, "Reached OpenApv encoder maximum number of frames (%d); stopping mip generation.", OAPV_MAX_NUM_FRAMES); 
					break;
				}

				EncoderDescriptor.param[FrameIndex] = PrimaryFrameParams;	// Copy primary frame parameters
				EncoderDescriptor.param[FrameIndex].w = MipWidth;
				EncoderDescriptor.param[FrameIndex].h = MipHeight;
				++EncoderDescriptor.max_num_frms;
			}
		}

		// Done once every frame's dimensions are known: the tile grid, and therefore the need
		// for relaxed tile constraints, is per frame. Smaller mips keep the conforming profile.
		int32 NumUnconstrainedFrames = 0;
		for (int32 FrameIndex = 0; FrameIndex < EncoderDescriptor.max_num_frms; ++FrameIndex)
		{
			NumUnconstrainedFrames += PromoteToUnconstrainedProfileIfNeeded(EncoderDescriptor.param[FrameIndex]) ? 1 : 0;
		}

		if (NumUnconstrainedFrames > 0)
		{
			UE_LOGF(LogApvMedia, Log,
				"ApvEncoderContext: %d of %d frames coded with an UNCONST profile (profile %d) to keep the requested %dx%d tiles. "
				"Those frames do not conform to RFC 9924.",
				NumUnconstrainedFrames, EncoderDescriptor.max_num_frms, PrimaryFrameParams.profile_idc,
				PrimaryFrameParams.tile_w, PrimaryFrameParams.tile_h);
		}

		EncoderDescriptor.threads = GetValidatedNumThreads(InOptions.NumThreads);

		// Each frame in flight has its own encoder, so reserve what this frame size can need rather than the
		// setting's maximum every time. OpenApv sizes its per-tile buffers from this too.
		const uint64 MaxSettingBytes = GetDefault<UApvMediaSettings>()->MaxEncoderBitStreamBufferSize;
		const uint64 WorstCaseBytes = ComputeWorstCaseAccessUnitBytes(EncoderDescriptor, InOptions.GetChromaFormat());
		EncoderDescriptor.max_bs_buf_size = static_cast<int>(FMath::Min<uint64>(
			(WorstCaseBytes > 0) ? FMath::Min(MaxSettingBytes, WorstCaseBytes) : MaxSettingBytes, MAX_int32));
		MaxBitStreamBytes = EncoderDescriptor.max_bs_buf_size;
		EncoderDescriptor.ops_mem = GetApvMemoryOps();

		// Report invalid bitstream buffer size.
		if (EncoderDescriptor.max_bs_buf_size <= 0)
		{
			FText Message = FText::Format(
				LOCTEXT("InvalidBitstreamSize", "Invalid MaxEncoderBitStreamBufferSize {0}. Recommended 128 MB"), FText::AsNumber(EncoderDescriptor.max_bs_buf_size));
			UE_TMV_MEDIA_MESSAGE_LOG(OutMessageContext, LogApvMedia, Error, TEXT("ApvEncoderContext"), Message);
			return;
		}

		int Err = 0;
		eid = oapve_create(&EncoderDescriptor, &Err);
		if (eid == nullptr)
		{
			FText Message = FText::Format(
				LOCTEXT("FailedCreateEncoder", "Cannot create OpenApv encoder, error: {0} ({1})"), 
				FText::FromString(GetApvErrorString(Err)), FText::AsNumber(Err));
			UE_TMV_MEDIA_MESSAGE_LOG(OutMessageContext, LogApvMedia, Error, TEXT("ApvEncoderContext"), Message);
		}
		else
		{
			UE_LOGF(LogApvMedia, Log,
				"ApvEncoderContext: created OpenApv encoder (v%ls) with %d worker threads",
				StringCast<TCHAR>(oapv_version(nullptr)).Get(), EncoderDescriptor.threads);
		}

		oapvm_cdesc_t MetadataDescriptor;
		FMemory::Memzero(&MetadataDescriptor, sizeof(oapvm_cdesc_t));
		MetadataDescriptor.ops_mem = GetApvMemoryOps();

		mid = oapvm_create(&MetadataDescriptor, &Err);
		if(OAPV_FAILED(Err))
		{
			FText Message = FText::Format(
				LOCTEXT("FailedCreateMetadata", "Cannot create OpenApv metadata container, error: {0} ({1})"), 
				FText::FromString(GetApvErrorString(Err)), FText::AsNumber(Err));
			UE_TMV_MEDIA_MESSAGE_LOG(OutMessageContext, LogApvMedia, Error, TEXT("ApvEncoderContext"), Message);
		}
	}

	FApvEncoderContext::~FApvEncoderContext()
	{
		if (eid != nullptr)
		{
			oapve_delete(eid);
			eid = nullptr;
		}
		if (mid != nullptr)
		{
			oapvm_delete(mid);
			mid = nullptr;
		}
	}
}

#undef LOCTEXT_NAMESPACE