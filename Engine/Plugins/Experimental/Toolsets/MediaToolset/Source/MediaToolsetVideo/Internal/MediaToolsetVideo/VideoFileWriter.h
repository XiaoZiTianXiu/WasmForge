// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Math/Color.h"
#include "Math/IntPoint.h"
#include "Templates/UniquePtr.h"

namespace UE::MediaToolsetVideo
{
	/** The implementations behind IVideoFileWriter and IVideoFrameReader, as r.MediaToolsetVideo.Backend names them. */
	enum class EVideoBackend : uint8
	{
		MediaFoundation,
		Ffmpeg,
	};

	/**
	 * Which writer a recording creates, settled on the game thread when it starts so its worker reads no settings and
	 * makes the writer IsSupported checked.
	 */
	struct FVideoWriterSelection
	{
		EVideoBackend Backend = EVideoBackend::MediaFoundation;

		/** For Ffmpeg, the executable resolved from r.MediaToolsetVideo.FfmpegPath, or empty to resolve it at Open. */
		FString FfmpegExecutablePath;
	};

	/** Encodes timestamped BGRA8 frames to an H.264 MP4. Created, used and destroyed on one thread, apart from RequestAbort. */
	class IVideoFileWriter
	{
	public:
		/** Destroying a writer before Finalize succeeds deletes its .partial file; nothing exists at the final path. */
		virtual ~IVideoFileWriter() = default;

		/**
		 * Creates FilesystemPath + ".partial", failing rather than replacing one that already exists. Dimensions are
		 * rounded down to even and must then be at least 2x2. FrameRate is nominal; per-frame timestamps are authoritative.
		 */
		virtual bool Open(const FString& FilesystemPath, FIntPoint Dimensions, double FrameRate, FString& OutError) = 0;

		/** The dimensions Open settled on, after rounding. */
		virtual FIntPoint GetDimensions() const = 0;

		/** Appends one top-down BGRA8 frame of GetDimensions() pixels. TimeSeconds must strictly increase from zero. */
		virtual bool WriteFrame(TConstArrayView<FColor> Pixels, double TimeSeconds, FString& OutError) = 0;

		/** Flushes, closes, and renames the .partial file to FilesystemPath, failing rather than replacing a file there. */
		virtual bool Finalize(FString& OutError) = 0;

		/**
		 * Appends anything about the file written so far that its user should be told, such as stretches the writer
		 * shortened, and forgets it, so each warning is collected once.
		 */
		virtual void CollectWarnings(TArray<FString>& OutWarnings)
		{
		}

		/**
		 * How much shorter the file is than the timestamps it was given, from stretches without new frames that the
		 * writer cut down. Frames after such a stretch sit earlier in the file by the amount cut before them.
		 */
		virtual double GetShortenedSeconds() const
		{
			return 0.0;
		}

		/**
		 * Any thread, while the owning thread may be inside WriteFrame or Finalize. A writer whose calls can wait on
		 * another process indefinitely overrides this to make that call, and every later one, fail promptly, so the
		 * owner can abandon the writer. The default does nothing, for writers whose calls only take as long as the
		 * encoding itself. The writer must still be destroyed on its owning thread, which deletes the .partial file.
		 */
		virtual void RequestAbort()
		{
		}

		/**
		 * A writer from the backend r.MediaToolsetVideo.Backend selects, read now, or nullptr where that backend does
		 * not exist. It does not check that the backend can run; see IsSupported.
		 */
		[[nodiscard]] MEDIATOOLSETVIDEO_API static TUniquePtr<IVideoFileWriter> Create();

		/**
		 * Whether Create's writer can work here, checked without starting one. On failure OutError names the selected
		 * backend and what it is missing, such as the ffmpeg executable or a Media Foundation DLL. The first check of
		 * an ffmpeg executable runs it once to list its encoders; later checks of the same path are cached.
		 */
		[[nodiscard]] MEDIATOOLSETVIDEO_API static bool IsSupported(FString& OutError);
	};
}
