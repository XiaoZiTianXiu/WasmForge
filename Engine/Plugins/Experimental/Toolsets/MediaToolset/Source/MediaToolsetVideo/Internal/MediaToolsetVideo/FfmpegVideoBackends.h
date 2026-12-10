// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "MediaToolsetVideo/VideoFileWriter.h"
#include "MediaToolsetVideo/VideoFrameReader.h"
#include "Templates/UniquePtr.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Templates/Function.h"
#endif

/**
 * Video backends that launch the ffmpeg and ffprobe programs rather than linking a media framework, so a machine
 * needs only ffmpeg on its PATH, or at r.MediaToolsetVideo.FfmpegPath. Available wherever processes can be
 * launched, Windows included.
 */
namespace UE::MediaToolsetVideo
{
	/**
	 * A stretch of wall time longer than r.MediaToolsetVideo.FfmpegMaxGapFillSeconds with no new frame, which the ffmpeg
	 * writer shortened to that limit in the file. Everything after it is earlier in the file than in wall time by
	 * RealSeconds minus the limit.
	 */
	struct FFfmpegCollapsedGap
	{
		/** Where the gap starts in the file's timeline. */
		double MediaTimeSeconds = 0.0;

		/** How long the gap really was. */
		double RealSeconds = 0.0;
	};

	/** Whether ffmpeg can be launched and offers an H.264 encoder. OutError names what is missing. */
	[[nodiscard]] MEDIATOOLSETVIDEO_API bool IsFfmpegWriterAvailable(FString& OutError);

	/** Whether ffmpeg and ffprobe can both be launched. OutError names what is missing. */
	[[nodiscard]] MEDIATOOLSETVIDEO_API bool IsFfmpegReaderAvailable(FString& OutError);

	/** An ffmpeg-process writer, or nullptr on a platform that cannot launch processes. */
	[[nodiscard]] MEDIATOOLSETVIDEO_API TUniquePtr<IVideoFileWriter> CreateFfmpegVideoFileWriter();

	/** As above, launching ExecutablePath, already resolved, rather than resolving r.MediaToolsetVideo.FfmpegPath at Open. */
	[[nodiscard]] MEDIATOOLSETVIDEO_API TUniquePtr<IVideoFileWriter> CreateFfmpegVideoFileWriterAt(const FString& ExecutablePath);

	/** An ffmpeg-process reader, or nullptr on a platform that cannot launch processes. */
	[[nodiscard]] MEDIATOOLSETVIDEO_API TUniquePtr<IVideoFrameReader> CreateFfmpegVideoFrameReader();

#if WITH_DEV_AUTOMATION_TESTS
	/** Overrides that let tests force ffmpeg failures the real configuration never produces. */
	struct FFfmpegWriterTestOptions
	{
		/** Launched in place of the resolved ffmpeg when set. */
		FString ExecutablePath;

		/** Passed to -c:v in place of the probed encoder when set. */
		FString Encoder;

		/** Launched in place of the encoding arguments when set, to stand in a child that misbehaves. */
		TArray<FString> ArgumentsOverride;

		/** Overrides r.MediaToolsetVideo.FfmpegStallTimeoutSeconds when 0 or more. */
		double StallTimeoutSeconds = -1.0;

		/** Overrides r.MediaToolsetVideo.FfmpegMaxGapFillSeconds when 0 or more. */
		double MaxGapFillSeconds = -1.0;

		/**
		 * Receives ffmpeg's stdin read end once ffmpeg has started, in place of the writer closing its copy, and must
		 * close it with FPlatformProcess::ClosePipe. While it stays open, killing ffmpeg does not break the pipe, as
		 * when an unrelated process inherited a copy. Called on the thread that opens the writer.
		 */
		TFunction<void(void* ChildStdInRead)> OnChildStdInRead;

		/** Called on the writing thread just before each frame's bytes go to ffmpeg's stdin. */
		TFunction<void()> OnStdInWrite;
	};

	[[nodiscard]] TUniquePtr<IVideoFileWriter> CreateFfmpegVideoFileWriterForTesting(const FFfmpegWriterTestOptions& Options);

	/** The gaps a writer from CreateFfmpegVideoFileWriterForTesting has collapsed so far. */
	TArray<FFfmpegCollapsedGap> GetFfmpegWriterCollapsedGapsForTesting(const IVideoFileWriter& Writer);

	/** The ffmpeg process id of a writer from CreateFfmpegVideoFileWriterForTesting, or 0 when none is running. */
	uint32 GetFfmpegWriterProcessIdForTesting(const IVideoFileWriter& Writer);

	/** A reader that reports each ffmpeg process it starts, so a test can check that process afterwards. */
	[[nodiscard]] TUniquePtr<IVideoFrameReader> CreateFfmpegVideoFrameReaderForTesting(TFunction<void(uint32 ProcessId)> OnProcessLaunched);
#endif
}
