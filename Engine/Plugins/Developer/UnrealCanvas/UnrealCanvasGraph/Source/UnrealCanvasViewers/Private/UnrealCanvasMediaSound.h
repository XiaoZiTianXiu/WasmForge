// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UMediaPlayer;
class UMediaSoundComponent;

/**
 * Sound for Unreal Canvas's video viewers.
 *
 * One mute setting for every viewer, saved per user and sound on by default: a clip with sound is heard
 * without looking for a toggle, and sound plays only while the user plays a video, so a canvas full of clips
 * stays quiet. The punch in the Unreal Canvas panel (UnrealCanvasBridge, UnrealCanvasPunchSound) uses the same setting.
 */
struct FSlateBrush;

namespace UnrealCanvasMediaSound
{
	bool IsMuted();
	void SetMuted(bool bMuted);

	/** The web player's speaker glyphs (VideoTransportBar.tsx MuteIcon), for the mute toggle. */
	const FSlateBrush* SpeakerBrush(bool bMuted);
}

/**
 * Plays a media player's sound through the editor's audio, with no world: the recipe the Media Player
 * editor uses (SMediaPlayerEditorOutput). The sound runs exactly while the player plays; muted, it keeps
 * running silent, so the player's audio clock, which paces its pictures, does not stop.
 */
class FUnrealCanvasMediaSound
{
public:
	FUnrealCanvasMediaSound();
	~FUnrealCanvasMediaSound();

	/** Takes the player's sound. No-op when the editor runs without sound (-nosound). */
	void Attach(UMediaPlayer* Player);
	void Detach();
	bool IsAttached() const { return Component.IsValid(); }

	/** Every tick. `bAudible` false keeps the sound silent (muted, or a compare's follower). */
	void Tick(bool bAudible);

	/** How loud the sound is right now, 0 when silent or not following. For tests (UnrealCanvas.Media.SoundEnvelope). */
	float GetEnvelope() const;

private:
	TStrongObjectPtr<UMediaSoundComponent> Component;
	TWeakObjectPtr<UMediaPlayer> Player;
	bool bStarted = false;
	float AppliedVolume = -1.f;
};

/**
 * The sound of a video whose picture comes from a file that has none: a TMV, played by ImgMedia, which has
 * no audio. A second player on the source plays the sound, its video track off.
 *
 * While both play, the sound is the clock and the picture follows it: a slightly slower or faster picture
 * for small drift, a seek for large (a TMV seeks in a few milliseconds). Starting is sound first: the picture
 * holds its frame until the sound is running, then joins it. While paused, the sound player moves to the
 * picture once the picture has been still for a moment, so the next play starts at once.
 *
 * Whenever the sound cannot lead (muted, no sound, a failed or stalled player) the picture plays on its own.
 */
class FUnrealCanvasSoundCompanion
{
public:
	FUnrealCanvasSoundCompanion();
	~FUnrealCanvasSoundCompanion();

	/** Opens the source for its sound, with each of `Players` in turn until one plays it (NAME_None is UE's
	 *  own choice, and so is an empty list). */
	void Open(const FString& SourcePath, const TArray<FName>& Players);

	/** Takes over a player already playing the source (a swap to the TMV), so the sound carries on. */
	void Adopt(TStrongObjectPtr<UMediaPlayer>&& SourcePlayer, TUniquePtr<FUnrealCanvasMediaSound>&& SourceSound);

	/** Lets go of the player. Keeps the verdict (MayHaveSound) for the viewer to read after a Tick that closed. */
	void Close();
	bool IsOpen() const { return Player.IsValid(); }

	/** Whether the sound decides when the picture plays: open, and this play has not given up on it. While it
	 *  leads, the viewer leaves starting the picture to this. */
	bool Leads() const;

	/** False once the source turned out to have no sound track, or its player failed. This is closed then, and
	 *  the picture plays on its own. A start that times out is not a verdict: the next play tries again. */
	bool MayHaveSound() const { return !bNoSound; }

	/** Why MayHaveSound is false: the source has no sound track, rather than a player that failed. */
	bool FoundNoSoundTrack() const { return bNoSoundTrack; }

	/** True once the source is open and has a sound track. */
	bool HasSoundTrack() const;

	/**
	 * Every tick. `Picture` is the picture's player, `bWantsPlaying` what the user asked for, `bAudible`
	 * whether the sound should be heard, and `IntendedTicks` where the user put the playhead, which is ahead
	 * of the picture's own time while a seek is on its way. Inaudible, this lets the picture run on its own.
	 */
	void Tick(UMediaPlayer& Picture, bool bWantsPlaying, bool bAudible, float PictureFps, int64 IntendedTicks);

	/** Only the sound's own upkeep, for while the picture's player is reopening (a swap) and must not be
	 *  driven. Tick does this too. */
	void TickSound(bool bAudible);

	/** The picture was moved while playing. Both restart from there, sound first. */
	void NoteSeek();

	/** Stops the sound now, for a viewer paused while it does not drive this (mid-swap, or from outside).
	 *  The next play starts sound first. */
	void Pause();

	/** Whether the picture is waiting for the sound: held on its frame, or asked to play and not started. */
	bool IsHoldingPicture() const;

	/** The sound player's time and loudness, for tests. */
	FTimespan GetSoundTime() const;
	float GetEnvelope() const;

private:
	/** Alone: this play gave up waiting for the sound, and the picture runs without it until the next play
	 *  or seek. */
	enum class EPhase : uint8 { Idle, Starting, Running, Alone };

	/** Close, and forget everything about the last source: Open and Adopt start a fresh one. */
	void Reset();

	/** The time of the last sound heard, in ticks, or -1 when there is none. */
	int64 RenderedTicks() const;

	/** Whether a start holds the picture until the sound runs. Not after starts have timed out a few times in a
	 *  row: then the picture starts at once and the sound joins it when it runs. */
	bool HoldsStarts() const;

	/** Opens the source with the next candidate player. False when none is left that takes it. */
	bool OpenNextPlayer();

	/** Hands the picture back: starts it if this held or deferred its start, at its own speed if Running
	 *  had changed it. Called before leaving a phase. */
	void ReleasePicture(UMediaPlayer& Picture, bool bWantsPlaying);

	TStrongObjectPtr<UMediaPlayer> Player;
	TUniquePtr<FUnrealCanvasMediaSound> Sound;
	FString SourcePath;
	TArray<FName> Players;
	int32 NextPlayer = 0;
	bool bWasReady = false;

	EPhase Phase = EPhase::Idle;
	bool bNoSound = false;
	bool bNoSoundTrack = false;
	bool bVideoOff = false;
	int32 FailedStarts = 0;

	/** A play the viewer left to this to start, since the sound goes first. Paid by starting the picture. */
	bool bOwesPicturePlay = false;
	bool bLastWantsPlaying = false;

	double StartDeadline = 0.0;
	int64 StartFromTicks = 0;

	/** While starting: whether the sound player has been sent to the start position and told to play. It
	 *  waits for the player to be ready first, since a seek before that is dropped. */
	bool bStartIssued = false;

	/** The sound's time when the start was issued. A stopped sound component keeps reporting the last time it
	 *  heard, so only a different time says the sound runs again. */
	int64 StartSnapshotTicks = -1;

	/** Whether the start seeked the sound player, and whether its old samples have been flushed since (the
	 *  rendered time went invalid). A seek does not land at once: until it does the player can still render
	 *  its old position, which is at or past the snapshot. */
	bool bStartSeeked = false;
	bool bStartFlushed = false;

	/** Started by a swap, already playing: running is any movement, and its wait starts at the first tick,
	 *  once the TMV is open, not at the swap. */
	bool bAdopted = false;
	bool bAdoptArmed = false;

	/** While running: the sound's time and when it last moved, and when the picture was last seeked. */
	int64 LastRenderedTicks = -1;
	double LastAdvanceAt = 0.0;
	double LastPictureSeekAt = 0.0;

	/** While paused: where the picture last was, and since when, to move the sound there once it settles. */
	int64 StillPictureTicks = -1;
	double StillSince = 0.0;
	int64 PositionedAtTicks = -1;
};
