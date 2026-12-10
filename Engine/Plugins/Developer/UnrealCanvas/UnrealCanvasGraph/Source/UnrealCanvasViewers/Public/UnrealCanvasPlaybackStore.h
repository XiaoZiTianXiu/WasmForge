// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Optional.h"

/** Where a video was and whether it was running. */
struct FUnrealCanvasPlaybackMark
{
	/** Playhead, absolute. Ticks rather than a fraction because the thing being restored is a FRAME --
	 *  the user is comparing the same moment across render passes, and a fraction re-derived against a
	 *  slightly different duration lands on a neighbouring frame. */
	int64 TimeTicks = 0;

	/** Intent, not the player's current state: what the viewer was ASKED for. A player can report
	 *  stopped for a tick while opening or seeking, and restoring that reading would pause a video the
	 *  user had playing. */
	bool bPlaying = false;
};

/**
 * Where each video was, so a rebuilt viewer can pick it up rather than start over.
 *
 * A Slate viewer does not survive the thing that hosts it. Switching render pass rebuilds the node
 * body, which destroys the `SUnrealCanvasMediaPreview` and constructs another against a different file --
 * and a fresh `UMediaPlayer` is at frame zero and plays if it was told to. So switching from Beauty
 * to Depth threw away both halves of what the user was looking at: the frame, and whether it was
 * moving. Comparing one moment across passes -- the reason the picker exists -- was impossible,
 * because arriving at Depth meant re-finding the frame by hand, against a clip that had started
 * playing on its own.
 *
 * Keyed by an opaque string the caller chooses, which is what makes this general: today it is the
 * node's identity, so every surface showing that node's video agrees; if some future surface wants
 * a narrower notion of "the same video" it changes its key and nothing here moves.
 *
 * Session-scoped and deliberately not persisted, which is the same regression `FUnrealCanvasViewStateStore`
 * documents: reopening the editor starts every video at its first frame. Writing playhead positions
 * into canvas JSON would dirty a document for browsing it, and the web UI does not record one either.
 */
class UNREALCANVASVIEWERS_API FUnrealCanvasPlaybackStore
{
public:
	static FUnrealCanvasPlaybackStore& Get();

	/** Unset when this key has never been recorded -- which is the signal to honour Autoplay and start
	 *  at the beginning, i.e. the behaviour every viewer had before this existed. */
	TOptional<FUnrealCanvasPlaybackMark> Find(const FString& Key) const;

	/** No-op for an empty key, so a caller with no identity to offer needs no branch of its own. */
	void Record(const FString& Key, const FUnrealCanvasPlaybackMark& Mark);

	/** For tests: a gate that asserts "a fresh video starts at frame one" has to be able to get back to
	 *  a session that has never played anything. */
	void Reset() { Marks.Reset(); }

private:
	TMap<FString, FUnrealCanvasPlaybackMark> Marks;
};
