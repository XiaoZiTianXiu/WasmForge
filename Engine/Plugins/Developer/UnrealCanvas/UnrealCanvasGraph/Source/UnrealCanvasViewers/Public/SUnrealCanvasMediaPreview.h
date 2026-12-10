// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
// Included rather than forward-declared: the TStrongObjectPtr members below need complete types at
// their point of declaration, and MediaAssets is already a PUBLIC dependency of this module for
// exactly that reason. It built for a while on a forward declaration only because the unity blob
// happened to put SUnrealCanvasMediaPreview.cpp -- which includes these -- ahead of the factory that
// includes this header; editing either file dissolves that accident and the header stops compiling.
#include "MediaPlayer.h"
#include "MediaTexture.h"
#include "UnrealCanvasLiveMediaBudget.h"
#include "UnrealCanvasPreviewWidgetRegistry.h"
#include "UnrealCanvasResultPresentation.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SCompoundWidget.h"

class STextBlock;
class FUnrealCanvasFrameMeter;
class FUnrealCanvasMediaSound;
class FUnrealCanvasSoundCompanion;

/** What the widget is doing, which is also what it says when it has nothing to show. */
enum class EUnrealCanvasMediaPreviewState : uint8
{
	/** Holds no slot and has opened nothing. */
	Idle,
	/** Slot held, file handed to the player, nothing has come back yet. */
	Opening,
	/** There is something to show -- a frame parked or playing, or a clip whose length is known and
	 *  whose transport can be driven. Which of the two is `HasPicture`, not a different state: every
	 *  behaviour below this point is identical, and splitting the state would fork all of them. */
	Ready,
	/** The player refused the file, or opened it and produced nothing. */
	Failed,
	/** Nothing at that path. Kept apart from `Failed` because the two need different answers from
	 *  whoever sees the tile: a decode failure is a codec question, a missing file is a storage or
	 *  path-resolution question, and "cannot decode video" sends people to look at the wrong one. */
	Missing,
	/** The live-media pool is full of viewers that outrank this one. */
	NoSlot,
};

/**
 * Plays a timed media result from disk -- video, or audio.
 *
 * One widget for every place a clip appears -- node tile, details panel, face tile, maximized view
 * -- differing only in the size it is given and the priority it claims. Same "components are
 * composable" rule the image preview follows, and the same reason: a viewer that only works in one
 * slot has to be rewritten for the second one.
 *
 * **Audio is this widget with the picture missing, not a second widget.** Everything that is hard
 * here is about driving a `UMediaPlayer` against what the user asked for -- competing for a decoder
 * slot, reconciling a seek the pipeline may refuse, remembering the playhead across a rebuild -- and
 * none of it has an opinion about whether frames come out the other end. A separate audio viewer
 * would have to paraphrase all of it, and would get the seek reconcile subtly wrong, because that
 * code is the residue of a bug hunt rather than something anyone would write twice the same way.
 * So the difference is a *presentation*: with pixels, the frame fills the widget and a thin band
 * along the bottom scrubs; without, an `SUnrealCanvasTransportBar` is the whole of it.
 *
 * Which one is in force is a capability read off the opened media -- no video track means no picture,
 * ever -- rather than the file's extension. The extension only decides what the widget *expects*,
 * which is what it needs before anything is open: how to label a failure, and what to tag itself. An
 * audio-only `.mp4` is a real thing some providers return, and it lands on the transport correctly
 * without anyone maintaining a list of which containers are lying.
 *
 * Two behaviours are worth knowing about before reading the code:
 *
 * A video tile shows a **paused first frame**, not a still image. There is no cheap way to get a
 * poster frame out of a video in this engine -- no thumbnail extractor, and copying a decoded frame
 * into a persistent texture is a render-thread round trip -- so the poster is a real player parked on
 * frame one. That costs a decoder per visible clip, which is why every instance competes for a slot
 * from `FUnrealCanvasLiveMediaBudget` and says so in place when it loses.
 *
 * Playback is **click-to-play**, matching the web UI: clicking the body toggles play,
 * clicking or dragging the bottom band scrubs. Autoplay is left to the caller, because the only
 * place it is wanted is a maximized view the user explicitly opened. Audio keeps the same rule with
 * an explicit button, which is what the web's `<audio controls>` gives it.
 */
class UNREALCANVASVIEWERS_API SUnrealCanvasMediaPreview
	: public SCompoundWidget
	, public IUnrealCanvasLiveMediaClient
	, public IUnrealCanvasPlayablePreview
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasMediaPreview)
		: _MaxDim(0)
		, _BasePriority(0)
		, _Autoplay(false)
		, _Looping(true)
		, _ShowScrubBar(true)
		, _ShowTransport(false)
	{}
		/** Absolute path of the media result. */
		SLATE_ARGUMENT(FString, FilePath)

		/** Node whose result this is, for the live-media report. Optional; identity only, never used
		 *  to decide behaviour. */
		SLATE_ARGUMENT(FString, NodeId)

		/** Longest edge this will be drawn at; 0 means "as large as it gets". Advisory only -- unlike
		 *  images there is no pre-baked smaller video to switch to, so this only feeds the priority
		 *  and the decision to show controls. */
		SLATE_ARGUMENT(int32, MaxDim)

		/** Standing rank in the live-media pool. A node tile leaves it at 0; a details panel or a
		 *  maximized view passes something higher so it cannot be evicted by a hovered tile. */
		SLATE_ARGUMENT(int32, BasePriority)

		/**
		 * Added to the rank, re-read every time the pool decides -- what a host binds to "the user is
		 * looking at this node". Stacks with the playing and hover bonuses this widget earns itself.
		 *
		 * Separate from BasePriority because they change on different clocks: the base is a property of
		 * the hole this viewer was built into and never moves, while this answers differently from one
		 * frame to the next without the widget being rebuilt.
		 */
		SLATE_ATTRIBUTE(int32, PriorityBonus)

		/** Start playing as soon as a frame is available, instead of parking on frame one. */
		SLATE_ARGUMENT(bool, Autoplay)

		SLATE_ARGUMENT(bool, Looping)

		/**
		 * Whether the scrub band is drawn and accepts clicks. Off for tiles too small to aim at.
		 *
		 * Video only. A pictureless clip has nothing *but* its transport, so turning it off would leave
		 * a tile with no way to be played at all -- which is not a smaller version of the viewer, it is
		 * the absence of one. The transport bar drops its time readout instead when the room is tight.
		 */
		SLATE_ARGUMENT(bool, ShowScrubBar)

		/**
		 * A video's full transport under the picture -- play, frame steps, the track, a frame readout and
		 * the TMV badge -- in place of the thin scrub band, and `,` / `.` to step once this has focus. For a
		 * surface with room for it (maximized); a node tile keeps the band.
		 */
		SLATE_ARGUMENT(bool, ShowTransport)

		/**
		 * What counts as "the same video" across rebuilds, or empty to always start at the beginning.
		 *
		 * A viewer does not outlive the thing that hosts it: switching render pass rebuilds the node body,
		 * so the widget the user was watching is destroyed and another is constructed against a different
		 * file. Without this the new one starts at frame one, which makes the pass picker useless for the
		 * one job it exists for -- looking at the *same moment* under Beauty, Depth and Normal.
		 *
		 * Deliberately an opaque caller-chosen string rather than derived from `FilePath`: the passes of
		 * one render are different files and must share a mark, while the same file shown for two
		 * different nodes should not.
		 */
		SLATE_ARGUMENT(FString, ResumeKey)

		/**
		 * Builds the still to draw in this viewer's place while the pool has refused it. Called only if
		 * that ever happens, and only until it gives a settled answer; unset, or answering with no
		 * widget, leaves the caption to stand alone. See UnrealCanvasResultPresentation::MakeSlotStandInFactory
		 * for why it is a closure and FUnrealCanvasStandIn for why the answer can be "not yet".
		 */
		SLATE_ARGUMENT(FUnrealCanvasStandInFactory, StandInFactory)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Out of line because it does real work -- it hands the slot back and closes the player. */
	/** Out of line, like the destructor: `Sound` is a type this header only declares. */
	SUnrealCanvasMediaPreview();
	virtual ~SUnrealCanvasMediaPreview() override;

	//~ SWidget
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override;
	virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const override;
	virtual bool SupportsKeyboardFocus() const override { return bShowTransport; }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& KeyEvent) override;

	//~ IUnrealCanvasLiveMediaClient
	virtual int32 GetLiveMediaPriority() const override;
	virtual void OnLiveMediaRevoked() override;
	virtual FUnrealCanvasLiveMediaReport ReportLiveMedia() const override;

	//~ IUnrealCanvasPlayablePreview
	virtual FUnrealCanvasPlaybackTransport GetTransport() const override;
	virtual bool AdoptTransport(const FUnrealCanvasPlaybackTransport& Transport) override;

	/** State, for tests: "the clip painted" is only a meaningful assertion if a test can tell it
	 *  apart from "it has not opened yet" and from "the budget said no". */
	EUnrealCanvasMediaPreviewState GetState() const { return State; }

	/**
	 * Whether the opened media turned out to have a picture.
	 *
	 * Not a failure and not a fallback -- it is which of this widget's two presentations is on screen.
	 * Exposed because it is the only way a test can tell an audio result being shown correctly from a
	 * video result whose decoder produced nothing, and those look identical from a tag sweep.
	 *
	 * Meaningless before `Ready`: until the media reports its tracks, nobody knows.
	 */
	bool HasPicture() const { return bHasPicture; }

	bool IsPlaying() const;

	/** 0..1, or 0 when the duration is not yet known. */
	float GetProgress() const;

	/**
	 * The media players to try for a file, in order; NAME_None (UE's own choice) is always last, and a player
	 * this build does not have is left out. Matroska and WebM say nothing about the codecs inside, and no one
	 * player decodes all of them. Same list as SUnrealCanvasHolePunchMedia.
	 */
	static TArray<FName> PlayerCandidatesFor(const FString& File);

	/**
	 * Whether a compare's follower should seek to its leader. Paused: when the leader's position is more
	 * than half a frame from what the follower last asked for -- intent against intent, so a decoder that
	 * lands a frame late is not asked again every tick. Playing: when the two clocks drift more than three
	 * frames (and at least a quarter second) apart, and a resync is allowed (at most once a second).
	 */
	static bool NeedsFollowSeek(bool bLeaderPlaying, int64 LeaderTicks, const TOptional<int64>& LastAskedTicks,
		int64 OwnTicks, int64 FrameTicks, bool bResyncAllowed);

private:
	/** Opens the file, if a slot can be had. Idempotent. */
	void EnsureOpen();

	/** Closes the player and drops the slot. Keeps `FilePath` so a later request can reopen. */
	void Teardown(EUnrealCanvasMediaPreviewState NewState);

	/** Opens `PlayFile` with the next player in `PlayerCandidates`. False once they are all spent. */
	bool OpenWithNextPlayer();

	/** Moves to the source's finished TMV, keeping the time and the play state. Heard with sound, the source player
	 *  and its sound go to the companion, which plays on, and the TMV opens in a new player. Otherwise the same
	 *  player reopens on the TMV. */
	void SwapToTmv();

	/** The TMV would not play: drops it from the cache and reopens the source. False if nothing opens it. */
	bool FallBackToSource();

	/** Times a user seek from request to landed frame. A slow verdict queues a TMV. */
	void StartSeekProbe(double TargetSeconds);
	void TickSeekProbe();
	void RecordSeekSample(double Seconds);
	double MedianSeekSeconds() const;

	/** Where the playhead is, as the user sees it: what a swap will restore, a wanted position, or the
	 *  player's own. */
	int64 CurrentTicks() const;

	/** On the way out: leaves the frame on screen, player and texture, for a viewer built in this one's
	 *  place (a pass or version switch rebuilds the host). False when there is nothing worth carrying. */
	bool ParkPicture();

	/** Takes a picture parked under `ResumeKey` and draws it until this viewer's own file shows the
	 *  remembered moment. */
	void AdoptParkedPicture();

	/** Stops drawing the carried picture and closes its player. */
	void ReleaseHeld();

	void TogglePlay();

	/** Seeks to `Fraction` of the duration. */
	void ScrubTo(float Fraction);

	/** Pauses and moves `Delta` frames, landing in the middle of the frame (UnrealCanvasFrameTime). */
	void StepFrame(int32 Delta);

	/** The frame rate the transport counts in, 0 when the track will not say. */
	float GetFrameRate() const;

	/** The video transport row: shown for a surface's picture, collapsed otherwise. */
	EVisibility GetVideoTransportVisibility() const;

	/** The TMV badge in the transport: what the badge says, and whether it is a button. */
	FText GetTmvText() const;
	FText GetTmvTooltip() const;
	bool IsTmvButton() const;
	FReply OnMakeTmv();

	/**
	 * Asks the player for an absolute position and keeps asking until it arrives.
	 *
	 * Shared by the scrub band and by resume-after-rebuild, because they want the identical thing and
	 * the parts that are easy to get wrong -- clamping off the end boundary (see the comment inside),
	 * `Scrub` rather than `Seek`, arming the reconcile -- are exactly the parts a second copy would
	 * paraphrase slightly differently.
	 *
	 * Returns false, and asks for nothing, while the player cannot state the clip's duration.
	 */
	bool RequestTimeTicks(int64 TargetTicks);

	/** Publishes where this video is and whether it was asked to run, for whatever viewer shows the same
	 *  `ResumeKey` next. No-op without a key, or before there is anything worth recording. */
	void RecordPlayback() const;

	/** One video frame in ticks, or a millisecond when the track will not say. Both the margin that
	 *  keeps a scrub off the end boundary and the tolerance for "close enough to be there". */
	int64 FrameTicks() const;

	/** True when `LocalPosition` is inside the bottom band that scrubs rather than plays. */
	bool IsInScrubBand(const FGeometry& MyGeometry, const FVector2D& ScreenPosition) const;

	/**
	 * Builds the stand-in still, the first time this viewer is refused a slot.
	 *
	 * Deferred to the refusal rather than done at construction because the resolve parses the version
	 * entry and spills a jpeg the first time it is asked, and most viewers are never refused -- a
	 * canvas that fits under the cap should not pay for a fallback it will not draw.
	 *
	 * Idempotent, and called from the same once-a-second retry that asks the pool again, so a still
	 * that has to be fetched from the server first is picked up without a second clock.
	 */
	void EnsureStandIn();

	/** The clip's length, for the transport bar's readout. Zero until the player will say. */
	FTimespan GetDuration() const;

	FText GetStatusText() const;
	EVisibility GetImageVisibility() const;
	EVisibility GetStatusVisibility() const;
	EVisibility GetStandInVisibility() const;
	EVisibility GetScrubVisibility() const;

	/** The transport row, which is on exactly when there is no picture to click on instead. */
	EVisibility GetTransportVisibility() const;

	TOptional<float> GetScrubPercent() const;

	/** The same fraction, as a plain value -- what `SUnrealCanvasTransportBar` binds to. */
	float GetScrubFraction() const;

	FString FilePath;
	FString NodeId;
	FString ResumeKey;
	int32 MaxDim = 0;
	int32 BasePriority = 0;
	TAttribute<int32> PriorityBonus;
	bool bAutoplay = false;
	bool bLooping = true;
	bool bShowScrubBar = true;
	bool bShowTransport = false;

	FUnrealCanvasStandInFactory StandInFactory;

	/** Holds the stand-in still once built. Empty until the first refusal, and empty forever after it
	 *  if the result recorded no poster frame. */
	TSharedPtr<class SBox> StandInHost;

	/** Whether `StandInFactory` has given a settled answer. Separate from "is there a widget", so a
	 *  result with no recorded still is asked for once rather than on every retry -- and the retry is
	 *  once a second, for as long as the tile is on screen. Stays false while the factory reports
	 *  pending, which is how a poster frame being converted server-side gets a second chance. */
	bool bStandInResolved = false;

	/** Whether that run produced something. What suppresses the caption. */
	bool bHasStandIn = false;

	EUnrealCanvasMediaPreviewState State = EUnrealCanvasMediaPreviewState::Idle;

	/**
	 * What the file's family says this widget is about to be shown -- decided in `Construct`, before
	 * anything is open.
	 *
	 * Only two things need an answer that early, and neither is behaviour: which tag this widget carries
	 * (a gate has to be able to find the audio tiles on a canvas without waiting for decoders), and how
	 * to word a failure (a `.m4a` that will not open should say so about audio, since "cannot decode
	 * video" sends the reader to look at the wrong half of the system).
	 *
	 * Everything the user can actually do is gated on `bHasPicture` instead, which is read off the
	 * opened media. The two disagree for an audio-only `.mp4` -- a real provider output -- and when they
	 * do, the media is right.
	 */
	bool bExpectsPicture = true;

	/**
	 * Whether the opened media has a picture. Latched true the first tick the player reports a video
	 * track.
	 *
	 * A track, and specifically not a non-empty media texture: the texture gets a placeholder surface
	 * when the decoder opens, so it measures non-empty for an audio file and cannot tell the two apart.
	 * That is not a hypothetical -- it is what this flag was first written against, and every audio
	 * result came out as a video drawing a black rectangle.
	 *
	 * Latched rather than re-derived because a track list is allowed to go momentarily empty -- on a
	 * track switch, a device reset -- and a video that flipped to the transport presentation for one
	 * frame and back would be a visible glitch with no cause anyone could find.
	 */
	bool bHasPicture = false;

	/**
	 * Whether this viewer has been *asked* to play — by autoplay, or by a click.
	 *
	 * Intent, not state: `Tick` reconciles the player to it every frame rather than trying to land a
	 * single pause after the open (see the comment there — every one-shot form of this lost a race to
	 * `PlayOnOpen`, container-dependently, and looked like a codec bug). It is also what makes the
	 * live-media report able to say "asked to stop, still playing", which is otherwise indistinguishable
	 * from a tile that was told to run.
	 */
	bool bWantsPlaying = false;

	/** True while the pointer is down in the scrub band. */
	bool bScrubbing = false;

	/**
	 * Whether this viewer's position is worth publishing under `ResumeKey`.
	 *
	 * Several viewers can be showing the same node's video at once -- a node tile keeps ticking behind
	 * the maximized view that covers it -- and they share a key on purpose, so that maximizing a tile
	 * lands on the frame the tile was parked on. Left ungated they would both write every tick, and the
	 * one that never moved would keep stamping frame zero over the one the user is actually watching:
	 * the next rebuild would then resume at zero about half the time, which is the bug this whole
	 * mechanism exists to fix, reintroduced by the fix.
	 *
	 * So only a viewer that was autoplayed (i.e. opened deliberately -- details panel, maximize) or has
	 * since been clicked or scrubbed gets to speak. A tile nobody has touched has no opinion to publish,
	 * which is also the honest reading of it.
	 */
	bool bDriven = false;

	/**
	 * A position restored from the store, waiting for the player to admit how long the clip is.
	 *
	 * Clamping off the end boundary needs the duration, and the duration is not knowable at `EnsureOpen`
	 * -- the file has only just been handed over. So the request is held here and issued at the moment
	 * the first frame arrives, which is also the first moment a seek could be serviced at all.
	 */
	int64 PendingResumeTicks = 0;

	/**
	 * Where the user asked the playhead to be — intent, reconciled in `Tick`, for the same reason
	 * `bWantsPlaying` is (see the comment there).
	 *
	 * A seek is a one-shot request into a pipeline that is allowed to refuse it. `UMediaPlayer::Scrub`
	 * covers the common refusal (a seek already in flight is remembered as the next one instead of
	 * dropped), but only until `IsSeeking()` clears — and near the end of a clip, where samples are
	 * scarce and the facade clears its seek target only when one arrives, that can take longer than
	 * anyone will wait. Observed on the gate: after a drag to the end of the clip, one later scrub in
	 * five was still unserviced eight seconds on, and the next one worked. Intermittent, which is worse
	 * than broken — it reads as "the scrub bar sometimes ignores me", which is the report this whole
	 * fix came from.
	 *
	 * So the position is asked for until it is reached, and the request expires rather than fighting
	 * playback forever. Unset means the widget has no opinion: nothing has been scrubbed, or the last
	 * scrub arrived.
	 */
	TOptional<int64> WantedTimeTicks;

	/** When to stop re-asking. A scrub the player never honours must not turn into a permanent argument
	 *  with it — one that outlived a `Play()` would drag the playhead back on every tick. */
	double WantedTimeDeadline = 0.0;

	/** When the next re-ask is allowed. Rate-limited rather than per-tick for the reason in
	 *  `ScrubRetrySeconds`: the escalation flushes the pipeline, so asking too often is its own wedge. */
	double WantedTimeNextRetry = 0.0;

	/** The playhead as of the last tick, so a *frozen* one can be told from a moving one. Movement is the
	 *  proof that the pipeline is still working on the request, and it pushes the re-ask back. */
	int64 WantedTimeLastSeenTicks = 0;

	/** When to give up on a file that has neither produced a frame nor reported an error. */
	double OpenDeadline = 0.0;

	/** Since when the open player has stated a duration but no video track, or negative. See Tick. */
	double NoVideoTrackSince = -1.0;

	/** What the player has open: `FilePath`, or its finished TMV. `FilePath` stays the source, which is
	 *  what a broken TMV falls back to and what a transcode reads. */
	FString PlayFile;
	bool bPlayingTmv = false;

	/** The TMV would not play this session, so it is not swapped to again until it is rebuilt. */
	bool bTmvBroken = false;

	/** Reopening on another file (the TMV, or the source after a failed TMV) with the picture kept up and
	 *  `SwapRestoreTicks` / `bSwapRestorePlaying` to apply once it is open. */
	bool bSwapping = false;
	int64 SwapRestoreTicks = -1;
	bool bSwapRestorePlaying = false;

	/** The clip's length, kept across a swap: the reopening player reports zero until it is open. */
	int64 KnownDurationTicks = 0;

	TArray<FName> PlayerCandidates;
	int32 NextCandidate = 0;

	/** The player that opened the source. A transcode reads the source with it. */
	FName SourcePlayerName;

	/** The seek being timed, if any, and the samples so far. See StartSeekProbe. */
	double SeekProbeStart = 0.0;
	double SeekProbeTargetSeconds = 0.0;
	TArray<double> SeekSamples;

	/** Whether this clip's seeking has been judged (slow: a TMV was asked for; fast: none is needed). */
	bool bSeekVerdict = false;

	/** The picture carried from the viewer this one replaced, drawn until this one's file shows the same
	 *  moment. Its player is paused and only kept so the texture stays valid. */
	TStrongObjectPtr<UMediaPlayer> HeldPlayer;
	TStrongObjectPtr<UMediaTexture> HeldTexture;
	double HeldSince = 0.0;

	/** Ticks since this viewer's own file showed the remembered moment, while a picture is held. */
	int32 HeldTicksSinceLanded = -1;

	/** Looked for a parked picture already: a viewer adopts once, on its first ticks. */
	bool bLookedForParked = false;

	/** As a compare's follower: the leader position last asked for while paused, and when a playing
	 *  resync is next allowed. See NeedsFollowSeek. */
	TOptional<int64> LastFollowTicks;
	double NextFollowResync = 0.0;

	/** Where the clip was parked: the position a pause stopped at, or a seek or step asked for. What a
	 *  paused viewer reports as its playhead, because a paused decoder's clock can flip between two
	 *  frames and a compare's follower would chase it. */
	TOptional<int64> ParkedTicks;

	/** When a compare last handed this viewer its leader's transport. A follower shows no transport of its
	 *  own: the leader's drives both, and two rows over one wiper overlap. */
	double LastAdoptedAt = -1.0;

	/** The picture (scaled to fit, so its geometry is the video's own rectangle) and the video transport
	 *  row, so a click can tell the video from the letterbox and the controls. */
	TSharedPtr<SWidget> PictureImage;
	TSharedPtr<SWidget> VideoTransport;

	/** Next time it is worth asking the budget again after a refusal. */
	double NextSlotRetryTime = 0.0;

	/** Rooted: `FSlateBrush::SetResourceObject` keeps a bare pointer, so the texture has to be kept
	 *  alive by someone, and the widget outliving its own brush resource is not a survivable shape. */
	TStrongObjectPtr<UMediaPlayer> Player;
	TStrongObjectPtr<UMediaTexture> Texture;

	/** The player's sound. See FUnrealCanvasMediaSound. */
	TUniquePtr<FUnrealCanvasMediaSound> Sound;

	/** The source's sound while the picture comes from its TMV, which has none. See FUnrealCanvasSoundCompanion. */
	TUniquePtr<FUnrealCanvasSoundCompanion> Companion;

	/** How smoothly the picture plays, for the transport's fps readout and the hitch log. */
	TUniquePtr<FUnrealCanvasFrameMeter> FrameMeter;

	/** Whether the source has a sound track, once known. Latched from the source's own player, or found out
	 *  by the companion when the viewer opened straight on a TMV. */
	TOptional<bool> SourceHasSound;

	/** The companion's player failed on this file: the next play opens another. */
	bool bRetrySoundOnPlay = false;

	/** Whether this viewer's sound is heard: an editor with sound, not muted, and not a compare's follower. */
	bool IsAudible() const;

	/** Whether this viewer is a compare's follower, taking its transport from the leader. */
	bool IsFollowingLeader() const;

	/** Whether the companion decides when the picture plays. */
	bool SoundLeads() const;

	/** Asked to play, but the picture waits on its frame for the sound to start: not moving yet, so a
	 *  follower waits with it. */
	bool IsHeldForSound() const;

	/**
	 * One playing viewer per clip. The one that starts playing a node's clip pauses every other viewer of it
	 * (same ResumeKey): a tile keeps its player when the node is maximized over it, and it cannot tick, so
	 * without this it played on unseen, and now audibly. A compare's follower is left alone.
	 */
	void TakeOverPlayback();

	/** Paused by another viewer of the same clip, which now speaks for it. */
	void YieldPlayback();

	/** Paused by another viewer and not shown since: on its first tick back it moves to where that one
	 *  left the clip (a tile, after its maximized view closes). */
	bool bYielded = false;
	uint64 LastTickFrame = 0;

	/** For the onset log (UnrealCanvas.Media.SoundEnvelope). */
	bool bSoundOnset = false;

	FSlateBrush Brush;
};
