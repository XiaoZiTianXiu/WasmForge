// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Delegates/Delegate.h"

/**
 * Background TMV transcodes of the videos Unreal Canvas's viewers play.
 *
 * A long-GOP source (H.264 from a camera or a screen recorder) costs a full player seek per scrub
 * position or frame step. TMV is all-intra, so once a clip has one, stepping and scrubbing are cheap.
 *
 * This is a cache, not project content: the TMV lives under Saved/UnrealCanvasTmvCache, keyed by the
 * source's content (size plus the first and last megabyte), so the same clip at another path shares
 * it. The source stays the node's file. Losing the cache costs one more transcode.
 *
 * A port-only copy of UnrealCanvasBridge's FUnrealCanvasPunchTmvCache, sharing its folder and keys, so a
 * TMV either one made is found by the other.
 */
class UNREALCANVASVIEWERS_API FUnrealCanvasTmvCache
{
public:
	enum class EState : uint8
	{
		None,
		Encoding,
		Ready,
		Failed,
	};

	/** The finished TMV for Source, or empty. */
	static FString FindReady(const FString& Source);

	/**
	 * Queues a transcode of Source unless one is ready, queued or has failed.
	 *
	 * @param SourcePlayer The media player that reads Source. The transcode uses the same one: left to
	 *        UE's own choice, a player that refuses the file can win (WebMMedia for an H.264 .mkv).
	 * @param bRetryFailed Asked for by the user: a transcode that failed earlier this session is tried
	 *        again instead of left alone.
	 */
	static void Request(const FString& Source, FName SourcePlayer, bool bRetryFailed = false);

	/** State of Source's transcode, and its 0..1 progress while encoding. Keyed as FindReady is, so a
	 *  file changed in place reads as new content. */
	static EState GetState(const FString& Source, float* OutProgress = nullptr);

	/** Source's TMV would not play: its file and done marker are deleted and its state becomes Failed,
	 *  so asking again builds a new one instead of finding this one ready, now or next session. A
	 *  transcode of the same content that is already running is left alone: its output replaces the
	 *  bad file. */
	static void Invalidate(const FString& Source);

	/** Whether a file is itself a TMV, so it is never transcoded again. */
	static bool IsTmv(const FString& File);

	/** Where Source's TMV lives, finished or not. Empty when Source is not a readable file. */
	static FString TmvPathFor(const FString& Source);

	/** A transcode ended: the source it was asked for, its TMV, and whether that is now ready. */
	DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnFinished, const FString& /*Source*/, const FString& /*TmvPath*/, bool /*bReady*/);
	static FOnFinished& OnFinished();
};
