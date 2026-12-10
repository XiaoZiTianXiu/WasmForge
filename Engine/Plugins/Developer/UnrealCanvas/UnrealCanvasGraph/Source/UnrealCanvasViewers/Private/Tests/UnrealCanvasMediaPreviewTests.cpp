// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SUnrealCanvasMediaPreview.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Input/Events.h"
#include "UnrealCanvasTestFlags.h"
#include "UnrealCanvasWidgetProbe.h"
#include "Misc/AutomationTest.h"
#include "UnrealCanvasMediaPreviewFactory.h"
#include "SUnrealCanvasTransportBar.h"
#include "Types/SlateAttributeMetaData.h"
#include "Widgets/Input/SButton.h"

namespace UnrealCanvasMediaPreviewTest
{
	using namespace UE::UnrealCanvas;

	/**
	 * Paths that resolve to nothing, deliberately.
	 *
	 * What is under test is the FAMILY SPLIT -- which tag the widget carries, how it words a failure,
	 * what it calls itself to the live-media pool -- and every one of those is decided in `Construct`,
	 * before a decoder is involved. Opening a real clip would drag in a media plugin that may not be
	 * enabled in this build, a live-media slot, and a wait for a frame, none of which the split depends
	 * on. It would also make the test's answer depend on which codecs the running editor happens to
	 * ship, which is the one thing a regression guard must not do.
	 */
	const TCHAR* const MissingAudio = TEXT("D:/fixture-test/does-not-exist/speech.wav");
	const TCHAR* const MissingVideo = TEXT("D:/fixture-test/does-not-exist/shot.mp4");

	TSharedRef<SUnrealCanvasMediaPreview> MakePreview(const TCHAR* Path)
	{
		return SNew(SUnrealCanvasMediaPreview)
			.FilePath(Path)
			.NodeId(TEXT("node-media"));
	}

	bool HasTag(const TSharedRef<SWidget>& Widget, const TCHAR* Tag)
	{
		return WidgetProbe::Find(Widget, Tag).IsValid();
	}

	bool DrawsText(const TSharedRef<SWidget>& Widget, const TCHAR* Text)
	{
		return WidgetProbe::Texts(Widget).Contains(Text);
	}

	/**
	 * What a tagged widget's visibility currently evaluates to.
	 *
	 * The refresh is the whole function. A bound `Visibility` is a `TSlateAttribute`, re-evaluated by
	 * the invalidation root that owns the widget -- and a widget built in a test has no root, so
	 * `GetVisibility` keeps answering whatever it was constructed with until something asks the
	 * attribute system to look again. A prepass is not that something. Skip this and every visibility
	 * assertion below passes on the constructed default and tests nothing.
	 */
	EVisibility VisibilityOf(const TSharedRef<SWidget>& Root, const TCHAR* Tag)
	{
		const TSharedPtr<SWidget> Found = WidgetProbe::Find(Root, Tag);
		if (!Found.IsValid())
		{
			return EVisibility::Collapsed;
		}

		FSlateAttributeMetaData::UpdateAllAttributes(
			*Found, FSlateAttributeMetaData::EInvalidationPermission::DenyInvalidation);

		return Found->GetVisibility();
	}
}

/**
 * Audio and video are one widget wearing two faces, and this pins which face is which.
 *
 * The reason this is worth a test rather than a look: both presentations are built every time -- the
 * picture slot and the transport row are both in the tree from `Construct` -- and which one is *on*
 * is a visibility binding. So a mistake here does not fail to compile, does not log, and does not
 * look wrong in the one case the author happened to open. It shows up as an audio result drawing a
 * black rectangle, which is the exact outcome this test exists to catch.
 *
 * The video assertions are the more valuable half. Six out-of-process gate scripts aim at
 * `UnrealCanvas.VideoPreview`, `UnrealCanvas.VideoPreview.Status` and `UnrealCanvas.VideoPreview.Scrub`, and this file
 * is what keeps the rename underneath them from taking those names away.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasMediaPreviewFamilyTest, "UnrealCanvas.MediaPreview.Family", UnrealCanvasTest::Flags)

bool FUnrealCanvasMediaPreviewFamilyTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasMediaPreviewTest;

	// One per widget. Expected rather than suppressed: a viewer that stops complaining about a path it
	// cannot resolve is a worse widget, so the warning is part of the contract being tested.
	AddExpectedMessagePlain(
		TEXT("no file at"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);

	// ── The audio face ─────────────────────────────────────────────────────────
	const TSharedRef<SUnrealCanvasMediaPreview> Audio = MakePreview(MissingAudio);

	TestTrue(TEXT("an audio viewer answers the family-agnostic query"),
		HasTag(Audio, TEXT("UnrealCanvas.MediaPreview")));
	TestTrue(TEXT("and names its family"), HasTag(Audio, TEXT("UnrealCanvas.AudioPreview")));

	// The point of the family tag. Without this a sweep for "the video tiles on this canvas" would
	// collect the audio ones too, and every existing video gate would silently widen.
	TestFalse(TEXT("and is not also a video tile"), HasTag(Audio, TEXT("UnrealCanvas.VideoPreview")));

	TestTrue(TEXT("its status line is tagged in its own family"),
		HasTag(Audio, TEXT("UnrealCanvas.AudioPreview.Status")));

	// Built unconditionally, before anything is known about tracks -- see the comment on the slot. A
	// transport that only appeared once the media had been probed would have to rebuild the widget to
	// appear, dropping the decoder slot and playhead it had just acquired.
	TestTrue(TEXT("the transport row exists whatever the file turns out to be"),
		HasTag(Audio, TEXT("UnrealCanvas.TransportBar")));

	TestTrue(TEXT("a missing audio file is Missing"),
		Audio->GetState() == EUnrealCanvasMediaPreviewState::Missing);
	TestFalse(TEXT("and has no picture"), Audio->HasPicture());

	// Exists is not the same as shows, and the gap between them is where the tag drifted. `Visibility`
	// is bound on the SUnrealCanvasTransportBar; the tag once sat on the box inside it, whose visibility is
	// the unconditional default, so anything asking "is the transport up?" got `Visible` for a missing
	// file and for a video alike. Nothing failed -- the answer was just always yes. Asserting a
	// COLLAPSE here is what makes that shape fail: a tag on an inner box cannot report collapsed.
	TestEqual(TEXT("but nothing to transport is nothing to show"),
		VisibilityOf(Audio, TEXT("UnrealCanvas.TransportBar")), EVisibility::Collapsed);

	// Wording off the DECLARED family, which is the one place the extension is the better authority:
	// nothing opened, so there are no tracks to ask, and "cannot decode video" over a `.wav` sends the
	// reader to look at the wrong half of the system.
	TestTrue(TEXT("and says so about audio"), DrawsText(Audio, TEXT("audio file not found")));

	TestEqual(TEXT("the live-media report calls it audio"),
		FString(Audio->ReportLiveMedia().Kind), FString(TEXT("audio")));

	// ── The video face, unchanged ──────────────────────────────────────────────
	const TSharedRef<SUnrealCanvasMediaPreview> Video = MakePreview(MissingVideo);

	TestTrue(TEXT("a video viewer answers the family-agnostic query too"),
		HasTag(Video, TEXT("UnrealCanvas.MediaPreview")));

	// The three names the out-of-process gates aim at. Asserted by their literal spellings on purpose:
	// they are API to a harness that cannot be recompiled with this module.
	TestTrue(TEXT("and keeps the tag six gate scripts look for"),
		HasTag(Video, TEXT("UnrealCanvas.VideoPreview")));
	TestTrue(TEXT("and its status tag"), HasTag(Video, TEXT("UnrealCanvas.VideoPreview.Status")));
	TestTrue(TEXT("and its scrub tag"), HasTag(Video, TEXT("UnrealCanvas.VideoPreview.Scrub")));

	TestFalse(TEXT("and is not tagged as audio"), HasTag(Video, TEXT("UnrealCanvas.AudioPreview")));

	TestTrue(TEXT("a missing video file is Missing"),
		Video->GetState() == EUnrealCanvasMediaPreviewState::Missing);
	TestTrue(TEXT("and says so about video"), DrawsText(Video, TEXT("video file not found")));

	TestEqual(TEXT("the live-media report calls it video"),
		FString(Video->ReportLiveMedia().Kind), FString(TEXT("video")));

	return true;
}

/**
 * The transport bar on its own: a click becomes a fraction of the right widget's width.
 *
 * Worth isolating because the failure mode is invisible in a screenshot and infuriating in use. If
 * the fraction were computed over the whole row rather than over the track, every seek would land a
 * few percent early -- the button and the readout take real width off both ends -- and a gate that
 * asserted "the playhead moved" would pass on every run.
 *
 * Geometry is supplied rather than observed, so this needs no window: a prepass gives the row its
 * desired sizes and `FGeometry::MakeRoot` says how much space it got. What the assertions avoid is
 * depending on the exact pixel the track starts at, which is a function of the font this style
 * happens to measure -- they check that a point over the button is refused, that a point in the
 * middle is accepted, and that further right means further in.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasTransportBarTest, "UnrealCanvas.MediaPreview.Transport", UnrealCanvasTest::Flags)

bool FUnrealCanvasTransportBarTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasMediaPreviewTest;

	bool bPlaying = false;
	float Progress = 0.f;
	FTimespan Duration = FTimespan::Zero();
	int32 Toggles = 0;
	TOptional<float> LastScrub;

	const TSharedRef<SUnrealCanvasTransportBar> Bar = SNew(SUnrealCanvasTransportBar)
		.IsPlaying_Lambda([&bPlaying]() { return bPlaying; })
		.Progress_Lambda([&Progress]() { return Progress; })
		.Duration_Lambda([&Duration]() { return Duration; })
		.OnTogglePlay_Lambda([&Toggles]() { ++Toggles; })
		.OnScrub_Lambda([&LastScrub](float Fraction) { LastScrub = Fraction; });

	// ── The readout ────────────────────────────────────────────────────────────
	// Nothing at all while the length is unknown. A clip that has not reported its duration yet is
	// still opening, and "0:00 / 0:00" reads as a clip of zero length -- i.e. as a failure.
	TestTrue(TEXT("no readout before the length is known"),
		WidgetProbe::Texts(Bar).Contains(FString()));

	Duration = FTimespan::FromSeconds(12.0);
	Progress = 0.5f;
	TestTrue(TEXT("elapsed is derived from the same fraction the bar draws"),
		WidgetProbe::Texts(Bar).Contains(TEXT("0:06 / 0:12")));

	// One form for both halves, chosen from the duration. Per-value formatting is the obvious way to
	// write it and gives "0:04 / 1:02:05" -- two different clocks either side of one slash.
	Duration = FTimespan::FromSeconds(3725.0);
	Progress = 0.f;
	TestTrue(TEXT("a long clip puts both halves in the long form"),
		WidgetProbe::Texts(Bar).Contains(TEXT("0:00:00 / 1:02:05")));

	Duration = FTimespan::FromSeconds(12.0);
	Progress = 0.f;

	// ── Where a click lands ────────────────────────────────────────────────────
	Bar->SlatePrepass(1.f);
	const FGeometry Root = FGeometry::MakeRoot(FVector2f(200.f, 24.f), FSlateLayoutTransform());

	auto EventAt = [](float X)
	{
		return FPointerEvent(
			0, FVector2f(X, 12.f), FVector2f(X, 12.f), TSet<FKey>(), EKeys::LeftMouseButton, 0.f,
			FModifierKeysState());
	};

	// The button's own two-pixel-padded twenty pixels. Refusing here is what keeps the play button from
	// doubling as "seek to the very beginning".
	TestFalse(TEXT("a point over the button is not in the track"),
		Bar->OnCursorQuery(Root, EventAt(6.f)).IsEventHandled());

	TestTrue(TEXT("a point in the middle of the row is"),
		Bar->OnCursorQuery(Root, EventAt(100.f)).IsEventHandled());

	// A press outside the track is declined rather than clamped, so the node underneath stays
	// draggable by its own body -- and so pressing the readout does not jump the clip to the end.
	TestTrue(TEXT("and a press over the button is left for someone else"),
		!Bar->OnMouseButtonDown(Root, EventAt(6.f)).IsEventHandled());
	TestFalse(TEXT("so nothing was scrubbed"), LastScrub.IsSet());

	TestTrue(TEXT("a press in the track is taken"),
		Bar->OnMouseButtonDown(Root, EventAt(100.f)).IsEventHandled());

	if (!TestTrue(TEXT("and asks for a position"), LastScrub.IsSet()))
	{
		return false;
	}

	const float Middle = *LastScrub;
	TestTrue(TEXT("which is inside the clip rather than at either end"), Middle > 0.f && Middle < 1.f);

	Bar->OnMouseButtonUp(Root, EventAt(100.f));

	// Monotonic, which is the property that a fraction taken against the wrong widget's width still
	// has -- but combined with the bounds above it pins that the track is being measured, not the row.
	Bar->OnMouseButtonDown(Root, EventAt(130.f));
	const float Righter = LastScrub.Get(0.f);
	Bar->OnMouseButtonUp(Root, EventAt(130.f));

	TestTrue(TEXT("further right is further into the clip"), Righter > Middle);

	// ── The button ─────────────────────────────────────────────────────────────
	// Through the tag, because the tag is what a driven gate will press. Finding it by walking to the
	// first SButton would pass even if the tag were dropped.
	const TSharedPtr<SWidget> PlayPause = WidgetProbe::Find(Bar, TEXT("UnrealCanvas.TransportBar.PlayPause"));
	if (!TestValid(TEXT("the play/pause button is findable by tag"), PlayPause))
	{
		return false;
	}

	StaticCastSharedPtr<SButton>(PlayPause)->SimulateClick();
	TestEqual(TEXT("and pressing it asks the owner to toggle"), Toggles, 1);

	// The bar reports intent and changes nothing itself -- it does not know what a media player is, and
	// a bar that latched its own icon would disagree with a viewer that refused to start.
	TestEqual(TEXT("and it did not decide for itself"), static_cast<int32>(bPlaying), 0);

	return true;
}

/** Which playhead a viewer shares. The fallback used to key every Canvas viewer as "|", so all of them
 *  shared one and a clip opened wherever another had been left. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasMediaPreviewResumeKeyTest, "UnrealCanvas.MediaPreview.ResumeKey", UnrealCanvasTest::Flags)

bool FUnrealCanvasMediaPreviewResumeKeyTest::RunTest(const FString& Parameters)
{
	FUnrealCanvasPreviewContext Context;
	TestEqual(TEXT("a host with no node identity shares no playhead"),
		FUnrealCanvasMediaPreviewFactory::ResumeKeyFor(Context), FString());

	Context.CanvasId = TEXT("canvas");
	Context.NodeId = TEXT("node");
	TestEqual(TEXT("server ids key the node"),
		FUnrealCanvasMediaPreviewFactory::ResumeKeyFor(Context), FString(TEXT("canvas|node")));

	Context.PlaybackKey = TEXT("graph|guid");
	TestEqual(TEXT("a host's own key wins"),
		FUnrealCanvasMediaPreviewFactory::ResumeKeyFor(Context), FString(TEXT("graph|guid")));

	return true;
}

/** The players a file is offered to, in order. An H.264 mkv came up as audio when only UE's choice was
 *  asked; a TMV is ImgMedia's. What is asserted depends on which players this build has. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasMediaPreviewCandidatesTest, "UnrealCanvas.MediaPreview.PlayerCandidates", UnrealCanvasTest::Flags)

bool FUnrealCanvasMediaPreviewCandidatesTest::RunTest(const FString& Parameters)
{
	const TArray<FName> Mp4 = SUnrealCanvasMediaPreview::PlayerCandidatesFor(TEXT("D:/x/clip.mp4"));
	TestEqual(TEXT("an mp4 is left to UE"), Mp4.Num(), 1);
	TestTrue(TEXT("UE's own choice"), Mp4.Num() == 1 && Mp4[0].IsNone());

	const TArray<FName> Mkv = SUnrealCanvasMediaPreview::PlayerCandidatesFor(TEXT("D:/x/clip.MKV"));
	TestTrue(TEXT("an mkv ends with UE's choice"), Mkv.Num() >= 1 && Mkv.Last().IsNone());
	const int32 WebM = Mkv.IndexOfByKey(FName(TEXT("WebMMedia")));
	const int32 Electra = Mkv.IndexOfByKey(FName(TEXT("ElectraPlayer")));
	if (WebM != INDEX_NONE && Electra != INDEX_NONE)
	{
		TestTrue(TEXT("WebMMedia is asked before Electra"), WebM < Electra);
	}

	const TArray<FName> Tmv = SUnrealCanvasMediaPreview::PlayerCandidatesFor(TEXT("D:/x/clip.tmv"));
	TestTrue(TEXT("a TMV ends with UE's choice"), Tmv.Num() >= 1 && Tmv.Last().IsNone());
	TestFalse(TEXT("and is never offered to WebMMedia"), Tmv.Contains(FName(TEXT("WebMMedia"))));

	return true;
}

/** When a compare's follower seeks to its leader: to the frame while paused, measured against what it last
 *  asked for; past three frames of drift while playing, at most once a second. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasMediaPreviewFollowTest, "UnrealCanvas.MediaPreview.Follow", UnrealCanvasTest::Flags)

bool FUnrealCanvasMediaPreviewFollowTest::RunTest(const FString& Parameters)
{
	const int64 Frame = ETimespan::TicksPerSecond / 24;
	const int64 At = 10 * ETimespan::TicksPerSecond;

	TestTrue(TEXT("paused, never asked: follow"), SUnrealCanvasMediaPreview::NeedsFollowSeek(false, At, {}, 0, Frame, true));
	TestFalse(TEXT("paused, asked for this frame: stay, wherever the decoder landed"),
		SUnrealCanvasMediaPreview::NeedsFollowSeek(false, At, At, At + 3 * Frame, Frame, true));
	TestTrue(TEXT("paused, the leader stepped a frame: follow"),
		SUnrealCanvasMediaPreview::NeedsFollowSeek(false, At + Frame, At, At, Frame, true));
	TestFalse(TEXT("playing, two frames apart: let both run"),
		SUnrealCanvasMediaPreview::NeedsFollowSeek(true, At, {}, At - 2 * Frame, Frame, true));
	TestFalse(TEXT("playing, four frames (under a quarter second) apart: let both run"),
		SUnrealCanvasMediaPreview::NeedsFollowSeek(true, At, {}, At - 4 * Frame, Frame, true));
	TestTrue(TEXT("playing, eight frames apart: resync"),
		SUnrealCanvasMediaPreview::NeedsFollowSeek(true, At, {}, At - 8 * Frame, Frame, true));
	TestFalse(TEXT("but not twice in a second"),
		SUnrealCanvasMediaPreview::NeedsFollowSeek(true, At, {}, At - 8 * Frame, Frame, false));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
