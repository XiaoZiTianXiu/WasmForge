// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Math/IntPoint.h"
#include "Templates/Function.h"
#include "Templates/UniquePtr.h"

struct FImage;
struct IMFMediaType;
struct IMFSample;

namespace UE::MediaToolsetVideo
{
	/** Whether Dimensions rows of BGRA, walked from RowOffset at a signed Pitch, stay inside BufferBytes. */
	MEDIATOOLSETVIDEO_API bool IsFrameBufferRangeValid(uint64 BufferBytes, uint64 RowOffset, int32 Pitch, FIntPoint Dimensions);

#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION
	/**
	 * Whether every Media Foundation module this reader delay-loads is present, naming the first
	 * missing one in OutError. A call into a missing delay-loaded module raises a structured
	 * exception instead of returning a failure, so anything reaching Media Foundation has to ask
	 * before its first call rather than checking the result of one.
	 */
	MEDIATOOLSETVIDEO_API bool IsMediaFoundationInstalled(FString& OutError);
#endif

/** Properties of a video file, as reported by its container. */
struct FVideoFileInfo
{
	double DurationSeconds = 0.0;
	FIntPoint Dimensions = FIntPoint::ZeroValue;
	double FrameRate = 0.0;
	int64 FrameCount = 0;
	bool bHasAudio = false;
	FString VideoCodec;
};

/**
 * Decodes frames from a video file at requested timestamps.
 *
 * Timestamp-addressed rather than index-addressed on purpose: screen recordings
 * are frequently variable-frame-rate, which makes a frame index meaningless
 * while a time remains exact.
 */
class IVideoFrameReader
{
public:
	virtual ~IVideoFrameReader() = default;

	/** Opens the file and reads its properties. Returns false and sets OutError on failure. */
	virtual bool Open(const FString& FilesystemPath, FString& OutError) = 0;

	virtual const FVideoFileInfo& GetInfo() const = 0;

	/**
	 * Decodes the frame whose presentation interval covers InTimeSeconds into OutImage as
	 * BGRA8, never merely the nearest frame decoded on the way there. Times on both sides are
	 * the file's presentation timeline, so an edit-list offset is corrected for here rather
	 * than by callers.
	 *
	 * OutActualTimeSeconds receives that frame's own time, at or before the request by up to
	 * one frame interval, and callers must report it in place of the request: a file whose
	 * leading frames prime the decoder answers an early request with a later frame instead.
	 *
	 * Out-of-range times clamp into the declared duration, so a container declaring none fails
	 * such a request rather than approximating it.
	 *
	 * ShouldAbort is polled between decoded samples, not merely between requested frames: a single
	 * seek can walk thousands of samples, so a coarser check would leave a caller waiting on work
	 * it has already abandoned. Returning true makes this call fail with an error naming the
	 * abort; it does not produce a partial frame.
	 */
	virtual bool ReadFrameAt(double InTimeSeconds, FImage& OutImage,
		double& OutActualTimeSeconds, TFunctionRef<bool()> ShouldAbort, FString& OutError) = 0;

	/** Creates a reader from the backend r.MediaToolsetVideo.Backend selects, read now, or nullptr where that backend does not exist. */
	[[nodiscard]] MEDIATOOLSETVIDEO_API static TUniquePtr<IVideoFrameReader> Create();
};

#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION && WITH_DEV_AUTOMATION_TESTS
bool CopyVideoSampleForTesting(
	IMFSample& Sample,
	FIntPoint Dimensions,
	int32 Stride,
	FImage& OutImage,
	FString& OutError);

/** As above, keeping only the ApertureSize rectangle at ApertureOffset within the Dimensions frame. */
bool CopyVideoSampleForTesting(
	IMFSample& Sample,
	FIntPoint Dimensions,
	int32 Stride,
	FIntPoint ApertureOffset,
	FIntPoint ApertureSize,
	FImage& OutImage,
	FString& OutError);

/** Reads Type's MF_MT_MINIMUM_DISPLAY_APERTURE as the reader does when it crops decoded frames. */
bool GetMinimumDisplayApertureForTesting(IMFMediaType& Type, FIntPoint FrameSize, FIntPoint& OutOffset, FIntPoint& OutSize);
#endif

}
