// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SUnrealCanvasMediaPreview.h"

#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "FileMediaSource.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CoreDelegates.h"
#include "IMediaModule.h"
#include "MediaPlayer.h"
#include "MediaPlayerOptions.h"
#include "MediaTexture.h"
#include "UnrealCanvasFileTypes.h"
#include "UnrealCanvasFrameMeter.h"
#include "UnrealCanvasFrameTime.h"
#include "UnrealCanvasMediaSound.h"
#include "UnrealCanvasPlaybackStore.h"
#include "UnrealCanvasTmvCache.h"
#include "Modules/ModuleManager.h"
#include "UnrealCanvasViewersModule.h"
#include "Misc/Paths.h"
#include "SUnrealCanvasTransportBar.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "UObject/Package.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SUnrealCanvasMediaPreview"

namespace UnrealCanvasMediaPreviewDefs
{
	/** Height of the click-to-scrub band along the bottom edge, in local units. Wide enough to hit
	 *  without aiming, narrow enough that most of the body still toggles playback. */
	static constexpr float ScrubBandHeight = 14.f;

	/** Drawn height of the progress bar. Thinner than the band it lives in: the target is generous,
	 *  the decoration is not. */
	static constexpr float ScrubBarThickness = 4.f;

	/** How long a scrub keeps being asked for before the widget drops it. Long enough to outlast a slow
	 *  seek on a large clip, short enough that a position the player will never reach does not become a
	 *  standing argument with playback the user starts afterwards. */
	static constexpr double ScrubSettleSeconds = 8.0;

	/**
	 * How long the playhead must sit *completely still* with a position outstanding before the widget
	 * re-asks for it. Patient on purpose, and the number was measured rather than chosen.
	 *
	 * A hard seek flushes the facade's sample queues and demands a new sequence index, and the arrival of
	 * a sample carrying that index is the only thing that ends the seek -- so re-asking while one is in
	 * flight destroys the answer it was waiting for. At 0.35s this widget re-asked about eight times per
	 * gesture and made every scrub worse than no reconcile at all: three seconds after a request for
	 * 4.01s the player was still sitting at 0.50s, and at the end of the clip the repeated flush walked
	 * the playhead around the loop to 1% instead of leaving it on the last frame.
	 *
	 * Two seconds of a frozen position is not something a working pipeline does on local files, and a
	 * genuine wedge lasts forever, so waiting this long to break one costs nothing.
	 */
	static constexpr double ScrubRetrySeconds = 2.0;

	/**
	 * How close to the requested position counts as being there.
	 *
	 * A quarter of a second, because that is the scale at which "arrived" is a UI question rather than a
	 * decoding one: nobody can see a quarter second of difference on a scrub bar, and a wedge -- the thing
	 * this tolerance must not hide -- leaves the playhead *seconds* away, on the position it was already
	 * showing. Measured on the gate: a scrub landed 112ms past its target (the decoder delivered the frame
	 * after it, not the one straddling it), and a one-frame tolerance called that a miss and re-asked for a
	 * position the player was already sitting on. `FrameTicks` stays in the maximum for a clip whose frames
	 * are longer than this -- a sequence render at a handful of fps is a real case here.
	 */
	static constexpr int64 ScrubArriveFloorTicks = 250 * ETimespan::TicksPerMillisecond;


	/** A player that has neither produced a frame nor failed by now is not going to. Media Foundation
	 *  and libvpx both report some failures by simply never becoming ready, so without a deadline the
	 *  tile would say "opening…" forever and hold a slot while doing it. */
	static constexpr double OpenTimeoutSeconds = 10.0;

	/** How long a file named as video may report a duration and no video track before it is shown as
	 *  audio. Long enough for a player that states the duration before its track list (Electra with an
	 *  .mkv), well inside the open timeout. */
	static constexpr double NoVideoTrackGraceSeconds = 3.0;

	/** A user seek slower than this counts as slow. One sample twice this slow, or a median of two at it,
	 *  queues a TMV; three quick ones settle that none is needed. Same numbers as SUnrealCanvasHolePunchMedia. */
	static constexpr double SlowSeekSeconds = 0.15;
	static constexpr int32 FastSeekSamples = 3;

	/** A seek not landed by now is recorded as having taken this long. */
	static constexpr double SeekProbeTimeoutSeconds = 3.0;

	/** How long a parked picture waits for a viewer to adopt it, and how long an adopted one is drawn at
	 *  most while the new file opens. Same cap as the punch's carry. */
	static constexpr double ParkedPictureSeconds = 3.0;

	/** Retry cadence when the budget refused a slot. There is no "a slot freed up" notification, so
	 *  the widget asks again occasionally -- rarely enough to be free, often enough that closing a
	 *  video elsewhere fills this tile in without an interaction. */
	static constexpr double NoSlotRetrySeconds = 1.0;

	/** Rank added while playing. Larger than the hover bonus on purpose: pointing at a second tile
	 *  should not stop the video you asked to play. */
	static constexpr int32 PlayingBonus = 20;

	static constexpr int32 HoverBonus = 10;

	/** The state as the pool reports it. Lowercase and stable: this is what a gate compares against,
	 *  so it is deliberately not the on-screen wording, which is prose and is allowed to change. */
	const TCHAR* StateName(EUnrealCanvasMediaPreviewState State)
	{
		switch (State)
		{
		case EUnrealCanvasMediaPreviewState::Idle:     return TEXT("idle");
		case EUnrealCanvasMediaPreviewState::Opening:  return TEXT("opening");
		case EUnrealCanvasMediaPreviewState::Ready:    return TEXT("ready");
		case EUnrealCanvasMediaPreviewState::Failed:   return TEXT("failed");
		case EUnrealCanvasMediaPreviewState::Missing:  return TEXT("missing");
		case EUnrealCanvasMediaPreviewState::NoSlot:   return TEXT("noslot");
		default:                                 return TEXT("?");
		}
	}
}

/**
 * The playhead reconcile in `Tick`, switchable off.
 *
 * Not a kill switch for the field -- it is what makes the fix *falsifiable*. A green suite proves a
 * fix does no harm; it proves the fix MATTERS only if the same suite fails with the fix off, and
 * without this there is no way to turn one off short of a rebuild. Paired with `DropScrubs` below it
 * turns "the scrub bar seems fine now" into a two-sided measurement.
 */
static TAutoConsoleVariable<bool> CVarScrubReconcile(
	TEXT("UnrealCanvas.Video.ScrubReconcile"),
	true,
	TEXT("Re-ask the media player for a scrub position it has not reached. Off reverts to fire-and-forget."),
	ECVF_Default);

/**
 * Fault injection: pretend the player ignored every scrub request.
 *
 * The wedge this widget defends against is a race -- rare by nature, which is exactly why waiting for
 * one is not a test strategy. Six clean runs of the gate said nothing about whether the rescue path
 * works, because the rescue path never ran. This makes the failure an *input*: with scrubs dropped,
 * the only thing that can move the playhead is the reconcile, so the reconcile becomes directly
 * assertable instead of being taken on faith.
 *
 * It simulates the observable behaviour of the wedge (a `Scrub` that returns success and does
 * nothing), not its internal cause, which is the honest scope: it proves the rescue works against a
 * dropped seek, not that the facade's seek deferral still occurs.
 */
static TAutoConsoleVariable<bool> CVarDropScrubs(
	TEXT("UnrealCanvas.Video.DropScrubs"),
	false,
	TEXT("Testing: swallow every Scrub() so only the reconcile can move the playhead."),
	ECVF_Default);

namespace UnrealCanvasMediaPreviewParking
{
	/** A frame a destroyed viewer left on screen, for the viewer rebuilt in its place. */
	struct FParked
	{
		TStrongObjectPtr<UMediaPlayer> Player;
		TStrongObjectPtr<UMediaTexture> Texture;
		FVector2D ImageSize = FVector2D::ZeroVector;
		double At = 0.0;
	};

	/** By ResumeKey: the node, which is what a pass or version switch keeps. */
	static TMap<FString, FParked> Parked;
	static FTSTicker::FDelegateHandle PruneHandle;
	static bool bPreExitRegistered = false;

	static void Close(FParked& Entry)
	{
		if (Entry.Player.IsValid())
		{
			Entry.Player->Close();
		}
	}

	/** Closes pictures nobody adopted. Until then each is a paused decoder. */
	static bool Prune(float)
	{
		const double Now = FPlatformTime::Seconds();
		for (auto It = Parked.CreateIterator(); It; ++It)
		{
			if (Now - It->Value.At > UnrealCanvasMediaPreviewDefs::ParkedPictureSeconds)
			{
				Close(It->Value);
				It.RemoveCurrent();
			}
		}
		if (Parked.IsEmpty())
		{
			PruneHandle.Reset();
			return false;
		}
		return true;
	}

	/** Players kept here would otherwise be released during static destruction, after UObjects are gone. */
	static void ReleaseAtExit()
	{
		for (TPair<FString, FParked>& Pair : Parked)
		{
			Close(Pair.Value);
		}
		Parked.Reset();
		if (PruneHandle.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(PruneHandle);
			PruneHandle.Reset();
		}
	}

	static void Park(const FString& Key, FParked&& Entry)
	{
		if (FParked* Old = Parked.Find(Key))
		{
			Close(*Old);
		}
		Parked.Add(Key, MoveTemp(Entry));
		if (!PruneHandle.IsValid())
		{
			PruneHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&Prune), 0.5f);
		}
		if (!bPreExitRegistered)
		{
			FCoreDelegates::OnEnginePreExit.AddStatic(&ReleaseAtExit);
			bPreExitRegistered = true;
		}
	}
}

namespace UnrealCanvasMediaPreviewLive
{
	/** Every live viewer, by ResumeKey: the node. Raw, and removed in the destructor. */
	static TMap<FString, TArray<SUnrealCanvasMediaPreview*>> ByKey;
}

void SUnrealCanvasMediaPreview::Construct(const FArguments& InArgs)
{
	FilePath = InArgs._FilePath;
	NodeId = InArgs._NodeId;
	MaxDim = InArgs._MaxDim;
	BasePriority = InArgs._BasePriority;
	PriorityBonus = InArgs._PriorityBonus;
	bAutoplay = InArgs._Autoplay;
	bLooping = InArgs._Looping;
	bShowScrubBar = InArgs._ShowScrubBar;
	bShowTransport = InArgs._ShowTransport;
	ResumeKey = InArgs._ResumeKey;
	StandInFactory = InArgs._StandInFactory;

	// A viewer that autoplays was opened deliberately -- maximize, details panel -- so it speaks for
	// this clip from the start. A tile earns the right by being clicked or scrubbed. See `bDriven`.
	bDriven = bAutoplay;

	// The declared family, which is all that is knowable before the file is open. See `bExpectsPicture`
	// for why this is allowed to decide the wording and the tag and nothing else.
	bExpectsPicture = UnrealCanvasFileTypes::KindFromPath(FilePath) != EUnrealCanvasMediaKind::Audio;

	// Two tags, and the second one is not decoration. `UnrealCanvas.MediaPreview` is what a host or a gate
	// asks when the question is "is a clip mounted here"; the family tag is what it asks when the
	// question is "is this the audio one". Emitting only the general tag would force every existing
	// video gate to re-qualify what it found, and emitting only the family tag would make a sweep for
	// "any playable viewer" enumerate families -- which is the per-kind conditional this project keeps
	// out of hosts, wearing a query as a disguise.
	const FName FamilyTag(bExpectsPicture ? TEXT("UnrealCanvas.VideoPreview") : TEXT("UnrealCanvas.AudioPreview"));
	const FName StatusTag(*(FamilyTag.ToString() + TEXT(".Status")));
	const FName ScrubTag(*(FamilyTag.ToString() + TEXT(".Scrub")));

	Brush.DrawAs = ESlateBrushDrawType::Image;

	// On this widget, not its content: what takes keyboard focus for , and . (a probe focuses it by name).
	AddMetadata(MakeShared<FTagMetaData>(TEXT("UnrealCanvas.MediaViewer")));

	ChildSlot
	[
		SNew(SVerticalBox)

		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		[
		SNew(SOverlay)
		.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.MediaPreview")))
		.AddMetaData<FTagMetaData>(FTagMetaData(FamilyTag))

		+ SOverlay::Slot()
		[
			SNew(SScaleBox)
			.Stretch(EStretch::ScaleToFit)
			.Visibility(this, &SUnrealCanvasMediaPreview::GetImageVisibility)
			[
				SAssignNew(PictureImage, SImage)
				.Image(&Brush)
			]
		]

		// The whole of the viewer when there are no pixels. Built unconditionally rather than only for
		// files the extension calls audio, because the capability that decides it -- no video track -- is
		// not knowable here, and a widget that had to be rebuilt to find out would drop the decoder slot
		// and the playhead it had just acquired.
		+ SOverlay::Slot()
		.VAlign(VAlign_Center)
		.Padding(4.f, 0.f)
		[
			SNew(SUnrealCanvasTransportBar)
			.Visibility(this, &SUnrealCanvasMediaPreview::GetTransportVisibility)
			.IsPlaying_Lambda([this]() { return bWantsPlaying; })
			.Progress(this, &SUnrealCanvasMediaPreview::GetScrubFraction)
			.Duration(this, &SUnrealCanvasMediaPreview::GetDuration)
			// Same threshold the video scrub band uses, for the same reason -- below it there is no room
			// to aim -- except that here it costs the readout rather than the ability to play.
			.ShowTime(MaxDim <= 0 || MaxDim >= 96)
			.HasSound(true)
			.OnTogglePlay(this, &SUnrealCanvasMediaPreview::TogglePlay)
			.OnScrub(this, &SUnrealCanvasMediaPreview::ScrubTo)
		]

		// The stand-in still, drawn while the pool has refused this viewer a slot -- which on a crowded
		// canvas is a permanent condition for some tiles, not a transient one. Under the status line so
		// a state that still has something to say can say it over the picture, and above the decoder's
		// image slot, which is collapsed in every state this one is visible in.
		+ SOverlay::Slot()
		[
			SAssignNew(StandInHost, SBox)
			.Visibility(this, &SUnrealCanvasMediaPreview::GetStandInVisibility)
		]

		// The status line is the honest half of this widget. A blank tile is indistinguishable from a
		// broken one, and three of the states here -- no slot, failed, opening -- are things someone
		// would otherwise file as "video does not work in the native UI".
		+ SOverlay::Slot()
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.AddMetaData<FTagMetaData>(FTagMetaData(StatusTag))
			.Visibility(this, &SUnrealCanvasMediaPreview::GetStatusVisibility)
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
			.ColorAndOpacity(FSlateColor(FLinearColor(0.6f, 0.6f, 0.6f)))
			.Justification(ETextJustify::Center)
			.AutoWrapText(true)
			.Text(this, &SUnrealCanvasMediaPreview::GetStatusText)
		]

		+ SOverlay::Slot()
		.VAlign(VAlign_Bottom)
		[
			SNew(SBox)
			.HeightOverride(UnrealCanvasMediaPreviewDefs::ScrubBarThickness)
			.Visibility(this, &SUnrealCanvasMediaPreview::GetScrubVisibility)
			[
				SNew(SProgressBar)
				.AddMetaData<FTagMetaData>(FTagMetaData(ScrubTag))
				.Percent(this, &SUnrealCanvasMediaPreview::GetScrubPercent)
			]
		]
		]

		// A surface's video transport: the web player's row under a maximized video, frame steps and TMV
		// badge included. The same bar the audio presentation uses, told the frame rate.
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.f, 2.f)
		[
			SAssignNew(VideoTransport, SUnrealCanvasTransportBar)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.VideoPreview.Transport")))
			.Visibility(this, &SUnrealCanvasMediaPreview::GetVideoTransportVisibility)
			.IsPlaying_Lambda([this]() { return bWantsPlaying; })
			.Progress(this, &SUnrealCanvasMediaPreview::GetScrubFraction)
			.Duration(this, &SUnrealCanvasMediaPreview::GetDuration)
			.FrameRate(this, &SUnrealCanvasMediaPreview::GetFrameRate)
			.OnTogglePlay(this, &SUnrealCanvasMediaPreview::TogglePlay)
			.OnScrub(this, &SUnrealCanvasMediaPreview::ScrubTo)
			.OnStepFrame(this, &SUnrealCanvasMediaPreview::StepFrame)
			.Smoothness_Lambda([this]() -> TOptional<SUnrealCanvasTransportBar::FSmoothness>
			{
				if (!FrameMeter.IsValid() || !FrameMeter->IsMeasuring())
				{
					return TOptional<SUnrealCanvasTransportBar::FSmoothness>();
				}
				SUnrealCanvasTransportBar::FSmoothness Out;
				Out.ShownFps = FMath::RoundToFloat(FrameMeter->GetShownFps() * 10.f) / 10.f;
				Out.WorstGapMs = FrameMeter->GetWorstGapMs();
				Out.Skipped = FrameMeter->GetSkippedFrames();
				return Out;
			})
			.HasSound_Lambda([this]()
			{
				// Only where the toggle does something: an editor with sound.
				return GEngine != nullptr && GEngine->UseSound()
					&& (SourceHasSound.Get(false) || (Player.IsValid() && Player->GetNumTracks(EMediaPlayerTrack::Audio) > 0));
			})
			.Trailing()
			[
				SNew(SBox)
				.Visibility_Lambda([this]() { return GetTmvText().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
				[
					SNew(SOverlay)
					+ SOverlay::Slot()
					[
						SNew(STextBlock)
						.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.VideoPreview.Tmv")))
						.Visibility_Lambda([this]() { return IsTmvButton() ? EVisibility::Collapsed : EVisibility::Visible; })
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
						.ColorAndOpacity(FSlateColor(FLinearColor(0.55f, 0.8f, 1.f)))
						.ToolTipText(this, &SUnrealCanvasMediaPreview::GetTmvTooltip)
						.Text(this, &SUnrealCanvasMediaPreview::GetTmvText)
					]
					+ SOverlay::Slot()
					[
						SNew(SButton)
						.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.VideoPreview.MakeTmv")))
						.Visibility_Lambda([this]() { return IsTmvButton() ? EVisibility::Visible : EVisibility::Collapsed; })
						.ButtonStyle(FAppStyle::Get(), "SimpleButton")
						.ContentPadding(FMargin(4.f, 0.f))
						.ToolTipText(this, &SUnrealCanvasMediaPreview::GetTmvTooltip)
						.OnClicked(this, &SUnrealCanvasMediaPreview::OnMakeTmv)
						[
							SNew(STextBlock)
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
							.Text(this, &SUnrealCanvasMediaPreview::GetTmvText)
						]
					]
				]
			]
		]
	];

	if (!ResumeKey.IsEmpty())
	{
		UnrealCanvasMediaPreviewLive::ByKey.FindOrAdd(ResumeKey).Add(this);
	}

	// Asked for immediately rather than on first paint: a canvas of video tiles should fill in as it
	// opens, and the budget is what keeps that from being nine decoders at once.
	EnsureOpen();
}

SUnrealCanvasMediaPreview::SUnrealCanvasMediaPreview() = default;

SUnrealCanvasMediaPreview::~SUnrealCanvasMediaPreview()
{
	// Before anything is torn down, because a destructor is the most common way this widget ends: the
	// pass picker rebuilds the node body, and the replacement is constructed from what this one leaves
	// behind. The per-tick record has already caught the ordinary case; this catches the last fraction
	// of a second, and an outstanding scrub that had not landed yet.
	RecordPlayback();

	// Raw `this`, not SharedThis: the shared reference is already gone by the time a destructor runs.
	FUnrealCanvasLiveMediaBudget::Get().Release(this);
	if (TArray<SUnrealCanvasMediaPreview*>* Live = UnrealCanvasMediaPreviewLive::ByKey.Find(ResumeKey))
	{
		Live->RemoveSingleSwap(this);
		if (Live->IsEmpty())
		{
			UnrealCanvasMediaPreviewLive::ByKey.Remove(ResumeKey);
		}
	}

	ReleaseHeld();
	if (!ParkPicture() && Player.IsValid())
	{
		Player->Close();
	}
}

bool SUnrealCanvasMediaPreview::ParkPicture()
{
	// Only a real frame this viewer is drawing: a picture that is still opening, a swap mid-flight, or an
	// audio clip has nothing a replacement could show.
	if (ResumeKey.IsEmpty() || !Player.IsValid() || !Texture.IsValid() || bSwapping || !bHasPicture
		|| State != EUnrealCanvasMediaPreviewState::Ready || Brush.GetResourceObject() != Texture.Get())
	{
		return false;
	}

	Player->Pause();
	Companion.Reset();
	if (Sound.IsValid())
	{
		Sound->Detach();
	}
	UnrealCanvasMediaPreviewParking::FParked Entry;
	Entry.Player = MoveTemp(Player);
	Entry.Texture = MoveTemp(Texture);
	Entry.ImageSize = FVector2D(Brush.ImageSize);
	Entry.At = FPlatformTime::Seconds();
	UnrealCanvasMediaPreviewParking::Park(ResumeKey, MoveTemp(Entry));
	return true;
}

void SUnrealCanvasMediaPreview::AdoptParkedPicture()
{
	bLookedForParked = true;
	UnrealCanvasMediaPreviewParking::FParked Entry;
	if (ResumeKey.IsEmpty() || !UnrealCanvasMediaPreviewParking::Parked.RemoveAndCopyValue(ResumeKey, Entry))
	{
		return;
	}
	if (FPlatformTime::Seconds() - Entry.At > UnrealCanvasMediaPreviewDefs::ParkedPictureSeconds)
	{
		UnrealCanvasMediaPreviewParking::Close(Entry);
		return;
	}

	HeldPlayer = MoveTemp(Entry.Player);
	HeldTexture = MoveTemp(Entry.Texture);
	HeldSince = FPlatformTime::Seconds();
	HeldTicksSinceLanded = -1;
	Brush.SetResourceObject(HeldTexture.Get());
	Brush.ImageSize = FVector2f(Entry.ImageSize);
	UE_LOGF(LogUnrealCanvasViewers, Log, "Unreal Canvas media: carrying the picture over to '%ls'", *FPaths::GetCleanFilename(FilePath));
}

void SUnrealCanvasMediaPreview::ReleaseHeld()
{
	if (!HeldPlayer.IsValid() && !HeldTexture.IsValid())
	{
		return;
	}
	if (Brush.GetResourceObject() == HeldTexture.Get())
	{
		Brush.SetResourceObject(nullptr);
	}
	if (HeldPlayer.IsValid())
	{
		HeldPlayer->Close();
	}
	HeldPlayer.Reset();
	HeldTexture.Reset();
	HeldTicksSinceLanded = -1;
}

void SUnrealCanvasMediaPreview::EnsureOpen()
{
	if (FilePath.IsEmpty())
	{
		UE_LOGF(LogUnrealCanvasViewers, Warning, "Unreal Canvas media: preview constructed with no file path");
		State = EUnrealCanvasMediaPreviewState::Missing;
		return;
	}

	if (Player.IsValid())
	{
		return;
	}

	// Tested before a slot is requested, so a canvas full of unresolvable paths does not spend the
	// whole live-media budget on decoders that cannot open anything -- and so the tile can say which
	// of the two problems it has. `IMediaPlayerFactory::CanPlayUrl` only inspects the extension, so
	// the factory that chose this widget has already said yes to a path that may not exist.
	if (!FPaths::FileExists(FilePath))
	{
		UE_LOGF(LogUnrealCanvasViewers, Warning, "Unreal Canvas media: no file at '%ls'", *FilePath);
		State = EUnrealCanvasMediaPreviewState::Missing;
		return;
	}

	const TSharedRef<IUnrealCanvasLiveMediaClient> Self = StaticCastSharedRef<IUnrealCanvasLiveMediaClient>(SharedThis(this));
	if (!FUnrealCanvasLiveMediaBudget::Get().Request(Self))
	{
		State = EUnrealCanvasMediaPreviewState::NoSlot;
		EnsureStandIn();
		return;
	}

	Player.Reset(NewObject<UMediaPlayer>(GetTransientPackage(), NAME_None, RF_Transient));

	// Frames only arrive while the player is running, and a poster frame is a real decoded frame, so
	// the sequence is: play, take the first frame, then let the tick stop it (see Tick) unless the
	// caller actually wanted it running.
	Player->PlayOnOpen = true;

	Texture.Reset(NewObject<UMediaTexture>(GetTransientPackage(), NAME_None, RF_Transient));

	// Without this the texture blanks to the clear colour the moment playback stops, which would make
	// the parked poster frame -- the entire point of opening a tile's video at all -- disappear.
	Texture->AutoClear = false;
	Texture->NewStyleOutput = true;
	Texture->SetMediaPlayer(Player.Get());
	Texture->UpdateResource();

	Sound = MakeUnique<FUnrealCanvasMediaSound>();
	Sound->Attach(Player.Get());

	// A clip with a finished TMV opens as it straight away. See `PlayFile`.
	const FString Tmv = FUnrealCanvasTmvCache::FindReady(FilePath);
	bPlayingTmv = !Tmv.IsEmpty();
	PlayFile = bPlayingTmv ? Tmv : FilePath;
	PlayerCandidates = PlayerCandidatesFor(PlayFile);
	NextCandidate = 0;
	SourcePlayerName = NAME_None;

	if (!OpenWithNextPlayer() && !(bPlayingTmv && FallBackToSource()))
	{
		// Warning, not Verbose: this draws a permanent failure message in the UI, and a UI-visible
		// failure that says nothing at default log verbosity cannot be diagnosed from a bug report.
		UE_LOGF(LogUnrealCanvasViewers, Warning, "Unreal Canvas media: no player accepted '%ls'", *FilePath);
		Teardown(EUnrealCanvasMediaPreviewState::Failed);
		return;
	}

	State = EUnrealCanvasMediaPreviewState::Opening;
	// A reopen is not a play: a tile whose slot was revoked and later regained comes back parked, the
	// way it started. Only a caller that asked for autoplay gets it. Same for the playhead — a fresh
	// player is at zero and nobody has scrubbed this one.
	bWantsPlaying = bAutoplay;
	WantedTimeTicks.Reset();
	PendingResumeTicks = 0;
	NoVideoTrackSince = -1.0;

	// ...unless something was already watching this video, in which case pick it up where it was left
	// rather than starting over. Which is the whole ask: switching from Beauty to Depth should land on
	// the frame being compared, still paused if it was paused.
	//
	// The position is restored unconditionally, the play state only where autoplay was already allowed.
	// A node tile is a paused poster frame by design, and a tile that started running on its own
	// because its maximized view had been playing would be a new surprise -- but a tile resuming
	// *parked on the frame you left it on* is strictly the old behaviour, improved. Note this also
	// makes the mark OVERRIDE autoplay downwards: a maximized view whose video the user paused stays
	// paused across the switch, which is half of what was asked for.
	if (const TOptional<FUnrealCanvasPlaybackMark> Mark = FUnrealCanvasPlaybackStore::Get().Find(ResumeKey))
	{
		bWantsPlaying = bAutoplay && Mark->bPlaying;
		// Held, not issued: the duration needed to clamp it is not known until the first frame arrives.
		PendingResumeTicks = FMath::Max<int64>(0, Mark->TimeTicks);
	}
	if (bWantsPlaying)
	{
		TakeOverPlayback();
	}

	OpenDeadline = FPlatformTime::Seconds() + UnrealCanvasMediaPreviewDefs::OpenTimeoutSeconds;
}

void SUnrealCanvasMediaPreview::Teardown(EUnrealCanvasMediaPreviewState NewState)
{
	// First, while there is still a player to ask. A revoked slot is the case that matters: the viewer
	// comes back when the budget frees up, and it should come back where it was.
	RecordPlayback();

	Companion.Reset();
	if (Sound.IsValid())
	{
		Sound->Detach();
	}
	if (Player.IsValid())
	{
		Player->Close();
	}

	// The brush must let go before the texture does: it holds a bare UObject pointer, and a brush
	// pointing at a collected texture is a crash rather than a blank tile.
	ReleaseHeld();
	Brush.SetResourceObject(nullptr);
	Texture.Reset();
	Player.Reset();

	bWantsPlaying = false;
	bScrubbing = false;
	// Re-latched by the next open, not carried across it. A revoked slot may come back on a different
	// player, and a stale `true` would collapse the transport of an audio tile that had briefly been
	// something else -- but more importantly it keeps the flag meaning "this player has shown a frame"
	// rather than "some player once did".
	bHasPicture = false;
	// A playhead position wanted of a player that no longer exists would be asked of its replacement, and
	// a reopen re-reads what it wants from the store above, which is the only thing that should decide.
	WantedTimeTicks.Reset();
	PendingResumeTicks = 0;
	bPlayingTmv = false;
	bTmvBroken = false;
	bSwapping = false;
	SwapRestoreTicks = -1;
	PlayerCandidates.Reset();
	SeekProbeStart = 0.0;
	SeekSamples.Reset();
	bSeekVerdict = false;
	LastFollowTicks.Reset();
	ParkedTicks.Reset();
	State = NewState;

	FUnrealCanvasLiveMediaBudget::Get().Release(this);
}

void SUnrealCanvasMediaPreview::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	if (State == EUnrealCanvasMediaPreviewState::NoSlot)
	{
		if (InCurrentTime >= NextSlotRetryTime)
		{
			NextSlotRetryTime = InCurrentTime + UnrealCanvasMediaPreviewDefs::NoSlotRetrySeconds;
			EnsureOpen();
		}

		return;
	}

	if (!Player.IsValid() || !Texture.IsValid())
	{
		return;
	}

	// Back on screen after another viewer took the clip over (a tile whose node was maximized): show where
	// that viewer left it. Paused: a tile is a poster frame until clicked.
	const bool bBackOnScreen = LastTickFrame != 0 && GFrameCounter > LastTickFrame + 1;
	LastTickFrame = GFrameCounter;
	// Not ticked while off screen: the meter starts again, or the first new picture reads as a gap of seconds.
	if (bBackOnScreen && FrameMeter.IsValid())
	{
		FrameMeter->Reset();
	}
	if (bYielded && bBackOnScreen && State == EUnrealCanvasMediaPreviewState::Ready)
	{
		bYielded = false;
		if (const TOptional<FUnrealCanvasPlaybackMark> Mark = FUnrealCanvasPlaybackStore::Get().Find(ResumeKey);
			Mark.IsSet() && FMath::Abs(Mark->TimeTicks - CurrentTicks()) > FrameTicks())
		{
			RequestTimeTicks(Mark->TimeTicks);
		}
	}

	if (Sound.IsValid())
	{
		const bool bAudible = IsAudible();
		// Heard only while the user wants it playing and no seek is on its way: a viewer runs its first frame
		// to get a picture, and a reopen plays from the start until its resume seek lands, and neither may make
		// a sound (a canvas of tiles would blip as it loads).
		const bool bOwnSoundHeard = bAudible && bWantsPlaying && PendingResumeTicks == 0 && !WantedTimeTicks.IsSet() && !bSwapping;
		Sound->Tick(bOwnSoundHeard);

		// The source's sound, while the picture is its TMV. A maximized viewer opens it straight away, muted
		// or not: it is how the viewer learns the clip has sound (for the mute toggle), and it makes unmuting
		// instant. A tile opens one only to play with sound on, and a compare's follower never does.
		if (!bPlayingTmv || bSwapping)
		{
			if (!bSwapping)
			{
				Companion.Reset();
			}
		}
		else if (State == EUnrealCanvasMediaPreviewState::Ready && SourceHasSound.Get(true) && !bRetrySoundOnPlay
			&& !IsFollowingLeader() && GEngine != nullptr && GEngine->UseSound() && (bShowTransport || (bAudible && bWantsPlaying)))
		{
			if (!Companion.IsValid())
			{
				// The player that opened the source plays its sound too. A viewer that opened straight on a
				// cached TMV has not met one, and tries them in the source's order.
				Companion = MakeUnique<FUnrealCanvasSoundCompanion>();
				Companion->Open(FilePath, SourcePlayerName.IsNone() ? PlayerCandidatesFor(FilePath) : TArray<FName>{SourcePlayerName});
			}
		}
		if (Companion.IsValid() && bSwapping)
		{
			// Mid-swap only the restore drives the picture, but a pause stops the sound now.
			Companion->TickSound(bAudible);
			if (!bSwapRestorePlaying)
			{
				Companion->Pause();
			}
		}
		else if (Companion.IsValid())
		{
			Companion->Tick(*Player, bWantsPlaying, bAudible, GetFrameRate(), CurrentTicks());
			if (!Companion->MayHaveSound())
			{
				// No sound track is no sound. A player that failed may do better, so the next play opens
				// another, and the clip keeps its toggle.
				if (Companion->FoundNoSoundTrack())
				{
					SourceHasSound = false;
				}
				else
				{
					bRetrySoundOnPlay = true;
				}
				Companion.Reset();
			}
			else if (Companion->HasSoundTrack())
			{
				SourceHasSound = true;
			}
		}

		// Test aid (UnrealCanvas.Media.SoundEnvelope 1): each sound onset against the picture's time, which is how
		// the sync is measured on a clip with a beep every second.
		// Only what is heard, and only once it has been heard quiet: the envelope is measured before the volume
		// and holds its last value when a sound stops, so a sound coming back would read as an onset.
		const bool bCompanionHeard = Companion.IsValid() && bAudible && bWantsPlaying;
		const float Envelope = FMath::Max(bOwnSoundHeard ? Sound->GetEnvelope() : 0.f,
			bCompanionHeard ? Companion->GetEnvelope() : 0.f);
		if (!bOwnSoundHeard && !bCompanionHeard)
		{
			bSoundOnset = true;
		}
		else if (!bSoundOnset && Envelope > 0.05f)
		{
			bSoundOnset = true;
			UE_LOGF(LogUnrealCanvasViewers, Log, "Unreal Canvas media: sound onset with the picture at %.3fs (%ls)%ls",
				Player->GetTime().GetTotalSeconds(), *FPaths::GetCleanFilename(PlayFile),
				Companion.IsValid() ? *FString::Printf(TEXT(", sound at %.3fs"), Companion->GetSoundTime().GetTotalSeconds()) : TEXT(""));
		}
		else if (bSoundOnset && Envelope < 0.01f)
		{
			bSoundOnset = false;
		}
	}

	// The viewer this one replaced is destroyed after this one is built, so its picture is parked by the
	// time this ticks for the first time -- which is before it paints.
	if (!bLookedForParked)
	{
		AdoptParkedPicture();
	}

	// A player that accepted the file can still turn it down: loudly (HasError), by opening with no video
	// track it can decode (WebMMedia opens the audio of an H.264 mkv), or by never producing a frame. Each
	// hands the file to the next candidate. A swap to a TMV is checked the same way.
	if (bPlayingTmv && !bSwapping && State == EUnrealCanvasMediaPreviewState::Ready && Player->HasError())
	{
		// A TMV can open fine and fail later. The source still plays, back where this was.
		SwapRestoreTicks = CurrentTicks();
		bSwapRestorePlaying = bWantsPlaying;
		bSwapping = true;
		if (!FallBackToSource())
		{
			Teardown(EUnrealCanvasMediaPreviewState::Failed);
		}
		return;
	}
	const bool bOpenedNoVideo = Player->IsReady() && Player->GetNumTracks(EMediaPlayerTrack::Video) == 0;
	const bool bRefused = Player->HasError()
		|| FPlatformTime::Seconds() > OpenDeadline
		// A TMV always has a picture, and a video with another player to try does not settle for none.
		|| (bOpenedNoVideo && (bPlayingTmv || (bExpectsPicture && NextCandidate < PlayerCandidates.Num())));
	if ((State == EUnrealCanvasMediaPreviewState::Opening || bSwapping) && bRefused)
	{
		if (!OpenWithNextPlayer() && !(bPlayingTmv && FallBackToSource()))
		{
			UE_LOGF(LogUnrealCanvasViewers, Warning, "Unreal Canvas media: no player produced a picture from '%ls' within %.0fs (sound %ls)",
				*FilePath, UnrealCanvasMediaPreviewDefs::OpenTimeoutSeconds, Sound.IsValid() && Sound->IsAttached() ? TEXT("on") : TEXT("off"));
			Teardown(EUnrealCanvasMediaPreviewState::Failed);
		}
		return;
	}

	if (Player->GetDuration().GetTicks() > 0)
	{
		KnownDurationTicks = Player->GetDuration().GetTicks();
	}

	// The swapped-to file is open: put the time and play state back. Its own video track and duration say
	// so; `bHasPicture` is still latched from the file before.
	if (bSwapping && SwapRestoreTicks >= 0 && Player->IsReady()
		&& Player->GetNumTracks(EMediaPlayerTrack::Video) > 0 && Player->GetDuration().GetTicks() > 0)
	{
		const int64 Ticks = SwapRestoreTicks;
		SwapRestoreTicks = -1;
		bSwapping = false;
		bWantsPlaying = bSwapRestorePlaying;
		RequestTimeTicks(Ticks);
		if (bWantsPlaying)
		{
			Player->Play();
		}
		else
		{
			Player->Pause();
		}
		UE_LOGF(LogUnrealCanvasViewers, Log, "Unreal Canvas media: now plays '%ls' with %ls, back at %.3fs",
			*FPaths::GetCleanFilename(PlayFile), *Player->GetPlayerName().ToString(), FTimespan(Ticks).GetTotalSeconds());
	}

	// The player that opened the source, whichever way it came up. A transcode reads the source with it,
	// since UE's own pick can be a player that refuses the file.
	if (!bPlayingTmv && !bSwapping && SourcePlayerName.IsNone() && Player->IsReady())
	{
		SourcePlayerName = Player->GetPlayerName();
	}

	// A real decoded frame. A fresh UMediaTexture is a 2x2 placeholder in its clear colour until its first
	// sample (MediaTextureResource.cpp), so a non-empty test drew that as a black square on every open and
	// let the tick park the player on it. Same test as SUnrealCanvasHolePunchMedia.
	const float SurfaceWidth = Texture->GetSurfaceWidth();
	const float SurfaceHeight = Texture->GetSurfaceHeight();
	const bool bHasPixels = SurfaceWidth > 2.f && SurfaceHeight > 2.f;

	// Whether there is a picture is a question about TRACKS, not about the texture.
	//
	// The obvious test -- a texture with a non-empty surface -- is wrong, and wrong in the direction
	// that hides itself: a `UMediaTexture` is a real resource as soon as its player opens anything, so
	// it measures non-empty for a sine-wave `.wav` exactly as it does for a film. Latching on it made
	// every audio file report itself as a video with an invisible picture, which on screen is a black
	// rectangle where the transport should be -- the precise regression this widget's split exists to
	// avoid, arrived at from the other direction. (`UnrealCanvas.ProbeMedia` is what caught it; the raw
	// column said `video=0` next to a widget saying `picture=yes`.)
	//
	// Latched rather than re-read for the reason the member's comment gives -- a track list can go
	// momentarily empty on a switch -- and asked every tick until it answers, because before the media
	// is open `GetNumTracks` says zero about everything.
	if (Player->GetNumTracks(EMediaPlayerTrack::Video) > 0)
	{
		bHasPicture = true;
	}

	// Whether the source has sound, from its own player once it has shown something.
	if (!bPlayingTmv && !bSwapping && !SourceHasSound.IsSet() && State == EUnrealCanvasMediaPreviewState::Ready)
	{
		SourceHasSound = Player->GetNumTracks(EMediaPlayerTrack::Audio) > 0;
	}

	if (HeldTexture.IsValid())
	{
		// Drawn until this file shows the remembered moment: open, the resume issued and landed, and one more
		// tick for the texture to take the landed frame. Capped, so a file that never gets there still shows.
		const bool bLanded = State == EUnrealCanvasMediaPreviewState::Ready && bHasPixels && bHasPicture
			&& PendingResumeTicks == 0 && !WantedTimeTicks.IsSet() && !bSwapping;
		HeldTicksSinceLanded = bLanded ? HeldTicksSinceLanded + 1 : -1;
		if (HeldTicksSinceLanded >= 1 || FPlatformTime::Seconds() - HeldSince > UnrealCanvasMediaPreviewDefs::ParkedPictureSeconds)
		{
			ReleaseHeld();
		}
	}

	if (bHasPixels && bHasPicture && !HeldTexture.IsValid())
	{
		// Re-pointed every tick because a media texture can be recreated underneath us -- on a track
		// switch, a resolution change, a device reset -- and a brush still aimed at the old resource
		// draws nothing with no error anywhere.
		if (Brush.GetResourceObject() != Texture.Get())
		{
			Brush.SetResourceObject(Texture.Get());
		}

		const FVector2f SurfaceSize(static_cast<float>(SurfaceWidth), static_cast<float>(SurfaceHeight));
		if (Brush.ImageSize != SurfaceSize)
		{
			// Feeds the SScaleBox: without a real image size the aspect ratio is whatever the brush was
			// default-constructed with, and every video would be drawn square.
			Brush.ImageSize = SurfaceSize;
		}
	}

	// What "open" means. Video: a real frame has arrived (`bHasPixels`), so Ready, the picture and the
	// parking below all wait for something worth showing. Audio: no video track and a length the player
	// will state. A file the extension calls video gets that second reading only after a grace period:
	// Electra states an .mkv's duration before it publishes the track list, and reading that as audio
	// paused the player before it decoded a frame, so an H.264 mkv came up as an audio transport. An
	// audio-only mp4 (which providers really do return) still lands on the transport, a moment later.
	const bool bNoVideoTrack =
		Player->GetNumTracks(EMediaPlayerTrack::Video) == 0 && Player->GetDuration().GetTicks() > 0;
	if (!bNoVideoTrack)
	{
		NoVideoTrackSince = -1.0;
	}
	else if (NoVideoTrackSince < 0.0)
	{
		NoVideoTrackSince = FPlatformTime::Seconds();
	}
	const bool bAudioOnly = bNoVideoTrack
		&& (!bExpectsPicture
			|| FPlatformTime::Seconds() - NoVideoTrackSince >= UnrealCanvasMediaPreviewDefs::NoVideoTrackGraceSeconds);
	const bool bPlayable = bHasPixels || bAudioOnly;

	if (bPlayable)
	{
		if (State == EUnrealCanvasMediaPreviewState::Opening)
		{
			State = EUnrealCanvasMediaPreviewState::Ready;
		}

		// A restored position becomes a real request once the player states the duration it is clamped
		// against, which can be a few ticks after the first frame, so it is kept until then rather than
		// dropped. Issued through the same path as a scrub -- including the reconcile -- because a resume
		// into a fresh player is if anything *more* likely to be refused than a scrub into a warm one.
		if (!bSwapping && PendingResumeTicks > 0 && RequestTimeTicks(PendingResumeTicks))
		{
			PendingResumeTicks = 0;
		}

		// Intent is enforced every tick rather than parked once, and the difference is not stylistic.
		//
		// The poster frame has to be a real decoded frame -- frames only arrive while the player runs --
		// so a tile necessarily starts playing and must then be stopped. Every version of that as a
		// *one-shot* failed, in a way that looked like a codec bug: `Pause()` is accepted while the media
		// is still opening and then undone when the open completes, so whether a tile ended up parked
		// depended on when its texture learned its dimensions, which differs by container. Observed live
		// on one canvas: two mp4 tiles autoplayed and looped forever while a webm beside them parked
		// correctly, from identical code. Latching on the attempt made it unrecoverable; latching on the
		// outcome (`bParked = !IsPlaying()`) still lost, because the player can report stopped and resume
		// a tick later.
		//
		// So there is no latch. `bWantsPlaying` is what the widget was *asked* for -- autoplay, or a
		// click -- and the tick reconciles the player to it. Nothing can win a race against a condition
		// that is re-checked forever, and the disagreement is now visible instead of silent: the report
		// publishes intent beside reality, so "this decoder ignores Pause" and "something keeps calling
		// Play" stop looking identical from outside.
		if (!bWantsPlaying && Player->IsPlaying())
		{
			Player->Pause();
		}

		// The same reconcile, for the playhead — and it needs a *different* call than the one `ScrubTo`
		// makes, which is the whole point of doing it here.
		//
		// `UMediaPlayer::Scrub` parks a target in `SetNextSeek` whenever `IsSeeking()` is true, and
		// `ExecuteNextSeek` only runs it once `IsSeeking()` is false again. So while the facade holds a
		// seek target that no arriving sample will clear — which is what the end of a clip produces, and
		// what the clamp in `ScrubTo` exists to avoid — every later `Scrub` is a no-op that returns true.
		// Re-issuing `Scrub` would inherit exactly that and fix nothing. `Seek` is the escape: it resets
		// the deferred target, bumps the sequence index and flushes unconditionally (MediaPlayerFacade.cpp,
		// `Seek`), so the position asked for is a position where samples exist again.
		//
		// Bounded on both ends, because both unbounded forms are worse than the bug it closes — see
		// `ScrubRetrySeconds` for why not every tick, and `ScrubSettleSeconds` for why it expires.
		if (!bSwapping && WantedTimeTicks.IsSet() && CVarScrubReconcile.GetValueOnGameThread())
		{
			const double NowSeconds = FPlatformTime::Seconds();
			const int64 WantTicks = *WantedTimeTicks;
			const int64 NowTicks = Player->GetTime().GetTicks();

			// A position that moves at all is a pipeline that is working on the request, so the clock that
			// decides whether to intervene starts again from here. This is the guard that keeps the
			// re-ask below off every healthy seek: a decoder delivering samples is never still, and one
			// that has genuinely lost the seek is frozen on the frame it was already showing.
			if (NowTicks != WantedTimeLastSeenTicks)
			{
				WantedTimeLastSeenTicks = NowTicks;
				WantedTimeNextRetry = NowSeconds + UnrealCanvasMediaPreviewDefs::ScrubRetrySeconds;
			}

			// Two ways to have arrived: the playhead is on the wanted frame, or playback has carried it
			// past — which means the seek landed and the clip moved on, not that it was ignored.
			const int64 ArriveTolerance =
				FMath::Max(FrameTicks(), UnrealCanvasMediaPreviewDefs::ScrubArriveFloorTicks);
			const bool bArrived = FMath::Abs(NowTicks - WantTicks) <= ArriveTolerance
				|| (Player->IsPlaying() && NowTicks >= WantTicks);

			if (bArrived || NowSeconds > WantedTimeDeadline)
			{
				if (!bArrived)
				{
					// The one outcome that is worth a line at default verbosity: the user asked for a
					// position, waited, and did not get it. Without this the give-up is indistinguishable
					// from a scrub that was never issued, which is the report that started all of this.
					UE_LOGF(LogUnrealCanvasViewers, Log,
						"Unreal Canvas media: scrub to %.3fs never landed (player is at %.3fs) after %.1fs",
						FTimespan(WantTicks).GetTotalSeconds(), FTimespan(NowTicks).GetTotalSeconds(),
						UnrealCanvasMediaPreviewDefs::ScrubSettleSeconds);
				}

				WantedTimeTicks.Reset();
			}
			else if (!bScrubbing && NowSeconds >= WantedTimeNextRetry)
			{
				// Never while the pointer is down: a drag is still choosing a position, and coalescing the
				// intermediate ones is what `Scrub` is for. Hard-seeking through a drag would fight it.
				WantedTimeNextRetry = NowSeconds + UnrealCanvasMediaPreviewDefs::ScrubRetrySeconds;
				// At `Log`, not `Verbose`: by construction this only fires when a scrub has been outstanding
				// against a playhead that has not moved a tick for two whole seconds, which is worth knowing
				// happened at all. If it ever shows up on ordinary scrubs, the freeze guard above is wrong.
				UE_LOGF(LogUnrealCanvasViewers, Log,
					"Unreal Canvas media: re-asking for %.3fs (frozen at %.3fs for %.1fs)",
					FTimespan(WantTicks).GetTotalSeconds(), FTimespan(NowTicks).GetTotalSeconds(),
					UnrealCanvasMediaPreviewDefs::ScrubRetrySeconds);
				Player->Seek(FTimespan(WantTicks));
			}
		}

		// Every tick rather than on the events that change it, because the playhead has no event: it moves
		// because time passes. A map assign per visible clip per frame, against a budget that caps how
		// many of those there can be.
		RecordPlayback();

		// Measured only while the picture should be moving on its own: not while it waits for its sound, reopens
		// on a TMV or lands a seek.
		if (!FrameMeter.IsValid())
		{
			FrameMeter = MakeUnique<FUnrealCanvasFrameMeter>();
		}
		const bool bPictureMoving = bWantsPlaying && State == EUnrealCanvasMediaPreviewState::Ready && !bSwapping
			&& PendingResumeTicks == 0 && !WantedTimeTicks.IsSet() && Player->IsPlaying() && !IsHeldForSound();
		const float MeterFps = GetFrameRate();
		if (FrameMeter->Tick(Player->GetTime().GetTicks(), bPictureMoving, MeterFps > 0.f ? 1.0 / MeterFps : 0.0))
		{
			UE_LOGF(LogUnrealCanvasViewers, Verbose, "Unreal Canvas media: hitch, %.0f ms without a new picture at %.3fs, %d frame(s) skipped, over %d editor ticks (longest %.0f ms) (%ls)",
				FrameMeter->GetLastGapSeconds() * 1000.0, Player->GetTime().GetTotalSeconds(), FrameMeter->GetLastSkipped(),
				FrameMeter->GetLastGapTicks(), FrameMeter->GetLastGapLongestTickSeconds() * 1000.0, *FPaths::GetCleanFilename(PlayFile));
		}

		if (State == EUnrealCanvasMediaPreviewState::Ready && !bSwapping)
		{
			TickSeekProbe();

			// The source's TMV finished while this played the source: move over, keeping the moment.
			if (!bPlayingTmv && !bTmvBroken && FUnrealCanvasTmvCache::GetState(FilePath) == FUnrealCanvasTmvCache::EState::Ready)
			{
				SwapToTmv();
			}
		}
	}
}

bool SUnrealCanvasMediaPreview::NeedsFollowSeek(const bool bLeaderPlaying, const int64 LeaderTicks,
	const TOptional<int64>& LastAskedTicks, const int64 OwnTicks, const int64 FrameTicks, const bool bResyncAllowed)
{
	if (!bLeaderPlaying)
	{
		return !LastAskedTicks.IsSet() || FMath::Abs(LeaderTicks - *LastAskedTicks) > FrameTicks / 2;
	}
	// Not tighter than a quarter second while playing: a follower whose source seeks slowly (half a second
	// for an H.264 mkv on Electra) lands that far behind, and a tighter bound resyncs it forever.
	return bResyncAllowed
		&& FMath::Abs(LeaderTicks - OwnTicks) > FMath::Max(3 * FrameTicks, UnrealCanvasMediaPreviewDefs::ScrubArriveFloorTicks);
}

TArray<FName> SUnrealCanvasMediaPreview::PlayerCandidatesFor(const FString& File)
{
	/**
	 * WebMMedia takes VP8/VP9/AV1 with Vorbis/Opus and turns anything else down at open. Electra takes
	 * H.264/AAC too, but on a WebM it can open, report a bitrate and never advance, with no error --
	 * `Playback stopped. Last play position 0.000`, a player with no picture in it. So WebMMedia goes first
	 * and its refusal is what hands the file on. This matters for the whole corpus: a `sequenceRender`
	 * writes its passes as VP9/WebM, and a dropped screen recording is an H.264 .mkv. A TMV is ImgMedia's.
	 */
	TArray<const TCHAR*, TInlineAllocator<2>> Named;
	const FString Extension = FPaths::GetExtension(File, /*bIncludeDot*/ false).ToLower();
	if (Extension == TEXT("webm") || Extension == TEXT("mkv"))
	{
		Named = {TEXT("WebMMedia"), TEXT("ElectraPlayer")};
	}
	else if (FUnrealCanvasTmvCache::IsTmv(File))
	{
		Named = {TEXT("ImgMedia")};
	}

	TArray<FName> Candidates;
	const IMediaModule* MediaModule = FModuleManager::GetModulePtr<IMediaModule>(TEXT("Media"));
	for (const TCHAR* Name : Named)
	{
		if (MediaModule && MediaModule->GetPlayerFactory(FName(Name)))
		{
			Candidates.Add(FName(Name));
		}
	}
	Candidates.Add(NAME_None);
	return Candidates;
}

namespace UnrealCanvasMediaPreviewOpen
{
	/** A TMV plays through ImgMedia, whose default cache fills about 1 GB with frames, three quarters of them ahead
	 *  of the playhead. At 4K that stutters. Its look-ahead cache (the smart cache a Media Plate uses) keeps only a
	 *  short window ahead, and plays smoothly. */
	static TAutoConsoleVariable<float> CVarTmvLookAhead(
		TEXT("UnrealCanvas.Media.TmvLookAhead"), 0.2f,
		TEXT("Seconds of frames ImgMedia keeps decoded ahead of a playing TMV (its look-ahead cache, as a Media Plate uses). ")
		TEXT("0 uses ImgMedia's memory-sized cache instead. Read when a TMV opens."));

	/** Opens File in Player, a TMV with the look-ahead cache. */
	static bool Open(UMediaPlayer& Player, const FString& File)
	{
		const float LookAhead = CVarTmvLookAhead.GetValueOnGameThread();
		if (!FUnrealCanvasTmvCache::IsTmv(File) || LookAhead <= 0.f)
		{
			return Player.OpenFile(File);
		}
		UFileMediaSource* Source = NewObject<UFileMediaSource>(GetTransientPackage(), NAME_None, RF_Transient);
		Source->SetFilePath(File);
		FMediaPlayerOptions Options;
		Options.InternalCustomOptions.Emplace(MediaPlayerOptionValues::ImgMediaSmartCacheEnabled(), FVariant(true));
		Options.InternalCustomOptions.Emplace(MediaPlayerOptionValues::ImgMediaSmartCacheTimeToLookAhead(), FVariant(LookAhead));
		return Player.OpenSourceWithOptions(Source, Options);
	}
}

bool SUnrealCanvasMediaPreview::OpenWithNextPlayer()
{
	while (NextCandidate < PlayerCandidates.Num())
	{
		const FName Candidate = PlayerCandidates[NextCandidate++];
		const FString Label = Candidate.IsNone() ? FString(TEXT("UE's choice")) : Candidate.ToString();

		// Close first: a player that opened and then failed still holds the file. A swap keeps the picture:
		// the texture holds the last frame until the new file's first one.
		Player->Close();
		if (!bSwapping)
		{
			bHasPicture = false;
		}

		// A swap to a paused moment opens paused, so the frame on screen -- the same moment -- stays up until
		// the restore lands, instead of the new file running from its first frame meanwhile.
		Player->PlayOnOpen = !bSwapping || bSwapRestorePlaying;
		Player->SetDesiredPlayerName(Candidate);
		if (!UnrealCanvasMediaPreviewOpen::Open(*Player, PlayFile))
		{
			UE_LOGF(LogUnrealCanvasViewers, Log, "Unreal Canvas media: %ls declined '%ls'", *Label, *PlayFile);
			continue;
		}

		Player->SetLooping(bLooping);
		NoVideoTrackSince = -1.0;
		OpenDeadline = FPlatformTime::Seconds() + UnrealCanvasMediaPreviewDefs::OpenTimeoutSeconds;
		UE_LOGF(LogUnrealCanvasViewers, Log, "Unreal Canvas media: opening '%ls' with %ls", *FPaths::GetCleanFilename(PlayFile), *Label);
		return true;
	}
	return false;
}

void SUnrealCanvasMediaPreview::SwapToTmv()
{
	const FString Tmv = FUnrealCanvasTmvCache::FindReady(FilePath);
	if (Tmv.IsEmpty() || !Player.IsValid())
	{
		return;
	}

	SwapRestoreTicks = CurrentTicks();
	bSwapRestorePlaying = bWantsPlaying;
	bSwapping = true;
	bPlayingTmv = true;
	PlayFile = Tmv;
	// Re-asked by the restore, against the TMV.
	WantedTimeTicks.Reset();
	SeekProbeStart = 0.0;
	UE_LOGF(LogUnrealCanvasViewers, Log, "Unreal Canvas media: swapping '%ls' to its TMV at %.3fs",
		*FPaths::GetCleanFilename(FilePath), FTimespan(SwapRestoreTicks).GetTotalSeconds());

	// The TMV has no sound. The source player keeps playing for it, and the TMV opens in a new player.
	if (IsAudible() && SourceHasSound.Get(false))
	{
		Companion = MakeUnique<FUnrealCanvasSoundCompanion>();
		Companion->Adopt(MoveTemp(Player), MoveTemp(Sound));
		Player.Reset(NewObject<UMediaPlayer>(GetTransientPackage(), NAME_None, RF_Transient));
		Texture->SetMediaPlayer(Player.Get());
		Sound = MakeUnique<FUnrealCanvasMediaSound>();
		Sound->Attach(Player.Get());
	}

	PlayerCandidates = PlayerCandidatesFor(PlayFile);
	NextCandidate = 0;
	if (!OpenWithNextPlayer() && !FallBackToSource())
	{
		Teardown(EUnrealCanvasMediaPreviewState::Failed);
	}
}

bool SUnrealCanvasMediaPreview::FallBackToSource()
{
	UE_LOGF(LogUnrealCanvasViewers, Warning, "Unreal Canvas media: '%ls' would not open, back to '%ls'", *PlayFile, *FilePath);
	Companion.Reset();
	FUnrealCanvasTmvCache::Invalidate(FilePath);
	bTmvBroken = true;
	bPlayingTmv = false;
	PlayFile = FilePath;
	// A restore still pending from the swap applies to the source instead.
	bSwapping = SwapRestoreTicks >= 0;

	PlayerCandidates = PlayerCandidatesFor(PlayFile);
	NextCandidate = 0;
	if (OpenWithNextPlayer())
	{
		return true;
	}
	bSwapping = false;
	return false;
}

int64 SUnrealCanvasMediaPreview::CurrentTicks() const
{
	if (bSwapping && SwapRestoreTicks >= 0)
	{
		return SwapRestoreTicks;
	}
	if (WantedTimeTicks.IsSet())
	{
		return *WantedTimeTicks;
	}
	if (!bWantsPlaying && ParkedTicks.IsSet())
	{
		return *ParkedTicks;
	}
	return Player.IsValid() ? Player->GetTime().GetTicks() : 0;
}

void SUnrealCanvasMediaPreview::StartSeekProbe(double TargetSeconds)
{
	// Nothing to judge on a TMV, which is what a slow verdict would ask for.
	if (bSeekVerdict || bPlayingTmv || !Player.IsValid() || TargetSeconds < 0.0)
	{
		return;
	}

	const double Now = FPlatformTime::Seconds();
	if (SeekProbeStart > 0.0)
	{
		// Superseded before it landed, as in a drag. What it tells us is only that it took at least this
		// long, which matters once that is slow.
		const double Waited = Now - SeekProbeStart;
		SeekProbeStart = 0.0;
		if (Waited >= UnrealCanvasMediaPreviewDefs::SlowSeekSeconds)
		{
			RecordSeekSample(Waited);
			if (bSeekVerdict)
			{
				return;
			}
		}
	}

	// A seek to where the player already is would read as instant.
	const double FrameSeconds = FTimespan(FrameTicks()).GetTotalSeconds();
	if (FMath::Abs(Player->GetTime().GetTotalSeconds() - TargetSeconds) <= FrameSeconds)
	{
		return;
	}

	SeekProbeStart = Now;
	SeekProbeTargetSeconds = TargetSeconds;
}

void SUnrealCanvasMediaPreview::TickSeekProbe()
{
	if (SeekProbeStart <= 0.0 || !Player.IsValid())
	{
		return;
	}

	// A paused player's clock stays put until the seek lands, then jumps to the frame it presents.
	const double Waited = FPlatformTime::Seconds() - SeekProbeStart;
	const double FrameSeconds = FTimespan(FrameTicks()).GetTotalSeconds();
	const bool bLanded = FMath::Abs(Player->GetTime().GetTotalSeconds() - SeekProbeTargetSeconds) <= FrameSeconds;
	if (bLanded || Waited >= UnrealCanvasMediaPreviewDefs::SeekProbeTimeoutSeconds)
	{
		SeekProbeStart = 0.0;
		RecordSeekSample(Waited);
	}
}

void SUnrealCanvasMediaPreview::RecordSeekSample(double Seconds)
{
	SeekSamples.Add(Seconds);
	const double Median = MedianSeekSeconds();
	UE_LOGF(LogUnrealCanvasViewers, Log, "Unreal Canvas media: seek took %.0f ms (median %.0f ms over %d): %ls",
		Seconds * 1000.0, Median * 1000.0, SeekSamples.Num(), *FPaths::GetCleanFilename(FilePath));

	const double Slow = UnrealCanvasMediaPreviewDefs::SlowSeekSeconds;
	if (Seconds >= 2.0 * Slow || (SeekSamples.Num() >= 2 && Median >= Slow))
	{
		bSeekVerdict = true;
		UE_LOGF(LogUnrealCanvasViewers, Log, "Unreal Canvas media: seeking '%ls' is slow, making a TMV", *FPaths::GetCleanFilename(FilePath));
		FUnrealCanvasTmvCache::Request(FilePath, SourcePlayerName);
	}
	else if (SeekSamples.Num() >= UnrealCanvasMediaPreviewDefs::FastSeekSamples && Median < Slow)
	{
		bSeekVerdict = true;
		UE_LOGF(LogUnrealCanvasViewers, Log, "Unreal Canvas media: seeking '%ls' is fast enough, no TMV", *FPaths::GetCleanFilename(FilePath));
	}
}

double SUnrealCanvasMediaPreview::MedianSeekSeconds() const
{
	if (SeekSamples.IsEmpty())
	{
		return 0.0;
	}
	TArray<double> Sorted = SeekSamples;
	Sorted.Sort();
	const int32 Mid = Sorted.Num() / 2;
	return (Sorted.Num() % 2) ? Sorted[Mid] : 0.5 * (Sorted[Mid - 1] + Sorted[Mid]);
}

bool SUnrealCanvasMediaPreview::IsPlaying() const
{
	return Player.IsValid() && Player->IsPlaying();
}

float SUnrealCanvasMediaPreview::GetProgress() const
{
	if (!Player.IsValid())
	{
		return 0.f;
	}

	const int64 DurationTicks = bSwapping ? KnownDurationTicks : Player->GetDuration().GetTicks();
	if (DurationTicks <= 0)
	{
		return 0.f;
	}

	const int64 Ticks = bSwapping ? CurrentTicks() : Player->GetTime().GetTicks();
	return FMath::Clamp(static_cast<float>(Ticks) / static_cast<float>(DurationTicks), 0.f, 1.f);
}

FUnrealCanvasPlaybackTransport SUnrealCanvasMediaPreview::GetTransport() const
{
	FUnrealCanvasPlaybackTransport Out;

	if (!Player.IsValid() || State != EUnrealCanvasMediaPreviewState::Ready)
	{
		return Out;
	}

	Out.DurationTicks = bSwapping ? KnownDurationTicks : Player->GetDuration().GetTicks();

	// Intent in preference to reality, on both fields, for the same reason `RecordPlayback` prefers it:
	// between a scrub and its arrival the player is somewhere the user never asked for, and a follower
	// handed that would be dragged to an intermediate frame and then to the real one -- visibly, twice.
	Out.Ticks = CurrentTicks();
	// Except a picture held for its sound to start: it is not moving yet, and a follower started with it
	// would run ahead and be pulled back.
	Out.bPlaying = bSwapping ? bSwapRestorePlaying : (bWantsPlaying && !IsHeldForSound());

	return Out;
}

bool SUnrealCanvasMediaPreview::AdoptTransport(const FUnrealCanvasPlaybackTransport& Transport)
{
	LastAdoptedAt = FPlatformTime::Seconds();

	if (!Transport.IsValid() || !Player.IsValid() || State != EUnrealCanvasMediaPreviewState::Ready)
	{
		return false;
	}

	// Play state first, position second. A viewer told to resume and then seeked starts from where it
	// was asked to be; the other order plays a few frames from the stale position first.
	if (Transport.bPlaying != bWantsPlaying)
	{
		const int64 StoppedAt = CurrentTicks();
		bWantsPlaying = Transport.bPlaying;

		if (bWantsPlaying)
		{
			Player->Play();
		}
		else
		{
			ParkedTicks = StoppedAt;
			Player->Pause();
		}
	}

	// A follower is not being *driven* by its user -- nobody can even click it, it is hit-test-invisible
	// -- but it is being deliberately positioned, and a viewer that replaces it should land where this
	// one was left rather than at frame zero. Same reason autoplay sets this.
	bDriven = true;

	// To the frame while paused -- two stills a few frames apart is exactly what a compare must not show --
	// and within three frames while playing. The paused test is the leader's intent against what this
	// follower last ASKED for, not against where its decoder landed: measured against the landing, a
	// decoder that delivers the frame after the one asked for (Electra did, 112 ms late) would be asked
	// again every tick for as long as the compare stayed open. Same rules as the punch's wipe.
	const double NowSeconds = FPlatformTime::Seconds();
	if (NeedsFollowSeek(Transport.bPlaying, Transport.Ticks, LastFollowTicks, CurrentTicks(), FrameTicks(),
		NowSeconds >= NextFollowResync))
	{
		// Clamps into the last frame of THIS clip, which is what makes a sync between two takes of
		// different lengths safe: the longer side running past the shorter one's end parks the follower
		// on its final frame instead of wedging it against the end-of-stream boundary.
		if (RequestTimeTicks(Transport.Ticks))
		{
			NextFollowResync = NowSeconds + 1.0;
			LastFollowTicks = Transport.Ticks;
			UE_LOGF(LogUnrealCanvasViewers, Log, "Unreal Canvas media: '%ls' follows to %.3fs (%ls)", *FPaths::GetCleanFilename(FilePath),
				FTimespan(Transport.Ticks).GetTotalSeconds(), Transport.bPlaying ? TEXT("playing") : TEXT("paused"));
			// A paused follow is the user moving the frame through the leader, so it is timed like a step: a
			// follower that seeks slowly gets its TMV too, instead of lagging behind every step.
			if (!Transport.bPlaying && WantedTimeTicks.IsSet())
			{
				StartSeekProbe(FTimespan(*WantedTimeTicks).GetTotalSeconds());
			}
		}
	}
	if (Transport.bPlaying)
	{
		// Asked again from scratch when the leader stops, wherever that is.
		LastFollowTicks.Reset();
	}

	return true;
}

void SUnrealCanvasMediaPreview::TogglePlay()
{
	if (!Player.IsValid())
	{
		EnsureOpen();
		return;
	}

	// Clicking play or pause is the user driving this video, so this viewer now speaks for it.
	bDriven = true;

	// Reopening on its TMV: the restore puts this play state back, and it is what the transport shows.
	if (bSwapping)
	{
		bSwapRestorePlaying = !bSwapRestorePlaying;
		if (bSwapRestorePlaying)
		{
			bRetrySoundOnPlay = false;
			TakeOverPlayback();
		}
		return;
	}

	// Intent flips first, then the player is told. The order matters: the tick reconciles the player to
	// this flag, so setting it second would let one tick between the two undo the click -- which is
	// exactly the "the first click on a freshly opened video does nothing" report.
	const int64 StoppedAt = CurrentTicks();
	// A picture held for its sound to start is playing, as far as the user is concerned.
	bWantsPlaying = !(Player->IsPlaying() || IsHeldForSound());

	if (!bWantsPlaying)
	{
		ParkedTicks = StoppedAt;
		Player->Pause();
	}
	else
	{
		// A player parked at the very end will not restart from there, and "click play, nothing
		// happens" is the report that follows. Rewinding first makes the button always mean something.
		const FTimespan Duration = Player->GetDuration();
		if (Duration.GetTicks() > 0 && Player->GetTime() >= Duration)
		{
			Player->Rewind();
			// A rewind is "start again from the beginning", so any playhead position still being asked for
			// is stale by definition -- left set, the tick reconcile would haul the clip straight back.
			WantedTimeTicks.Reset();
		}

		// With a companion, the sound starts first and the picture joins it (FUnrealCanvasSoundCompanion).
		if (!SoundLeads())
		{
			Player->Play();
		}
		bRetrySoundOnPlay = false;
		TakeOverPlayback();
	}

	// Playing raises this widget's rank, so re-ask: the slot it already holds is fine, but the point
	// is to record the new priority before some hovered neighbour tries to take it.
	const TSharedRef<IUnrealCanvasLiveMediaClient> Self = StaticCastSharedRef<IUnrealCanvasLiveMediaClient>(SharedThis(this));
	FUnrealCanvasLiveMediaBudget::Get().Request(Self);
}

void SUnrealCanvasMediaPreview::ScrubTo(float Fraction)
{
	if (!Player.IsValid())
	{
		return;
	}

	const FTimespan Duration = Player->GetDuration();
	if (Duration.GetTicks() <= 0)
	{
		return;
	}

	// Dragging the band is unambiguously the user driving this video, so this viewer now speaks for it.
	bDriven = true;

	if (RequestTimeTicks(
		static_cast<int64>(FMath::Clamp(Fraction, 0.f, 1.f) * static_cast<double>(Duration.GetTicks())))
		&& WantedTimeTicks.IsSet())
	{
		StartSeekProbe(FTimespan(*WantedTimeTicks).GetTotalSeconds());
	}
}

bool SUnrealCanvasMediaPreview::RequestTimeTicks(int64 TargetTicks)
{
	if (!Player.IsValid())
	{
		return false;
	}

	const FTimespan Duration = Player->GetDuration();
	if (Duration.GetTicks() <= 0)
	{
		return false;
	}

	// The last FRAME, never the boundary after it -- and this is not a rounding nicety, it is the
	// difference between a scrub bar and one that is dead for the rest of the session.
	//
	// `FMediaPlayerFacade` clears `SeekTargetTime` only when a video sample arrives whose sequence index
	// has caught up to the seek's (MediaPlayerFacade.cpp, ProcessVideoSamples). A seek to exactly the
	// duration lands at end-of-stream, where no further sample is ever produced -- so the target is never
	// cleared, `IsSeeking()` stays true forever, and every later `Scrub` takes the `SetNextSeek` branch
	// below, which `ExecuteNextSeek` only ever runs `if (!IsSeeking())`. One drag to the right edge and
	// the band stops responding permanently, which is what "scrubbing near the end hangs" is.
	//
	// One frame back where the track reports a rate, a millisecond otherwise. Either way the target is
	// inside the final frame, which is a position the decoder can actually deliver.
	//
	// The clamp is also what makes a restored position safe against a *different* file: the passes of one
	// render are separate encodes and need not agree on length to the tick, and a resume that asked for a
	// position past the end of the shorter one would land on exactly the end-of-stream wedge described
	// above. Clamping into the last frame turns "near the end of Beauty" into "near the end of Depth"
	// instead of a dead scrub band.
	const int64 DurationTicks = Duration.GetTicks();
	const int64 Target = FMath::Clamp<int64>(
		TargetTicks, 0, FMath::Max<int64>(0, DurationTicks - FrameTicks()));

	// Recorded before it is issued, and re-asked for by `Tick` until the player gets there — a seek is a
	// request the pipeline may refuse, and `Scrub` alone only covers the refusals that resolve promptly.
	// See the member's comment; this is the same intent-not-command shape as `bWantsPlaying`.
	WantedTimeTicks = Target;
	ParkedTicks = Target;
	if (Companion.IsValid())
	{
		Companion->NoteSeek();
	}
	WantedTimeDeadline = FPlatformTime::Seconds() + UnrealCanvasMediaPreviewDefs::ScrubSettleSeconds;
	// The first re-ask waits out the retry interval, so an ordinary seek -- which lands in a tick or two --
	// is serviced by the `Scrub` below and never escalated at all.
	WantedTimeNextRetry = FPlatformTime::Seconds() + UnrealCanvasMediaPreviewDefs::ScrubRetrySeconds;

	// `Scrub`, not `Seek`, and the difference only shows up under a drag -- which is the only way this
	// function is ever called more than once in a row.
	//
	// A drag produces a seek per mouse-move, faster than a decoder can service them. `Seek` issues
	// straight through to the player and clears any deferred target, so a seek arriving while one is
	// still in flight is refused by the player's controls and simply lost -- and since the *last* move
	// of a drag is the one that arrives soonest after its predecessor, the position that gets dropped is
	// precisely the one the user let go on. The tile then sits wherever the drag happened to begin,
	// which reads as "the scrub bar doesn't work" while every individual seek was correct. Caught by the
	// gate: an 84% → 15% drag to 85% landed on 15%, the press position, with every later seek discarded.
	//
	// `UMediaPlayer::Scrub` is the engine's answer to exactly this: while a seek is in flight it records
	// the target as the *next* seek (`FMediaPlayerFacade::SetNextSeek`, executed on the following tick by
	// `ExecuteNextSeek`) instead of dropping it, and a later target overwrites an earlier one. Which is
	// the right semantics for a scrub band -- during a drag nobody wants the intermediate frames, only
	// the frame under the pointer when it stops.
	if (!CVarDropScrubs.GetValueOnGameThread())
	{
		Player->Scrub(FTimespan(Target));
	}
	return true;
}

void SUnrealCanvasMediaPreview::RecordPlayback() const
{
	if (!bDriven || !Player.IsValid() || State != EUnrealCanvasMediaPreviewState::Ready)
	{
		return;
	}

	// The WANTED position in preference to the current one, and this is the whole reason the record is
	// safe to run every tick. Between a scrub and its arrival the player is somewhere in between -- or
	// still on the frame before -- and recording that would publish a position the user never asked for,
	// then hand it to the next viewer. Asking for intent first means a rebuild that interrupts an
	// in-flight seek resumes at the destination rather than at wherever it got interrupted.
	FUnrealCanvasPlaybackStore::Get().Record(ResumeKey,
		FUnrealCanvasPlaybackMark{CurrentTicks(), bSwapping ? bSwapRestorePlaying : bWantsPlaying});
}

int64 SUnrealCanvasMediaPreview::FrameTicks() const
{
	const float FrameRate = Player.IsValid() ? Player->GetVideoTrackFrameRate(INDEX_NONE, INDEX_NONE) : 0.f;
	return FrameRate > 0.f
		? FMath::Max<int64>(ETimespan::TicksPerMillisecond,
			static_cast<int64>(static_cast<double>(ETimespan::TicksPerSecond) / FrameRate))
		: ETimespan::TicksPerMillisecond;
}

bool SUnrealCanvasMediaPreview::IsInScrubBand(const FGeometry& MyGeometry, const FVector2D& ScreenPosition) const
{
	const FVector2D Local = FVector2D(MyGeometry.AbsoluteToLocal(FVector2f(ScreenPosition)));
	const float Height = static_cast<float>(MyGeometry.GetLocalSize().Y);

	// Clamped to a third of the body so a very short tile does not become all scrub band and lose the
	// ability to play at all.
	const float Band = FMath::Min(UnrealCanvasMediaPreviewDefs::ScrubBandHeight, Height / 3.f);
	return Local.Y >= (Height - Band);
}

FReply SUnrealCanvasMediaPreview::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	// Unhandled on purpose when there is nothing to drive: the node underneath still needs to be
	// selectable and draggable by its body, and a viewer that swallows clicks it cannot use would
	// make a failed video tile into a dead patch on the node.
	if (State != EUnrealCanvasMediaPreviewState::Ready)
	{
		return FReply::Unhandled();
	}

	// With a transport, only a click on the picture plays and pauses. A click on the letterbox or the
	// transport row (outside its buttons and track, which take their own clicks) takes keyboard focus
	// instead, so , and . work again after clicking elsewhere, without starting the clip.
	if (bShowTransport && bHasPicture)
	{
		const FVector2f At = MouseEvent.GetScreenSpacePosition();
		const bool bOnPicture = PictureImage.IsValid() && PictureImage->GetTickSpaceGeometry().IsUnderLocation(At);
		const bool bOnTransport = VideoTransport.IsValid() && VideoTransport->GetVisibility().IsVisible()
			&& VideoTransport->GetTickSpaceGeometry().IsUnderLocation(At);
		if (!bOnPicture || bOnTransport)
		{
			return FReply::Handled().SetUserFocus(SharedThis(this), EFocusCause::Mouse);
		}
	}

	// `bHasPicture`, not `bShowScrubBar` alone: the band is a strip along the bottom of a *picture*, and
	// on a pictureless tile it would be an invisible fourteen-pixel trap under the transport bar that
	// scrubbed against the whole row's width -- i.e. against a different scale than the track the user
	// can see. The transport owns seeking there, and it measures its own geometry.
	if (bShowScrubBar && !bShowTransport && bHasPicture && IsInScrubBand(MyGeometry, FVector2D(MouseEvent.GetScreenSpacePosition())))
	{
		bScrubbing = true;
		const FVector2D Local = FVector2D(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()));
		const float Width = static_cast<float>(MyGeometry.GetLocalSize().X);
		ScrubTo(Width > 0.f ? static_cast<float>(Local.X) / Width : 0.f);

		return FReply::Handled().CaptureMouse(SharedThis(this));
	}

	TogglePlay();
	// A surface's video takes focus on a click, so , and . step it.
	return bShowTransport ? FReply::Handled().SetUserFocus(SharedThis(this), EFocusCause::Mouse) : FReply::Handled();
}

FReply SUnrealCanvasMediaPreview::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& KeyEvent)
{
	if (bShowTransport && State == EUnrealCanvasMediaPreviewState::Ready && bHasPicture)
	{
		if (KeyEvent.GetKey() == EKeys::Comma)
		{
			StepFrame(-1);
			return FReply::Handled();
		}
		if (KeyEvent.GetKey() == EKeys::Period)
		{
			StepFrame(1);
			return FReply::Handled();
		}
	}
	return SCompoundWidget::OnKeyDown(MyGeometry, KeyEvent);
}

void SUnrealCanvasMediaPreview::StepFrame(const int32 Delta)
{
	const double Fps = GetFrameRate();
	if (!Player.IsValid() || State != EUnrealCanvasMediaPreviewState::Ready || bSwapping || !UnrealCanvasFrameTime::IsUsableFps(Fps))
	{
		return;
	}

	bDriven = true;
	// Stepping is a paused act, as in the web player.
	if (bWantsPlaying)
	{
		ParkedTicks = CurrentTicks();
		bWantsPlaying = false;
		Player->Pause();
	}

	const double DurationSeconds = FTimespan(KnownDurationTicks).GetTotalSeconds();
	const int32 FrameCount = UnrealCanvasFrameTime::FrameCountFor(DurationSeconds, Fps);
	const int32 Target = UnrealCanvasFrameTime::ClampFrame(
		UnrealCanvasFrameTime::TimeToFrame(FTimespan(CurrentTicks()).GetTotalSeconds(), Fps) + Delta, FrameCount);
	const double Seconds = UnrealCanvasFrameTime::FrameToTime(Target, Fps);
	if (RequestTimeTicks(FTimespan::FromSeconds(Seconds).GetTicks()))
	{
		StartSeekProbe(Seconds);
	}
}

void SUnrealCanvasMediaPreview::TakeOverPlayback()
{
	bYielded = false;
	if (ResumeKey.IsEmpty() || IsFollowingLeader())
	{
		return;
	}
	if (const TArray<SUnrealCanvasMediaPreview*>* Live = UnrealCanvasMediaPreviewLive::ByKey.Find(ResumeKey))
	{
		for (SUnrealCanvasMediaPreview* Other : TArray<SUnrealCanvasMediaPreview*>(*Live))
		{
			if (Other != this && !Other->IsFollowingLeader())
			{
				Other->YieldPlayback();
			}
		}
	}
}

void SUnrealCanvasMediaPreview::YieldPlayback()
{
	if (!Player.IsValid())
	{
		return;
	}
	if (bWantsPlaying)
	{
		ParkedTicks = CurrentTicks();
		bWantsPlaying = false;
	}
	// Mid-swap the restore sets the play state, so it is told too.
	bSwapRestorePlaying = false;
	if (Player->IsPlaying())
	{
		Player->Pause();
	}
	if (Companion.IsValid())
	{
		Companion->Pause();
	}
	// The other viewer speaks for the clip now; this one stops recording over it.
	bDriven = false;
	bYielded = true;
}

bool SUnrealCanvasMediaPreview::IsFollowingLeader() const
{
	return LastAdoptedAt >= 0.0 && FPlatformTime::Seconds() - LastAdoptedAt < 0.5;
}

bool SUnrealCanvasMediaPreview::IsAudible() const
{
	return GEngine != nullptr && GEngine->UseSound() && !UnrealCanvasMediaSound::IsMuted() && !IsFollowingLeader();
}

bool SUnrealCanvasMediaPreview::SoundLeads() const
{
	return Companion.IsValid() && Companion->Leads() && IsAudible();
}

bool SUnrealCanvasMediaPreview::IsHeldForSound() const
{
	return SoundLeads() && Companion->IsHoldingPicture();
}

float SUnrealCanvasMediaPreview::GetFrameRate() const
{
	return Player.IsValid() ? FMath::Max(0.f, Player->GetVideoTrackFrameRate(INDEX_NONE, INDEX_NONE)) : 0.f;
}

EVisibility SUnrealCanvasMediaPreview::GetVideoTransportVisibility() const
{
	if (!bShowTransport || !bHasPicture || (State != EUnrealCanvasMediaPreviewState::Ready && !HeldTexture.IsValid()))
	{
		return EVisibility::Collapsed;
	}
	// A compare's follower keeps the row's space without drawing it. Its picture then fits the same box as
	// the leader's, so the two line up, and it does not cover the leader's row.
	return IsFollowingLeader() ? EVisibility::Hidden : EVisibility::Visible;
}

FText SUnrealCanvasMediaPreview::GetTmvText() const
{
	if (bPlayingTmv)
	{
		return LOCTEXT("TmvPlaying", "TMV");
	}
	float Progress = 0.f;
	switch (FUnrealCanvasTmvCache::GetState(FilePath, &Progress))
	{
	case FUnrealCanvasTmvCache::EState::Encoding:
		return FText::Format(LOCTEXT("TmvEncoding", "TMV {0}%"), FText::AsNumber(FMath::RoundToInt(Progress * 100.f)));
	case FUnrealCanvasTmvCache::EState::Failed:
		return LOCTEXT("TmvRetry", "Retry TMV");
	default:
		return bTmvBroken ? LOCTEXT("TmvRetry", "Retry TMV") : LOCTEXT("TmvMake", "Make TMV");
	}
}

FText SUnrealCanvasMediaPreview::GetTmvTooltip() const
{
	if (bPlayingTmv)
	{
		return LOCTEXT("TmvPlayingTip", "Playing a TMV transcode of this clip: every frame is a keyframe, so stepping and scrubbing are instant.");
	}
	return IsTmvButton()
		? LOCTEXT("TmvMakeTip", "Transcode this clip to TMV in the background, for faster frame stepping and scrubbing. The TMV is far larger than the source.")
		: LOCTEXT("TmvEncodingTip", "Transcoding this clip to TMV in the background. The viewer moves over to it, at the same moment, when it is ready.");
}

bool SUnrealCanvasMediaPreview::IsTmvButton() const
{
	return !bPlayingTmv && FUnrealCanvasTmvCache::GetState(FilePath) != FUnrealCanvasTmvCache::EState::Encoding;
}

FReply SUnrealCanvasMediaPreview::OnMakeTmv()
{
	// Asked for again: a TMV rebuilt after a broken one may swap in.
	bTmvBroken = false;
	bSeekVerdict = true;
	SeekProbeStart = 0.0;
	FUnrealCanvasTmvCache::Request(FilePath, SourcePlayerName, /*bRetryFailed*/ true);
	return FReply::Handled();
}

FReply SUnrealCanvasMediaPreview::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!bScrubbing)
	{
		return FReply::Unhandled();
	}

	const FVector2D Local = FVector2D(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()));
	const float Width = static_cast<float>(MyGeometry.GetLocalSize().X);
	ScrubTo(Width > 0.f ? static_cast<float>(Local.X) / Width : 0.f);

	return FReply::Handled();
}

FReply SUnrealCanvasMediaPreview::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!bScrubbing || MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	bScrubbing = false;
	return FReply::Handled().ReleaseMouseCapture();
}

void SUnrealCanvasMediaPreview::OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	SCompoundWidget::OnMouseEnter(MyGeometry, MouseEvent);

	// Hovering is the cheapest signal that this is the video the user cares about, so it is also the
	// moment to try again for a slot the budget refused earlier.
	if (State == EUnrealCanvasMediaPreviewState::NoSlot)
	{
		EnsureOpen();
	}
}

void SUnrealCanvasMediaPreview::OnMouseLeave(const FPointerEvent& MouseEvent)
{
	SCompoundWidget::OnMouseLeave(MouseEvent);
}

FCursorReply SUnrealCanvasMediaPreview::OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const
{
	if (State != EUnrealCanvasMediaPreviewState::Ready)
	{
		return FCursorReply::Unhandled();
	}

	return FCursorReply::Cursor(EMouseCursor::Hand);
}

int32 SUnrealCanvasMediaPreview::GetLiveMediaPriority() const
{
	int32 Priority = BasePriority + PriorityBonus.Get(0);

	if (IsPlaying())
	{
		Priority += UnrealCanvasMediaPreviewDefs::PlayingBonus;
	}

	if (IsHovered())
	{
		Priority += UnrealCanvasMediaPreviewDefs::HoverBonus;
	}

	return Priority;
}

void SUnrealCanvasMediaPreview::OnLiveMediaRevoked()
{
	// NoSlot rather than Idle: the distinction is the whole reason the state exists. Idle would make
	// the tile retry immediately and take the slot straight back from whoever just won it.
	Teardown(EUnrealCanvasMediaPreviewState::NoSlot);
	NextSlotRetryTime = FPlatformTime::Seconds() + UnrealCanvasMediaPreviewDefs::NoSlotRetrySeconds;
	EnsureStandIn();
}

FUnrealCanvasLiveMediaReport SUnrealCanvasMediaPreview::ReportLiveMedia() const
{
	FUnrealCanvasLiveMediaReport Report;
	// The DISCOVERED family once there is one, because this field is read by gates and by the live-media
	// debug channel, where the interesting question is what the decoder actually turned out to be holding
	// -- an audio-only `.mp4` reporting "video" would make a correct transport look like a broken picture.
	// Before an open there is nothing to discover, so it falls back to what the extension claimed.
	Report.Kind = (State == EUnrealCanvasMediaPreviewState::Ready)
		? (bHasPicture ? TEXT("video") : TEXT("audio"))
		: (bExpectsPicture ? TEXT("video") : TEXT("audio"));
	Report.Source = FPaths::GetCleanFilename(FilePath);
	Report.Node = NodeId;
	Report.State = UnrealCanvasMediaPreviewDefs::StateName(State);
	Report.bPlaying = IsPlaying();
	Report.bIntendedPlaying = bWantsPlaying;
	Report.Rate = Player.IsValid() ? Player->GetRate() : 0.f;
	Report.Progress = GetProgress();

	if (WantedTimeTicks.IsSet() && Player.IsValid())
	{
		const int64 DurationTicks = Player->GetDuration().GetTicks();
		if (DurationTicks > 0)
		{
			Report.IntendedProgress =
				FMath::Clamp(static_cast<float>(*WantedTimeTicks) / static_cast<float>(DurationTicks), 0.f, 1.f);
		}
	}

	return Report;
}

FText SUnrealCanvasMediaPreview::GetStatusText() const
{
	// Wording off the DECLARED family, not the discovered one -- which is the one case where the
	// extension is the better authority. Every state below is a state in which nothing has been
	// successfully opened, so there is no track list to ask; "cannot decode audio" for a file named
	// `.wav` is right even though this widget never got far enough to confirm it had no video track.
	const bool bAudio = !bExpectsPicture;

	switch (State)
	{
	case EUnrealCanvasMediaPreviewState::Opening:
		return bAudio ? LOCTEXT("AudioOpening", "opening audio…") : LOCTEXT("VideoOpening", "opening video…");

	case EUnrealCanvasMediaPreviewState::Failed:
		return bAudio ? LOCTEXT("AudioFailed", "cannot decode audio") : LOCTEXT("VideoFailed", "cannot decode video");

	case EUnrealCanvasMediaPreviewState::Missing:
		return bAudio ? LOCTEXT("AudioMissing", "audio file not found") : LOCTEXT("VideoMissing", "video file not found");

	case EUnrealCanvasMediaPreviewState::NoSlot:
		// Silent when a poster frame is standing in, because then there is nothing wrong to report: the
		// tile is showing the result, exactly as the web's cell does for an unselected container. The
		// caption is for the case with nothing to show, where an empty box would read as a tile that
		// never loaded -- which is how the cap was reported in the first place.
		if (bHasStandIn)
		{
			return FText::GetEmpty();
		}

		// Says the cap, not just that something went wrong -- the number is the actionable part, and it
		// is a cvar away from being different.
		return FText::Format(
			bAudio
				? LOCTEXT("AudioNoSlot", "audio paused ({0} viewer limit)")
				: LOCTEXT("VideoNoSlot", "video paused ({0} viewer limit)"),
			FText::AsNumber(FUnrealCanvasLiveMediaBudget::GetMaxConcurrent()));

	default:
		return FText::GetEmpty();
	}
}

EVisibility SUnrealCanvasMediaPreview::GetImageVisibility() const
{
	return ((State == EUnrealCanvasMediaPreviewState::Ready && bHasPicture) || HeldTexture.IsValid())
		? EVisibility::SelfHitTestInvisible
		: EVisibility::Collapsed;
}

FTimespan SUnrealCanvasMediaPreview::GetDuration() const
{
	return Player.IsValid() ? Player->GetDuration() : FTimespan::Zero();
}

EVisibility SUnrealCanvasMediaPreview::GetTransportVisibility() const
{
	// The complement of the image, exactly. A tile has a picture to click on or it has controls; showing
	// both would put a second, differently-scaled scrub track over the band that video already has, and
	// showing neither is the blank tile this widget's status line exists to prevent.
	return (State == EUnrealCanvasMediaPreviewState::Ready && !bHasPicture)
		? EVisibility::Visible
		: EVisibility::Collapsed;
}

void SUnrealCanvasMediaPreview::EnsureStandIn()
{
	if (bStandInResolved || !StandInFactory || !StandInHost.IsValid())
	{
		return;
	}

	const FUnrealCanvasStandIn StandIn = StandInFactory();

	// Settled means "asking again cannot change the answer", which is not the same as "a widget came
	// back": a result with no recorded still is settled and empty, and must not be re-resolved on the
	// next second's retry. A pending one is the opposite -- the poster frame is being converted
	// server-side, so leaving this false is what gives it a second chance.
	bStandInResolved = !StandIn.bPending;

	if (StandIn.Widget.IsValid())
	{
		StandInHost->SetContent(StandIn.Widget.ToSharedRef());
		bHasStandIn = true;
	}
}

EVisibility SUnrealCanvasMediaPreview::GetStandInVisibility() const
{
	// NoSlot only. `Opening`, `Failed` and `Missing` are all states the caption should own: the first
	// resolves itself in a moment, and the other two are real problems that a poster frame would hide
	// behind a picture of a result the user cannot actually play.
	return bHasStandIn && State == EUnrealCanvasMediaPreviewState::NoSlot
		? EVisibility::HitTestInvisible
		: EVisibility::Collapsed;
}

EVisibility SUnrealCanvasMediaPreview::GetStatusVisibility() const
{
	// Nothing to say over a carried picture: the clip is switching, not opening from nothing.
	return (State == EUnrealCanvasMediaPreviewState::Ready || HeldTexture.IsValid())
		? EVisibility::Collapsed : EVisibility::HitTestInvisible;
}

EVisibility SUnrealCanvasMediaPreview::GetScrubVisibility() const
{
	return (bShowScrubBar && !bShowTransport && bHasPicture && State == EUnrealCanvasMediaPreviewState::Ready)
		? EVisibility::HitTestInvisible
		: EVisibility::Collapsed;
}

TOptional<float> SUnrealCanvasMediaPreview::GetScrubPercent() const
{
	// The bar shows where the playhead was *asked* to be while that is still outstanding, so a drag moves
	// it under the pointer instead of snapping back until the decoder catches up -- which is what an
	// `<input type=range>` does in the web UI, and is why a scrub there never feels like it was ignored.
	//
	// Deliberately not the same answer `GetProgress` gives: that one feeds `ReportLiveMedia`, where a
	// number that meant "asked for" rather than "arrived at" would make a wedged player indistinguishable
	// from a working one to every test that reads it. Decoration may be optimistic; the report may not.
	if (WantedTimeTicks.IsSet() && Player.IsValid())
	{
		const int64 DurationTicks = Player->GetDuration().GetTicks();
		if (DurationTicks > 0)
		{
			return FMath::Clamp(
				static_cast<float>(*WantedTimeTicks) / static_cast<float>(DurationTicks), 0.f, 1.f);
		}
	}

	return GetProgress();
}

float SUnrealCanvasMediaPreview::GetScrubFraction() const
{
	// The optimistic fraction, same as the bar's, so the transport's track and readout move under the
	// pointer during a drag for the same reason the scrub band does.
	return GetScrubPercent().Get(0.f);
}

#undef LOCTEXT_NAMESPACE
