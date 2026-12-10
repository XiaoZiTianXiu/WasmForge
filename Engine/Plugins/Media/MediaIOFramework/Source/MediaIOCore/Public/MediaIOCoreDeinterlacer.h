// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "ColorManagement/ColorSpace.h"
#include "Containers/Array.h"
#include "MediaIOCoreDefinitions.h"
#include "MediaIOCoreTextureSampleBase.h"
#include "Templates/SharedPointer.h"

#include "MediaIOCoreDeinterlacer.generated.h"

#define UE_API MEDIAIOCORE_API

namespace UE::MediaIOCore
{
	/** Description of a video frame. */
	struct FVideoFrame
	{
		FVideoFrame(const void* InVideoBuffer
		, uint32 InBufferSize
		, uint32 InStride
		, uint32 InWidth
		, uint32 InHeight
		, EMediaTextureSampleFormat InSampleFormat
		, FTimespan InTime
		, const FFrameRate& InFrameRate
		, const TOptional<FTimecode>& InTimecode
		, TSharedPtr<FNativeMediaSourceColorSettings, ESPMode::ThreadSafe> InSourceColorSettings
		, TOptional<FTimecode> InTimecodeF2 = TOptional<FTimecode>())
			: VideoBuffer(InVideoBuffer)
			, BufferSize(InBufferSize)
			, Stride(InStride)
			, Width(InWidth)
			, Height(InHeight)
			, SampleFormat(InSampleFormat)
			, Time(InTime)
			, FrameRate(InFrameRate)
			, Timecode(InTimecode)
			, SourceColorSettings(InSourceColorSettings)
			, TimecodeF2(MoveTemp(InTimecodeF2))
		{
		}

		const void* VideoBuffer;
		uint32 BufferSize;
		uint32 Stride;
		uint32 Width;
		uint32 Height;
		EMediaTextureSampleFormat SampleFormat;
		FTimespan Time;

		/** Held by reference, so it must outlive this FVideoFrame. Do not bind a temporary. */
		const FFrameRate& FrameRate;

		/**
		 * Timecode of the frame, which for an interlaced source is the timecode of its first field.
		 * Held by reference, so it must outlive this FVideoFrame. Do not bind a temporary.
		 */
		const TOptional<FTimecode>& Timecode;

		TSharedPtr<FNativeMediaSourceColorSettings, ESPMode::ThreadSafe> SourceColorSettings;

		/**
		 * Timecode of the temporally-second field, for sources that know their own timecode convention.
		 * Left unset, the bob deinterlacer derives it by advancing Timecode one tick of FrameRate - one
		 * field only where FrameRate is the field rate (truly interlaced sources); segmented-frame sources
		 * report a frame rate, so derived and supplied values alike advance a whole frame there.
		 *
		 * Read only by FBobDeinterlacer, and only while MediaIO.Deinterlacer.StaggerFrames is enabled;
		 * otherwise every sample is stamped with Timecode (the legacy behavior).
		 *
		 * Held by value, unlike Timecode and FrameRate above, so it is safe to pass a temporary.
		 */
		TOptional<FTimecode> TimecodeF2;

		UE_DEPRECATED(5.8, "Deprecated constructor. Please use FNativeMediaSourceColorSettings variant.")
		FVideoFrame(const void* InVideoBuffer
			, uint32 InBufferSize
			, uint32 InStride
			, uint32 InWidth
			, uint32 InHeight
			, EMediaTextureSampleFormat InSampleFormat
			, FTimespan InTime
			, const FFrameRate& InFrameRate
			, const TOptional<FTimecode>& InTimecode
PRAGMA_DISABLE_DEPRECATION_WARNINGS
			, const UE::MediaIOCore::FColorFormatArgs& InColorFormatArgs
PRAGMA_ENABLE_DEPRECATION_WARNINGS
		)
			: VideoBuffer(InVideoBuffer)
			, BufferSize(InBufferSize)
			, Stride(InStride)
			, Width(InWidth)
			, Height(InHeight)
			, SampleFormat(InSampleFormat)
			, Time(InTime)
			, FrameRate(InFrameRate)
			, Timecode(InTimecode)
			, SourceColorSettings(nullptr)
		{
		}
	};

	/**
	 * Handles deinterlacing a video signal.
	 */
	class FDeinterlacer
	{
	public:
		DECLARE_DELEGATE_RetVal(TSharedPtr<FMediaIOCoreTextureSampleBase>, FOnAcquireSample_AnyThread);

		FDeinterlacer() = default;
		FDeinterlacer(FOnAcquireSample_AnyThread InOnAcquireSample, EMediaIOInterlaceFieldOrder InInterlaceFieldOrder) 
			: AcquireSampleDelegate(MoveTemp(InOnAcquireSample))
			, InterlaceFieldOrder(InInterlaceFieldOrder)
		{
		}

		virtual ~FDeinterlacer() = default;
        
		/**
		 * Default implementation which applies no deinterlacing.
		 * @param InVideoFrame The video buffer and its metadata.
		 * @return Zero or more samples depending on the deinterlacing method. Subclasses that fill a
		 *         full-height output reject a frame whose geometry they cannot use, and sample acquisition
		 *         can fail, so always check Num() rather than assuming a count. This pass-through
		 *         implementation hands the source buffer along as-is.
		 */
		UE_API virtual TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> Deinterlace(const FVideoFrame& InVideoFrame) const;
	protected:
		/** Delegate called to acquire samples. */
		FOnAcquireSample_AnyThread AcquireSampleDelegate;
		/** What order should fields be read in. */
		EMediaIOInterlaceFieldOrder InterlaceFieldOrder = EMediaIOInterlaceFieldOrder::TopFieldFirst; 
	};
	
	/**
	 * One output sample per field at full vertical resolution, which doubles temporal resolution when
	 * MediaIO.Deinterlacer.StaggerFrames separates the two in time. Returns up to two samples; a rejected
	 * frame or a failed sample acquisition yields fewer, so check Num() before indexing.
	 *
	 * Each field's fabricated in-between lines are averaged from the neighboring same-field lines wherever
	 * two of them exist and copied from the field line wherever they do not. They are copied throughout
	 * instead when MediaIO.Deinterlacer.BobInterpolate is off or the pixel format cannot be averaged.
	 */
	class FBobDeinterlacer : public FDeinterlacer
	{
	public:
		FBobDeinterlacer(FOnAcquireSample_AnyThread InOnAcquireSample, EMediaIOInterlaceFieldOrder InInterlaceFieldOrder)
			: FDeinterlacer(MoveTemp(InOnAcquireSample), InInterlaceFieldOrder)
		{
		}
		virtual TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> Deinterlace(const FVideoFrame& InVideoFrame) const override;
	};

	/**
	 * Up to one sample per source frame: each line of the first field is averaged with its adjacent line from
	 * the other field and the result emitted twice to fill the full height. For pixel formats that cannot be
	 * averaged, the first field's line is duplicated instead - the even source row under TopFieldFirst, the
	 * odd one under BottomFieldFirst.
	 */
	class FBlendDeinterlacer : public FDeinterlacer
	{
	public:
		FBlendDeinterlacer(FOnAcquireSample_AnyThread InOnAcquireSample, EMediaIOInterlaceFieldOrder InInterlaceFieldOrder)
			: FDeinterlacer(MoveTemp(InOnAcquireSample), InInterlaceFieldOrder)
		{
		}
		virtual TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> Deinterlace(const FVideoFrame& InVideoFrame) const override;
	};

	/**
	 * Discards one of the fields (based on InterlaceFieldOrder) and line-doubles the kept field to full
	 * height, for up to one sample per source frame. Halves temporal resolution, and halves vertical
	 * detail as well: the discarded field's lines are gone, and line-doubling restores the output height
	 * without recovering them.
	 */
	class FDiscardDeinterlacer : public FDeinterlacer
	{
	public:
		FDiscardDeinterlacer(FOnAcquireSample_AnyThread InOnAcquireSample, EMediaIOInterlaceFieldOrder InInterlaceFieldOrder)
			: FDeinterlacer(MoveTemp(InOnAcquireSample), InInterlaceFieldOrder)
		{
		}
		virtual TArray<TSharedRef<FMediaIOCoreTextureSampleBase>> Deinterlace(const FVideoFrame& InVideoFrame) const override;
	};
	
	
}

/**
 * Represents a deinterlacing algorithm. Will dictate how the incoming video signal is converted from interlace to a progressive signal.
 */
UCLASS(MinimalAPI, Abstract, editinlinenew)
class UVideoDeinterlacer : public UObject
{
	GENERATED_BODY()
public:
	/**
	 * Creates an instance of a FDeinterlacer that represents a deinterlacing algorithm.
	 */
	virtual TSharedPtr<UE::MediaIOCore::FDeinterlacer> Instantiate(UE::MediaIOCore::FDeinterlacer::FOnAcquireSample_AnyThread InAcquireSampleDelegate, EMediaIOInterlaceFieldOrder InInterlaceFieldOrder) const PURE_VIRTUAL(UVideoDeinterlacer::Instantiate, return nullptr; );
};


/** Doubles the frame rate by treating each field as its own moment. Smoothest motion when the engine can sustain the doubled rate. */
UCLASS(MinimalAPI)
class UBobDeinterlacer : public UVideoDeinterlacer
{
	GENERATED_BODY()
public:
	virtual TSharedPtr<UE::MediaIOCore::FDeinterlacer> Instantiate(UE::MediaIOCore::FDeinterlacer::FOnAcquireSample_AnyThread InAcquireSampleDelegate, EMediaIOInterlaceFieldOrder InInterlaceFieldOrder) const override
	{
		return MakeShared<UE::MediaIOCore::FBobDeinterlacer>(MoveTemp(InAcquireSampleDelegate), InInterlaceFieldOrder);
	}
};

/** Combines both fields into a single full-resolution image. Moving objects appear slightly ghosted. */
UCLASS(MinimalAPI)
class UBlendDeinterlacer : public UVideoDeinterlacer
{
	GENERATED_BODY()
public:
	virtual TSharedPtr<UE::MediaIOCore::FDeinterlacer> Instantiate(UE::MediaIOCore::FDeinterlacer::FOnAcquireSample_AnyThread InAcquireSampleDelegate, EMediaIOInterlaceFieldOrder InInterlaceFieldOrder) const override
	{
		return MakeShared<UE::MediaIOCore::FBlendDeinterlacer>(MoveTemp(InAcquireSampleDelegate), InInterlaceFieldOrder);
	}
};

/** Keeps a single field and line-doubles it. Simple and clean, but with reduced vertical detail. */
UCLASS(MinimalAPI)
class UDiscardDeinterlacer : public UVideoDeinterlacer
{
	GENERATED_BODY()
public:
	virtual TSharedPtr<UE::MediaIOCore::FDeinterlacer> Instantiate(UE::MediaIOCore::FDeinterlacer::FOnAcquireSample_AnyThread InAcquireSampleDelegate, EMediaIOInterlaceFieldOrder InInterlaceFieldOrder) const override
	{
		return MakeShared<UE::MediaIOCore::FDiscardDeinterlacer>(MoveTemp(InAcquireSampleDelegate), InInterlaceFieldOrder);
	}
};

#undef UE_API
