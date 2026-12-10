// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/**
 * Background TMV transcodes of videos the hole punch plays.
 *
 * A long-GOP source (H.264 from a camera or a screen recorder) costs a full
 * player seek per scrub position or frame step. TMV is all-intra, so once a
 * clip has one, stepping and scrubbing are cheap. The media tier asks for a
 * transcode the first time the user scrubs or steps, and swaps to the TMV when
 * it is ready.
 *
 * This is a cache, not project content: the TMV lives under
 * Saved/UnrealCanvasTmvCache, keyed by the source's content (size plus the first and
 * last megabyte), so the same clip at another path shares it. The source stays
 * the node's file. Losing the cache costs one more transcode.
 *
 * TMVs are encoded at the APV encoder's Standard quality, about a third of the
 * size of its Maximum. A TMV made with other encoder settings
 * is rebuilt the next time it is asked for.
 */
class FUnrealCanvasPunchTmvCache
{
public:
	enum class EState : uint8
	{
		None,
		Encoding,
		Ready,
		Failed,
	};

	/** The finished TMV for Source, made with the current encoder settings, or empty. */
	static FString FindReady(const FString& Source);

	/**
	 * Queues a transcode of Source unless one is ready, queued or has failed.
	 *
	 * @param SourcePlayer The media player that opened Source for the punch. The
	 *        transcode reads Source with the same one: left to UE's own choice, a
	 *        player that refuses the file can win (WebMMedia for an H.264 .mkv).
	 * @param bRetryFailed Asked for by the user: a transcode that failed earlier
	 *        this session is tried again instead of left alone.
	 */
	static void Request(const FString& Source, FName SourcePlayer, bool bRetryFailed = false);

	/** State of Source's transcode, and its 0..1 progress while encoding.
	 *  Keyed as FindReady is, so a file changed in place reads as new content. */
	static EState GetState(const FString& Source, float* OutProgress = nullptr);

	/** Source's TMV would not play: its file and done marker are deleted and its
	 *  state becomes Failed, so Make TMV builds a new one instead of finding this
	 *  one ready again, now or next session. A transcode of the same content that
	 *  is already running is left alone: its output replaces the bad file. */
	static void Invalidate(const FString& Source);

	/** Whether a file is itself a TMV, so it is never transcoded again. */
	static bool IsTmv(const FString& File);
};
