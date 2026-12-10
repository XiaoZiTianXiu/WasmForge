// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/**
 * What a live-media client is doing right now.
 *
 * A struct rather than a sentence because the two readers want different things out of the same
 * facts: the console command wants prose, an automated check wants `bPlaying == true`. A check that
 * has to pattern-match a human string breaks the first time the string is reworded, and the rewording
 * looks harmless -- so the fields are the interface and the prose is derived from them, never the
 * other way round.
 */
struct FUnrealCanvasLiveMediaReport
{
	/** Viewer family: "video", "splat", "mesh". Not the node kind -- the pool never sees one, and a
	 *  pool keyed on node kinds would be the per-kind special-casing this codebase avoids. */
	FString Kind;

	/** Clean filename of whatever is open, empty when nothing is. */
	FString Source;

	/**
	 * Which node's result this is showing, when the viewer was told. Empty otherwise.
	 *
	 * Not a node *kind* -- an opaque id, so this stays clear of the per-kind gating this codebase
	 * avoids. It is here because the filename is not an identity: Unreal Canvas's layout puts one of a
	 * handful of names (`original.mp4`, `video.webm`) inside a per-version directory, so two tiles on
	 * one canvas are routinely both `original.mp4`, and a reader keyed on the name alone cannot say
	 * which of them it is looking at -- which is the one thing it needs to do.
	 */
	FString Node;

	/** The client's own state, lowercase: "ready", "opening", "failed", "missing", "noslot". Left to
	 *  the client because the pool cannot know what a splat viewport considers half-open. */
	FString State;

	/**
	 * Which handler inside the viewer family actually took the source, where the family has more than
	 * one possible answer. Empty when it has only one -- a video viewer has nothing to say here.
	 *
	 * This exists because for 3D it is the *only* place a distinction lives that nothing else can see.
	 * A rigged glTF and a static one are the same file extension, produced by the same node kinds, and
	 * they resolve to the same conversion kind (`mesh`); they differ solely by what the import made --
	 * a `USkeletalMesh` or a `UStaticMesh` -- and that is decided after the fact, by the scene-content
	 * registry. Without this field, "the right viewer mounted it" is unobservable from outside, and a
	 * skeletal result silently falling back to a static component looks identical to success.
	 */
	FString Content;

	/** The engine object the viewer mounted, when it mounted one. Empty otherwise -- and empty is the
	 *  assertion that separates "converted and showing" from "converted and showing nothing", which
	 *  `State == ready` alone cannot. */
	FString Asset;

	bool bPlaying = false;

	/**
	 * What the client asked for, as opposed to what it got.
	 *
	 * `bPlaying` alone cannot tell a viewer that is *meant* to be running from one that refused to
	 * stop, and those two need opposite fixes. A tile parks itself on frame one, so `bIntendedPlaying
	 * == false && bPlaying == true` is a decoder ignoring `Pause()` -- which is a real thing some
	 * containers do, and which reads on screen as "every video on this canvas autoplays" with nothing
	 * anywhere to say why. `Rate` is the number the player answers with when asked, kept beside it
	 * because "paused but the rate is 1" and "paused and the rate is 0 yet the position advances" are
	 * different bugs in different layers.
	 */
	bool bIntendedPlaying = false;

	float Rate = 0.f;

	/** 0..1 through the timeline. 0 both for "at the start" and for "has no timeline" -- the two are
	 *  told apart by Kind and State, not here. */
	float Progress = 0.f;

	/**
	 * Where the client last asked the timeline to be and has not got to yet; negative when it wants
	 * nothing. The same intent-beside-reality pair as `bIntendedPlaying`/`bPlaying`, for the same reason:
	 * `Progress` alone cannot separate a seek the pipeline is still working through from one it has
	 * silently dropped, and it cannot show a position that was asked for and then landed *somewhere else*
	 * -- which is what a looping player does with a target it decides is past the end.
	 */
	float IntendedProgress = -1.f;

	/** Filled in by the budget at report time, not by the client: it is the pool's view of the
	 *  client's rank, and it is the number that decided who got evicted. */
	int32 Priority = 0;
};

/**
 * A viewer that costs a real resource to keep running -- a media decoder, a splat viewport, a live
 * capture -- and can be told to stand down.
 *
 * The interface exists because the cap has to be enforced across viewer *kinds*, not within one of
 * them: a canvas with nine videos and three splats can afford neither all twelve nor a per-family
 * quota that lets each family reach its own limit independently. Anything expensive implements this
 * and competes in one pool.
 */
class IUnrealCanvasLiveMediaClient
{
public:
	virtual ~IUnrealCanvasLiveMediaClient() = default;

	/**
	 * Higher outranks lower when the pool is full.
	 *
	 * Read at request time *and* at eviction time, so a client whose importance changes -- hovered,
	 * selected, maximized -- does not have to tell the budget anything. It just answers differently.
	 */
	virtual int32 GetLiveMediaPriority() const = 0;

	/** Release the expensive resource. Called when a higher-priority peer takes the slot. */
	virtual void OnLiveMediaRevoked() = 0;

	/** What this client is doing, for `UnrealCanvas.LiveMedia.Status`, the state channel and the gates. */
	virtual FUnrealCanvasLiveMediaReport ReportLiveMedia() const = 0;

	/** The one-line human form of the report. Non-virtual so the prose and the fields cannot drift
	 *  apart: there is one set of facts and one formatter over it. */
	FString DescribeLiveMedia() const;
};

namespace UnrealCanvasLiveMedia
{
	/**
	 * The rank a viewer gets for being the thing the user actually opened -- a maximized view, a details
	 * panel, a compare pane. Far above anything a tile can reach by being hovered, so the two never
	 * compete, and shared so the number is not written twice: the factories grant it as a base priority
	 * and a fullscreen host uses the same value as its floor.
	 */
	constexpr int32 ForegroundPriority = 100;

	/**
	 * The rank a tile gets for belonging to the node the user has selected.
	 *
	 * Needed because the pool refuses ties, so with every tile answering the same number the winner of a
	 * contested slot is whoever asked first -- which on a canvas past the cap is the tile that has been
	 * waiting longest, i.e. the one the user has never looked at. Observed as a hard failure: maximizing
	 * a node stands every tile down, and on the way back the freed slot goes to a stranger while the node
	 * just closed sits at "3D preview paused (8 viewer limit)" indefinitely.
	 *
	 * Above the video preview's playing (20) and hover (10) bonuses so an explicit selection beats an
	 * incidental pointer, and far below `ForegroundPriority` so a tile can never compete with something
	 * the user actually opened. This is also what makes the native cap behave like the web UI's, whose
	 * live-media slots are selection-gated (`docs/arch/live-media.md`).
	 */
	constexpr int32 SelectedBonus = 30;
}

/**
 * The process-wide cap on simultaneously-running heavy viewers.
 *
 * This is the native answer to the web UI's `MAX_CONCURRENT_LIVE_MEDIA` (`docs/arch/live-media.md`),
 * and it is needed here for a sharper reason than in the browser: a canvas in the test corpus has
 * nine `.webm` results on screen at once, and nine simultaneous VP9 decoders is not a thumbnail
 * strip, it is a stall. Chromium solves this for the web UI by throttling offscreen media itself;
 * Slate will happily open all nine.
 *
 * Deliberately *not* first-come-first-served. A tile that happens to be built first has no claim
 * over the one the user is pointing at, so a slot is taken from the lowest-priority holder the
 * requester strictly outranks. Ties are refused rather than swapped, which is what stops two
 * equal-priority tiles trading a slot back and forth every frame.
 */
class UNREALCANVASVIEWERS_API FUnrealCanvasLiveMediaBudget
{
public:
	static FUnrealCanvasLiveMediaBudget& Get();

	/**
	 * Grants a slot, evicting the lowest-priority holder if the requester strictly outranks it.
	 *
	 * False means the pool is full of clients that outrank or match the caller; the caller must stay
	 * cheap and say so in its UI rather than opening anything. Idempotent: a client that already
	 * holds a slot gets true without disturbing the pool.
	 */
	bool Request(const TSharedRef<IUnrealCanvasLiveMediaClient>& Client);

	/** Gives a slot back. Safe to call for a client that holds nothing. */
	void Release(const IUnrealCanvasLiveMediaClient* Client);

	bool Holds(const IUnrealCanvasLiveMediaClient* Client) const;

	int32 GetGrantedCount() const;
	static int32 GetMaxConcurrent();

	/**
	 * Raise the bar for holding a slot at all, and stand down everyone already below it.
	 *
	 * For the case the cap cannot express: a maximized viewer covers the whole graph, so every decoder
	 * behind it is running for pixels nobody can see. The cap does not notice, because eight slots for
	 * four viewers is not full -- and on a canvas with nine videos that is eight wasted decoders while
	 * the user watches one. Eviction is the wrong tool too; it only fires when someone new wants in, and
	 * what changed here is not demand but *visibility*.
	 *
	 * A floor rather than a boolean "exclusive" flag because the vocabulary already exists: tiles sit at
	 * 0-30 and anything the user opened deliberately gets `ForegroundPriority`, so the host sets the
	 * floor to that and the ranking does the rest -- including for whatever viewer kinds arrive later,
	 * which is the point.
	 *
	 * Nest-safe by counting: the caller pushes and pops, so two overlapping hosts cannot leave the pool
	 * permanently raised because the inner one happened to close last.
	 */
	void PushPriorityFloor(int32 Floor);
	void PopPriorityFloor(int32 Floor);

	/** The floor in force, for the status command and the state channel. A tile reporting `noslot` while
	 *  the pool is half empty is otherwise unexplainable from outside. */
	int32 GetPriorityFloor() const;

	/** One report per holder, in grant order. What the state channel publishes and what a gate reads. */
	TArray<FUnrealCanvasLiveMediaReport> ReportHolders() const;

	/** One line per holder. What `UnrealCanvas.LiveMedia.Status` prints. */
	TArray<FString> DescribeHolders() const;

private:
	/** Drops holders whose widget has been destroyed. Called before every decision. */
	void Compact();

	/**
	 * Weak on purpose. A viewer is owned by the widget tree and can be destroyed at any time -- by a
	 * node scrolling out of view, a canvas closing, a panel rebuilding -- and none of those paths
	 * would think to tell a budget. Holding strong references here would keep decoders alive for
	 * widgets that no longer exist, which is the exact leak the cap is meant to prevent.
	 */
	TArray<TWeakPtr<IUnrealCanvasLiveMediaClient>> Holders;

	/** Every floor currently pushed, so popping one restores the next-highest rather than clearing. */
	TArray<int32> PriorityFloors;
};
