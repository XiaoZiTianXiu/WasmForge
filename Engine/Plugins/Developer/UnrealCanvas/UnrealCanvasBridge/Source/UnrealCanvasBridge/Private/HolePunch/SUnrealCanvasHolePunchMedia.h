// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
// Hole-punch native viewer, 2D media tier: a UMediaPlayer drawn into the rect
// the web canvas tracks, for the view kinds listed in FUnrealCanvasPunchMediaKinds.
//
// CEF ships without the proprietary codecs, so the web build can only play a
// video once it has been transcoded to a WebM proxy -- seconds of dead node,
// proportional to clip length. The engine has the decoders, so the punch opens
// the file the web was given a marker for and plays it directly.
//
// This tier is the picture only. The transport (scrubber, frame stepping,
// time readout, shortcuts) is the web's own video player, which drives this
// through UUnrealCanvasHolePunchBinding::MediaControl, so both hosts share one UI.
//
// The player handling mirrors the native port's SUnrealCanvasMediaPreview. It is not
// shared because that widget lives in UnrealCanvasViewers, which is part of the Slate
// port and not submitted; linking it would tie this to that port's schedule.
// If the two land in the same stream, collapse them.

#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "Containers/Ticker.h"
#include "Rendering/SlateRenderTransform.h"
#include "HolePunch/UnrealCanvasPunchFrameCapture.h"
#include "HolePunch/UnrealCanvasPunchFrameMeter.h"
#include "HolePunch/UnrealCanvasPunchSyncGroup.h"
#include "HolePunch/UnrealCanvasPunchTileVisibilityProvider.h"
#include "Engine/Texture2D.h"
#include "HolePunch/SUnrealCanvasPunchPlanPicture.h"
#include "MediaPlayer.h"
#include "MediaTexture.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtr.h"
#include "Widgets/SCompoundWidget.h"

class FUnrealCanvasPunchSound;
class FUnrealCanvasPunchSoundCompanion;
struct FImage;

class UUnrealCanvasHolePunchBinding;
struct FUnrealCanvasHolePunchRect;
struct FUnrealCanvasPunchLiveFeed;

class SUnrealCanvasHolePunchMedia : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasHolePunchMedia)
		: _Slot(0)
	{}
		/** Rect source, and the content-ready / content-failed channel the
		 *  panel's visibility gate reads. */
		SLATE_ARGUMENT(TWeakObjectPtr<UUnrealCanvasHolePunchBinding>, Binding)
		/** 0 plays the rect's File. 1 plays File2, the right side of a wipe: it
		 *  follows slot 0's play state and frame, and does not report ready or
		 *  failed to the panel, which gates on slot 0. 2 and up play the extra
		 *  surface given that slot (FUnrealCanvasHolePunchRect::SurfaceSlot), wherever
		 *  it is in the list, with its own transport, and report its readiness
		 *  through the binding's slot content state. A surface that names a sync
		 *  group (slot 0 or 2 and up) follows the group's clock instead of its own
		 *  transport (FollowGroup). */
		SLATE_ARGUMENT(int32, Slot)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	/** Out of line, like the destructor: `Sound` and `Companion` are types this header only declares. */
	SUnrealCanvasHolePunchMedia();
	virtual ~SUnrealCanvasHolePunchMedia() override;

	/** Playback state of a live media tier for UnrealCanvas.HolePunch.Status.
	 *  "no media tier" when none is constructed. */
	static FString DescribeLiveState(int32 InSlot = 0);

	/** A live media tier, so UnrealCanvas.HolePunch.Click can aim at its real
	 *  geometry instead of re-deriving the rect in the wrong coordinate space.
	 *  The tier itself takes no input (the panel keeps it hit-test invisible);
	 *  the click reaches the page under it. */
	static TSharedPtr<SUnrealCanvasHolePunchMedia> GetLive(int32 InSlot = 0);

private:
	/**
	 * Opens, closes and parks the player against the binding's latest rect.
	 *
	 * Driven by FTSTicker rather than SWidget::Tick because Tick only runs while
	 * the widget paints, and the panel only uncollapses this widget once it has
	 * reported content-ready -- which would never happen.
	 */
	bool Reconcile(float DeltaSeconds);

	/** bInLive: InFile names a live picture (FUnrealCanvasPunchMediaKinds::LiveViewKind), opened by OpenLive. */
	void OpenFor(const FString& InFile, const FString& InSignature, bool bInLive);

	/** Opens the live picture another process shares under InUniqueName: a SharedMemoryMedia source in freerun,
	 *  always playing, in the player every surface showing that name shares (FUnrealCanvasPunchLiveFeed). None of a
	 *  clip's transport, TMV or sound applies. */
	void OpenLive(const FString& InUniqueName);

	/** Opens PlayFile with the next untried candidate player. False when none is
	 *  left or every remaining one declines. */
	bool OpenWithNextPlayer();

	/** Fills PlayerCandidates for File, by what its container can hold. */
	void BuildCandidates(const FString& File);

	/** The players to try for File, in order. See BuildCandidates. */
	static TArray<FName> CandidatePlayersFor(const FString& File);

	/**
	 * Moves to the TMV once FUnrealCanvasPunchTmvCache has one for OpenFile, then puts
	 * the time and play state back. The texture keeps the last frame meanwhile,
	 * so the swap does not blank the picture. Heard with sound, the source player
	 * and its sound go to the companion, which plays on, and the TMV opens in a
	 * new player. Otherwise the same player reopens on the TMV.
	 */
	void SwapToTmv();

	/** Queues a TMV of OpenFile whatever the measured seeks say. */
	void RequestTmv();

	/** The TMV would not open: back to the source, and no further swaps for it. */
	void FallBackToSource();

	/** Closes the player and drops the texture. Safe to call when nothing is open.
	 *  `bKeepHeldPicture`: a carried switch, which keeps the held picture up. */
	void Close(bool bKeepHeldPicture = false);

	/** Drops the held picture of a carried switch, if any. */
	void ReleaseHeld();

	/** Closes Player, unless a live feed shares it, which closes it once no surface holds it. Then lets go of
	 *  the feed. */
	void ClosePlayer();

	/** The same for HeldPlayer and HeldLiveFeed. */
	void CloseHeldPlayer();

	/**
	 * A rebuilt panel (F11 fullscreen, ShowBrowser) constructs new tiers while
	 * the old ones still run. The old tier hands its picture and position to
	 * its successor as a carried switch, then closes, so the clip neither
	 * restarts nor plays twice.
	 */
	void HandOverTo(SUnrealCanvasHolePunchMedia& Next);

	/**
	 * Drives a carried switch: once the incoming file has a frame, seek it to the
	 * carried time, and once that lands, move the brush off the held picture.
	 */
	void TickCarry(const FVector2D& SurfaceSize);

	/** The panel drops the maximized arm on this, so its grey curtain does not
	 *  hide the page's player. The failure stands while the clip reopens, until a
	 *  frame shows (UUnrealCanvasHolePunchBinding::SetContentFailedSignature). */
	void Fail(const TCHAR* Reason);

	/** Fail's report alone, with the player left open: a live picture's, which recovers on its first frame. The
	 *  surface goes to the page meanwhile, the primary's and an extra one's alike. */
	void ReportFailed(const TCHAR* Reason);

	void SetPlaying(bool bPlay);

	/** Where the picture is, or will be once a pending swap or seek lands. */
	double CurrentSeconds() const;

	/** Paused without a seek: the middle of the frame on screen, else the
	 *  player's clock. */
	double PausedClockSeconds() const;

	/** Slot 1: match slot 0's play state, park on its frame, and pull back in
	 *  when playback drifts, as the web wiper does with its second video. */
	void FollowLeader();

	/**
	 * A grouped surface: show the group clock's time plus this clip's offset,
	 * clamped to the clip, or to the part of it its window plays. Plays while the
	 * clock runs and that time is inside it, holds the first frame before it and
	 * the last past it, parks on the frame while the clock is held, and pulls back
	 * in when playback drifts, as FollowLeader does. Reports to the group what its
	 * barrier waits on.
	 */
	void FollowGroup(UUnrealCanvasHolePunchBinding& B);

	/** A grouped surface that cannot follow yet (opening, swapping, carrying,
	 *  failed) tells its group it is not ready. */
	void ReportGroupIdle(UUnrealCanvasHolePunchBinding& B) const;

	/** ReportGroupIdle for a tier the group's clock does not move this tick. A
	 *  picture it holds meanwhile shows inside its window only, at its opacity. */
	void WaitForGroup(UUnrealCanvasHolePunchBinding& B);

	/** What every report to the group carries: this tier, the clip's length,
	 *  offset and window, and now. */
	FUnrealCanvasPunchSyncGroup::FReport MakeGroupReport() const;

	/** A grouped surface at group time `GroupTime`: whether that is inside its
	 *  window, and its opacity and volume there. */
	void UpdateTimelineState(double GroupTime);

	/** The volume this tier's sound plays at when heard: a grouped clip's keyed
	 *  volume, else full. */
	float SoundVolume() const;

	/** Whether this surface plays in a sync group. */
	bool IsGrouped() const { return !Group.IsEmpty(); }

	/** The player loops on its own unless grouped: a group wraps its clips itself. */
	void ApplyLooping();

	/** Leaves the current group, if any, for `NewGroup` (empty for none): the
	 *  group forgets this clip, and the clip plays at 1x and loops as it should. */
	void ChangeGroup(UUnrealCanvasHolePunchBinding& B, const FString& NewGroup);

	/** Back to 1x from TrimDrift's rate, on the player too if it is playing. */
	void ResetTrimRate();

	/**
	 * A playing clip that has drifted more than three frames from `Target` is
	 * pulled back, at most once a second, so a slow seek does not turn into a
	 * stream of them. `Behind` is how far it is behind, signed. The pull aims
	 * ahead by how late the last one landed (ResyncLead).
	 */
	void PullBack(double Target, double Behind, bool bLoop, double LastFrame, double FrameSeconds);

	/**
	 * A grouped clip a frame or more off the clock, too little for a seek to be
	 * worth its stall: a player that plays at other rates (Electra, ImgMedia)
	 * runs 5% fast or slow until it is back within half a frame. One that plays
	 * at 1x only (Protron) is left until the next park, as is a timeline clip
	 * heard through its own player, whose sound would change pitch.
	 */
	void TrimDrift(double FrameSeconds);

	/** Sets the rate a grouped clip plays at while TrimDrift trims it, 1 to stop. */
	void SetTrimRate(float Rate);

	/** Index of the frame shown at `Seconds`, as the web's timeToFrame counts it
	 *  (frameTime.ts): a floor, with a millisecond of slack for timestamps stored
	 *  a little under the frame's start. INDEX_NONE when the rate is not known. */
	int64 FrameIndexAt(double Seconds) const;

	/** Where to seek for the frame that holds `Seconds`: just past its start. A
	 *  paused player shows the sample that best covers [time, time + one engine
	 *  frame], so a time in the middle of a frame ties with the next one at 30
	 *  fps. Unchanged when the rate is not known. */
	double FrameSeekSeconds(double Seconds) const;

	/** The frame the picture shows: the last sample the player handed to the
	 *  texture. INDEX_NONE when there is none (just opened, a seek on its way). */
	int64 ShownFrameIndex() const;

	/** How far before the clip's end its last frame is shown from: inside the
	 *  last frame whatever the rate. */
	double EndMarginSeconds() const;

	/** Where the last frame is parked on. */
	double LastFrameSeconds() const { return FMath::Max(0.0, KnownDuration - EndMarginSeconds()); }

	/** Parks the player on `Seconds`, clamped off the clip's end. */
	void SeekTo(double Seconds);

	/**
	 * Runs one web transport command and answers with the resulting state.
	 * `{"op":"play"|"pause"|"state"}` or `{"op":"seek","time":<seconds>}`.
	 * Frame maths stays on the web side, which already owns it for the DOM
	 * player: a frame step arrives here as a seek to a time.
	 * A seek with `"scrub":true` (a scrub or a frame step) is timed, and a slow
	 * one starts the TMV. `{"op":"tmv"}` starts it regardless.
	 * `{"op":"carry","files":[...],"time":<seconds>,"playing":<bool>}` comes just
	 * before the web switches the surface to one of `files`, a pass or version
	 * switch that keeps its position. A grouped surface ignores play, pause and
	 * seek: its group decides (UUnrealCanvasHolePunchBinding::MediaControl's group ops).
	 */
	FString HandleControl(const FString& CommandJson);

	/**
	 * Times scrubs and frame steps on the source, and asks for a TMV only when
	 * they are slow. How bad seeking is depends on the codec, the GOP, the
	 * player and the disk together, and Electra's cost barely moves with the
	 * distance to the keyframe, so measuring it beats guessing it from the file.
	 */
	void StartSeekProbe(double Target);
	void TickSeekProbe();
	void RecordSeekSample(double Seconds);
	double MedianSeekSeconds() const;

	/** `{"file","ready","playing","time","duration","fps","hasSound","muted","tmv","tmvProgress","seekMs"}`
	 *  for the web transport. "tmv" is none, encoding, ready, playing or failed. */
	FString StateJson() const;

	/** Whether this tier's sound is heard: any slot but a wipe's second clip, on a surface that is not
	 *  autoplaying nor grouped (unless the rect gives the grouped clip a volume, and then only inside its
	 *  window), in an editor with sound, not muted. */
	bool IsAudible() const;

	/** Whether this tier has a sound for the web's toggle at all: as IsAudible, muted or not. */
	bool HasOwnSound() const;

	/** Whether the companion decides when the picture plays. */
	bool SoundLeads() const;

	/** Asked to play, but the picture waits on its frame for the sound to start: not moving yet, so a
	 *  follower waits with it. */
	bool IsHeldForSound() const;

	/** Lets go of the player's sound, before the player is handed to a carry or closed. */
	void DetachSound();

	/**
	 * The current frame as a JPEG data URL, for the probe's freeze-frame.
	 *
	 * The 3D tier's handler reads its scene render target, which shows nothing
	 * useful while a media kind owns the punch -- without this, every canvas pan
	 * would replace the video with the preview scene's void grey.
	 */
	void CaptureFrame(TFunction<void(const FString&)> Done) const;

	EVisibility GetImageVisibility() const;

	/** The page's zoom and pan of the picture, in this widget's units. Unset
	 *  when the picture is neither zoomed nor panned. */
	TOptional<FSlateRenderTransform> GetZoomTransform() const;

	/** The rect this slot shows: the primary for slots 0 and 1, the extra
	 *  surface given this slot after. False when the rect names no such surface. */
	bool GetSlotRect(const UUnrealCanvasHolePunchBinding& B, FUnrealCanvasHolePunchRect& Out) const;

	/** Extra surfaces report whether their clip is up, under OpenSignature,
	 *  for the surface's curtain. Slots 0 and 1 report nothing here. */
	void ReportSlotState(bool bReady);

	/** An extra surface reports that its clip failed, which leaves the surface to
	 *  the page until this slot shows it (UUnrealCanvasHolePunchBinding::SetSlotContentFailed). */
	void ReportSlotFailed();

	TWeakObjectPtr<UUnrealCanvasHolePunchBinding> Binding;
	int32 Slot = 0;

	/** This tier's id in the binding's slot content state: unique for the
	 *  session, so a rebuilt panel's new tier is not mistaken for the old one. */
	uint64 ClientId = 0;

	/** An extra surface: when the rect stopped naming it, 0 while it does. Its
	 *  clip closes once that is UUnrealCanvasHolePunchBinding::SurfaceGraceSeconds old. */
	double GoneSince = 0.0;

	/** The surface plays on its own, looping and silent (FUnrealCanvasHolePunchRect::bAutoplay). */
	bool bSurfaceAutoplay = false;

	/** The sync group the surface's clip follows (FUnrealCanvasHolePunchRect::Group),
	 *  empty for none, and the clip's time at group time 0. Never set on slot 1. */
	FString Group;
	double GroupOffset = 0.0;

	/** Since when the rect has stopped naming Group, 0 while it names it. */
	double GroupUnnamedSince = 0.0;

	/** A timeline clip's window, opacity and volume (FUnrealCanvasHolePunchRect::bHasWindow,
	 *  Opacity, Volume), from the rect. */
	bool bHasGroupWindow = false;
	double GroupWindowStart = 0.0;
	double GroupWindowEnd = 0.0;
	FUnrealCanvasPunchKeyedValue OpacityKeys;
	TOptional<FUnrealCanvasPunchKeyedValue> VolumeKeys;

	/** UpdateTimelineState's answers at the group's time (the clip's own for opacity outside a
	 *  group). Outside its window the picture is collapsed and the sound silent. */
	bool bInWindow = true;
	float PictureOpacity = 1.0f;
	float GroupVolume = 0.0f;

	/** A grouped clip: when it last seeked to park on the clock, and where it
	 *  stood when the group last asked it to start (for the Seq in GroupStartSeq),
	 *  so it can tell the group when its picture has moved. */
	double GroupParkAt = 0.0;
	uint32 GroupStartSeq = 0;
	double GroupStartFrom = 0.0;

	/** A grouped clip playing with the clock: its drift, smoothed over a few
	 *  ticks (a single reading is off by up to a frame), since when, and when it
	 *  was last read. Invalid after a seek, a pause or a start. */
	double GroupDrift = 0.0;
	double GroupDriftSince = 0.0;
	double GroupDriftAt = 0.0;
	bool bGroupDriftValid = false;

	/** The rate TrimDrift plays a grouped clip at, 1 when it is not trimming,
	 *  and when it was set. */
	float TrimRate = 1.0f;
	double TrimRateAt = 0.0;

	/** Whether this player takes TrimDrift's rates, once asked. Reset per open. */
	TOptional<bool> bCanTrimRate;

	/** A clip with a negative offset starts a moment before its time comes, so
	 *  its first frames are on time (FUnrealCanvasPunchLeadIn). While it plays from its
	 *  first frame early, `bLeadIn`. Any seek, pause, reopen or group change
	 *  cancels the measurement of a start; the group's Seq guards the rest. */
	FUnrealCanvasPunchLeadIn LeadIn;
	bool bLeadIn = false;

	/** How often FollowGroup runs (the engine's frame), smoothed, and when it last did. */
	double GroupTickSeconds = 1.0 / 30.0;
	double GroupTickAt = 0.0;

	/** What ReportSlotState last said, put back when the other tier has overwritten it. */
	bool bSlotReady = false;

	/** The surface's zoom and pan (FUnrealCanvasHolePunchRect::ZoomScale), and its
	 *  width in CSS pixels, which ZoomOffset is measured against. */
	float ZoomScale = 1.0f;
	FVector2D ZoomOffset = FVector2D::ZeroVector;
	double ZoomRectWidth = 0.0;

	/** The surface's rounded corners and the page's color around them (FUnrealCanvasHolePunchRect::CornerRadius), in
	 *  CSS pixels like ZoomOffset. Zero leaves them square. */
	float CornerRadius = 0.0f;
	FLinearColor CornerColor = FLinearColor::Transparent;

	/** A Transform or Merge preview's plan, parsed from PlanJson when it changes.
	 *  Set, SUnrealCanvasPunchPlanPicture draws the picture instead of the fitted one. */
	FString PlanJson;
	TOptional<FUnrealCanvasPunchPlan> Plan;

	/** The trim window the clip loops in (FUnrealCanvasHolePunchRect::RangeStart), and
	 *  the start it last jumped to, so an edited start jumps again. */
	double RangeStart = -1.0;
	double RangeEnd = -1.0;
	double AppliedRangeStart = -1.0;

	/** Keeps a playing clip inside its trim window, as the page's preview does. */
	void TickRange();

	/** What the plan picture draws: this tier's picture, or a Merge preview's
	 *  foreground, the second file (slot 1's clip, or the still). */
	const FSlateBrush* GetPlanPictureBrush() const;

	/** How far GetPlanPictureBrush's texture turns to stand upright. */
	int32 GetPlanPictureRotation() const;

	/** How far the picture on screen turns to stand upright: the held picture's during a carried switch or a
	 *  hand-over, else OpenFile's. */
	int32 ShownRotationCCW() const;

	/** Degrees counterclockwise OpenFile's frames turn to stand upright (UnrealCanvasPunchVideoRotation). Electra does not
	 *  apply the container's rotation, so the punch does. */
	int32 RotationCCW = 0;

	/** The held picture's rotation, which came with it from the file it was taken from. */
	int32 HeldRotationCCW = 0;

	/** This tier's picture, or null while it has none to show. */
	const FSlateBrush* GetPictureBrush() const;

	/** Slot 0: loads a Merge preview's still foreground when it changes, off the
	 *  game thread, and drops it when the rect has none. */
	void ReconcileStill(const FUnrealCanvasHolePunchRect& R);

	/** Drops the still and any load of it. */
	void ReleaseStill();

	/** Draws a Transform or Merge preview's plan. */
	TSharedPtr<SUnrealCanvasPunchPlanPicture> PlanPicture;

	/** A Merge preview's still foreground (ReconcileStill). Rooted, as Texture is. */
	TStrongObjectPtr<UTexture2D> StillTexture;
	FSlateBrush StillBrush;

	/** The still being decoded for StillSignature; null for a file that would not load. */
	TFuture<TSharedPtr<FImage>> StillLoad;

	/** File|hash of the still loaded, or that failed to load, so a file is tried once. */
	FString StillSignature;

	/** Slot 1: when playback was last pulled back in line with slot 0. */
	double LastResyncAt = 0.0;

	/** Slot 1: how far ahead of slot 0 a resync aims, since the seek lands as
	 *  late as it takes. Learned from where each resync landed. */
	double ResyncLead = 0.0;

	/** Slot 1: the last resync aimed where it meant to, not clamped off the
	 *  end or wrapped round a loop, so where it landed says how late seeks land. */
	bool bLastAimClean = false;

	/** Slot 1: parked on its last frame while slot 0 plays on. */
	bool bHeldAtEnd = false;

	/** The trim window starts at the clip's last frame or past it, so the
	 *  player is paused on that frame while playback is still wanted. */
	bool bRangeHeld = false;

	/** The trim window handed to a player that loops a range itself. Empty
	 *  when none is set. */
	TRange<FTimespan> AppliedWindow = TRange<FTimespan>::Empty();

	/** Whether playback is wanted, counting a request waiting on a carried
	 *  switch or a swap: those record play and pause in their own fields until
	 *  the new file is up. */
	bool PlayingIntent() const;

	/** Rooted: FSlateBrush::SetResourceObject keeps a bare pointer. */
	TStrongObjectPtr<UMediaPlayer> Player;
	TStrongObjectPtr<UMediaTexture> Texture;
	FSlateBrush Brush;

	/** Set while Player and Texture are a live picture's, shared with every surface showing it. */
	TSharedPtr<FUnrealCanvasPunchLiveFeed> LiveFeed;

	/** The player's sound. See FUnrealCanvasPunchSound. */
	TUniquePtr<FUnrealCanvasPunchSound> Sound;

	/** The source's sound while the picture is its TMV, which has none. See FUnrealCanvasPunchSoundCompanion. */
	TUniquePtr<FUnrealCanvasPunchSoundCompanion> Companion;

	/** Whether OpenFile has a sound track, once known: from its own player, or found out by the
	 *  companion when the file opened straight as its TMV. */
	TOptional<bool> SourceHasSound;

	/** The companion's player failed on this file: the next play (or unmute) opens another. */
	bool bRetrySoundOnPlay = false;

	/** For the onset log (UnrealCanvas.HolePunch.SoundEnvelope). */
	bool bSoundOnset = false;

	/**
	 * A carried switch: the web announced it with `{"op":"carry"}`, so the new
	 * file opens at the old one's time, and the old picture stays up until it is
	 * there. Without it the switch went through the new texture's placeholder
	 * and the new file's first frame before landing where the old one was.
	 * HeldPlayer is the outgoing player, paused. HeldTexture is its texture,
	 * which the brush draws until TickCarry moves it.
	 */
	TStrongObjectPtr<UMediaPlayer> HeldPlayer;
	TStrongObjectPtr<UMediaTexture> HeldTexture;
	TSharedPtr<FUnrealCanvasPunchLiveFeed> HeldLiveFeed;

	struct FPendingCarry
	{
		TArray<FString> Files;
		double Seconds = 0.0;
		bool bPlaying = false;
		double At = 0.0;
	};

	/** Announced and waiting for the switch it is for. */
	TOptional<FPendingCarry> PendingCarry;

	/** Where the incoming file is headed, negative when no carry is running. */
	double CarrySeconds = -1.0;
	bool bCarryPlaying = false;
	bool bCarrySeekIssued = false;
	/** Ticks since the carried seek landed; -1 until then. The swap waits a tick
	 *  for the landed frame to reach the texture. */
	int32 CarryTicksSinceLanded = -1;
	double CarryStartedAt = 0.0;
	/** When the carried seek went out; its landing is timed from here. */
	double CarrySeekIssuedAt = 0.0;

	/** view|file|hash of what is open, empty when nothing is. Compared against
	 *  the latest rect's signature to decide when to reopen. */
	FString OpenSignature;

	/** The file the web put a marker on. What StateJson reports as "file". */
	FString OpenFile;

	/** The file actually open: OpenFile, or its TMV from FUnrealCanvasPunchTmvCache. */
	FString PlayFile;
	bool bPlayingTmv = false;

	/** What is open is a live picture (OpenLive), not a clip. */
	bool bLive = false;

	/** Between SwapToTmv and the restore, or a fallback to the source. */
	bool bSwapping = false;

	/** The TMV for OpenFile failed to open. Not retried until the file reopens. */
	bool bTmvBroken = false;

	/** Time and play state to put back once the swapped-to file is open.
	 *  Negative when there is nothing to restore. */
	double RestoreSeconds = -1.0;
	bool bRestorePlaying = false;

	/** The player that opened OpenFile. The transcode reads it with the same one. */
	FName SourcePlayerName;

	/** The seek being timed: when it was asked for and where to. Zero when none. */
	double SeekProbeStart = 0.0;
	double SeekProbeTarget = 0.0;

	/** Measured seek times on OpenFile, in seconds. */
	TArray<double> SeekSamples;

	/** Set once the samples have decided: a TMV was requested, or seeking is fine. */
	bool bSeekVerdict = false;

	/** A TMV asked for while the file was still opening, issued once it is up.
	 *  Kept across a carried switch: the press is for what the surface shows, and
	 *  a dropped clip switches to its imported copy as the import lands. Dropped
	 *  on any other file change or close. */
	bool bTmvRequested = false;

	/** Duration and frame rate of OpenFile, held across a swap. */
	double KnownDuration = 0.0;
	float KnownFps = 0.0f;

	/** How smoothly the picture plays, for the state (the web's readout) and the hitch log. */
	FUnrealCanvasPunchFrameMeter FrameMeter;
	bool bStallReported = false;

	/** The still the web shows while the punch hides, captured off the game thread. Mutable: the capture
	 *  handler is const, and asking for a still starts the next one. */
	mutable FUnrealCanvasPunchFrameCapture FrameCapture;

	/** Players to try for OpenFile, in order. NAME_None is UE's own choice. */
	TArray<FName> PlayerCandidates;
	int32 NextCandidate = 0;

	/**
	 * Whether the opened media has a video track. Latched, and read off the track
	 * count rather than the texture: a UMediaTexture gets a placeholder surface
	 * the moment its player opens anything, so it measures non-empty for audio.
	 */
	bool bHasPicture = false;

	/** Whether the user asked for playback. Reconciled every tick -- see Reconcile. */
	bool bWantsPlaying = false;

	/** Whether this signature has been reported ready, so it is reported once. */
	bool bReported = false;

	/** Whether this signature was reported failed, so it is not retried forever. A live picture's player stays
	 *  open while failed. */
	bool bFailed = false;

	/** Last time asked for by a seek. Reported in place of the player's clock
	 *  while paused, so the web's frame readout does not jitter back to a time
	 *  the decoder has not caught up from yet. The seek itself goes to the start
	 *  of that time's frame (FrameSeekSeconds), so both name the same frame.
	 *  Negative when unset: paused without a seek, the readout is the frame shown. */
	double ParkedSeconds = -1.0;

	/** When to give up on a file that opened but never produced a frame. */
	double OpenDeadline = 0.0;

	/**
	 * ImgMedia's mip selection for this tier's TMV: the provider holds the size the
	 * picture is drawn at. MipRegistration points ImgMedia at it for Texture while
	 * that plays a TMV, HeldMipRegistration for HeldTexture, whose paused player can
	 * still decode its frame again.
	 */
	TSharedPtr<FUnrealCanvasPunchTileVisibilityProvider, ESPMode::ThreadSafe> MipProvider;
	FUnrealCanvasPunchTileVisibilityRegistration MipRegistration;
	FUnrealCanvasPunchTileVisibilityRegistration HeldMipRegistration;

	/** Keeps MipRegistration on Texture while PlayFile is a TMV and
	 *  UnrealCanvas.HolePunch.TmvMipSelect is on, and reports the picture's size to the
	 *  provider when it has changed enough (UnrealCanvasPunchMipSelect::ShouldReport).
	 *  Runs every tick and before every open, so a TMV opens registered. */
	void ReconcileMipSelect();

	/** Screen pixels the whole frame covers as this tier last drew it: fitted,
	 *  turned and zoomed as drawn, at the display's scale. Zero before the first
	 *  paint. A hidden tier keeps the size it was last drawn at. */
	FVector2D MeasureDrawnSize() const;

	/** The mip levels this tier asks ImgMedia for, for UnrealCanvas.HolePunch.Status. */
	FString DescribeMipSelect() const;

	FTSTicker::FDelegateHandle TickerHandle;
};
