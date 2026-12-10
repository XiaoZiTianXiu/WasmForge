// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SUnrealCanvasTransportBar.h"

#include "UnrealCanvasFrameTime.h"
#include "UnrealCanvasMediaSound.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SUnrealCanvasTransportBar"

namespace UnrealCanvasTransportBarDefs
{
	/** Drawn thickness of the track. The *hit* target is the track widget's full height, which is the
	 *  row's -- thin to look at, easy to hit. */
	static constexpr float TrackThickness = 4.f;

	static constexpr float ButtonSize = 20.f;

	/** Seconds at or above which the readout grows an hours field. Practically everything Unreal Canvas
	 *  produces is under a minute, and "0:00:07 / 0:00:12" spends a third of a tile's width on zeroes. */
	static constexpr double LongFormSeconds = 3600.0;

	/**
	 * `m:ss`, or `h:mm:ss` when asked for the long form.
	 *
	 * The form is chosen once by the caller from the DURATION and then applied to both halves, rather
	 * than decided per value. Deciding per value is the obvious way to write this and produces
	 * "0:04 / 1:02:05" one second into a long clip -- two different clocks either side of the slash.
	 */
	FText Format(const FTimespan& Span, bool bLongForm)
	{
		const int32 Seconds =
			FMath::Clamp(FMath::FloorToInt(Span.GetTotalSeconds()), 0, TNumericLimits<int32>::Max());

		if (!bLongForm)
		{
			return FText::FromString(FString::Printf(TEXT("%d:%02d"), Seconds / 60, Seconds % 60));
		}

		return FText::FromString(
			FString::Printf(TEXT("%d:%02d:%02d"), Seconds / 3600, (Seconds / 60) % 60, Seconds % 60));
	}
}

void SUnrealCanvasTransportBar::Construct(const FArguments& InArgs)
{
	IsPlaying = InArgs._IsPlaying;
	Progress = InArgs._Progress;
	Duration = InArgs._Duration;
	FrameRate = InArgs._FrameRate;
	Smoothness = InArgs._Smoothness;
	bShowTime = InArgs._ShowTime;
	OnTogglePlay = InArgs._OnTogglePlay;
	OnScrub = InArgs._OnScrub;
	OnStepFrame = InArgs._OnStepFrame;

	// Tagged on this widget rather than on the box it happens to contain, and the difference is not
	// cosmetic: the caller binds `Visibility` on the SUnrealCanvasTransportBar, so a probe that resolved the
	// tag to the inner box would read the box's visibility -- unconditionally `Visible` -- and answer
	// "the transport is showing" for a video, for a missing file, for anything. It did. That is a false
	// pass available to every out-of-process gate script as well as to `UnrealCanvas.ProbeMedia`, and the fix
	// is for the name to point at the widget the state is on.
	AddMetadata(MakeShared<FTagMetaData>(TEXT("UnrealCanvas.TransportBar")));

	ChildSlot
	[
		SNew(SHorizontalBox)

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			MakeStepButton(-1)
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(2.f, 0.f)
		[
			SNew(SBox)
			.WidthOverride(UnrealCanvasTransportBarDefs::ButtonSize)
			.HeightOverride(UnrealCanvasTransportBarDefs::ButtonSize)
			[
				// A real button rather than a click on the row, so it takes its own mouse events and the
				// scrub handler below never has to carve an exclusion zone out of its own geometry.
				SNew(SButton)
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.TransportBar.PlayPause")))
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ContentPadding(FMargin(0.f))
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				.ToolTipText(LOCTEXT("PlayPauseTip", "Play or pause"))
				.OnClicked(this, &SUnrealCanvasTransportBar::OnPlayPauseClicked)
				[
					SNew(SImage)
					.Image(this, &SUnrealCanvasTransportBar::PlayPauseBrush)
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
			]
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			MakeStepButton(1)
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			// One setting for every viewer, muted until someone asks for sound, as in the web player.
			SNew(SBox)
			.WidthOverride(UnrealCanvasTransportBarDefs::ButtonSize)
			.HeightOverride(UnrealCanvasTransportBarDefs::ButtonSize)
			.Visibility_Lambda([HasSound = InArgs._HasSound, bShow = InArgs._ShowTime]()
			{
				return bShow && HasSound.Get(false) ? EVisibility::Visible : EVisibility::Collapsed;
			})
			[
				SNew(SButton)
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.TransportBar.Mute")))
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ContentPadding(FMargin(0.f))
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				.ToolTipText_Lambda([]()
				{
					return UnrealCanvasMediaSound::IsMuted() ? LOCTEXT("UnmuteTip", "Unmute") : LOCTEXT("MuteTip", "Mute");
				})
				.OnClicked_Lambda([]()
				{
					UnrealCanvasMediaSound::SetMuted(!UnrealCanvasMediaSound::IsMuted());
					return FReply::Handled();
				})
				[
					SNew(SImage)
					.Image_Lambda([]() { return UnrealCanvasMediaSound::SpeakerBrush(UnrealCanvasMediaSound::IsMuted()); })
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
			]
		]

		+ SHorizontalBox::Slot()
		.FillWidth(1.f)
		.VAlign(VAlign_Center)
		.Padding(2.f, 0.f)
		[
			// The hit target is this box; the bar inside it is decoration. Hit-test-invisible content
			// inside a hit-testable host is what lets a 4px-thick bar be aimed at with a full row's height
			// of tolerance.
			SAssignNew(TrackHost, SBox)
			.HeightOverride(UnrealCanvasTransportBarDefs::ButtonSize)
			.VAlign(VAlign_Center)
			[
				SNew(SBox)
				.HeightOverride(UnrealCanvasTransportBarDefs::TrackThickness)
				.Visibility(EVisibility::HitTestInvisible)
				[
					SNew(SProgressBar)
					.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.TransportBar.Track")))
					.Percent(this, &SUnrealCanvasTransportBar::ScrubPercent)
				]
			]
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(4.f, 0.f, 2.f, 0.f)
		[
			SNew(STextBlock)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.TransportBar.Fps")))
			.Visibility_Lambda([this]()
			{
				return bShowTime && Smoothness.Get(TOptional<FSmoothness>()).IsSet() ? EVisibility::Visible : EVisibility::Collapsed;
			})
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
			.ColorAndOpacity_Lambda([this]()
			{
				return IsSmoothnessRough() ? FSlateColor(FLinearColor(0.96f, 0.62f, 0.04f)) : FSlateColor(FLinearColor(0.45f, 0.45f, 0.45f));
			})
			.ToolTipText_Lambda([this]()
			{
				const TOptional<FSmoothness> S = Smoothness.Get(TOptional<FSmoothness>());
				return S.IsSet()
					? FText::Format(LOCTEXT("SmoothnessTip", "Frames shown in the last second: {0}. Longest wait for a new frame: {1} ms. Frames skipped: {2}."),
						FText::AsNumber(S->ShownFps), FText::AsNumber(S->WorstGapMs), FText::AsNumber(S->Skipped))
					: FText::GetEmpty();
			})
			.Text(this, &SUnrealCanvasTransportBar::SmoothnessText)
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(4.f, 0.f, 2.f, 0.f)
		[
			SNew(STextBlock)
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.TransportBar.Time")))
			.Visibility(bShowTime ? EVisibility::HitTestInvisible : EVisibility::Collapsed)
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
			.ColorAndOpacity(FSlateColor(FLinearColor(0.7f, 0.7f, 0.7f)))
			.ToolTipText_Lambda([this]()
			{
				return UnrealCanvasFrameTime::IsUsableFps(FrameRate.Get(0.f)) && OnStepFrame.IsBound()
					? LOCTEXT("StepKeysTip", "Use , and . to step one frame") : FText::GetEmpty();
			})
			.Text(this, &SUnrealCanvasTransportBar::TimeText)
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(4.f, 0.f, 2.f, 0.f)
		[
			InArgs._Trailing.Widget
		]
	];
}

FText SUnrealCanvasTransportBar::SmoothnessText() const
{
	const TOptional<FSmoothness> S = Smoothness.Get(TOptional<FSmoothness>());
	return S.IsSet() ? FText::FromString(FString::Printf(TEXT("%.1f fps"), S->ShownFps)) : FText::GetEmpty();
}

bool SUnrealCanvasTransportBar::IsSmoothnessRough() const
{
	const TOptional<FSmoothness> S = Smoothness.Get(TOptional<FSmoothness>());
	if (!S.IsSet())
	{
		return false;
	}
	const float Fps = FrameRate.Get(0.f);
	const bool bFpsKnown = UnrealCanvasFrameTime::IsUsableFps(Fps);
	const float FrameMs = bFpsKnown ? 1000.f / Fps : 50.f;
	return (bFpsKnown && S->ShownFps < Fps * 0.95f) || S->WorstGapMs > 2.f * FrameMs || S->Skipped > 0;
}

TSharedRef<SWidget> SUnrealCanvasTransportBar::MakeStepButton(const int32 Delta)
{
	return SNew(SBox)
		.WidthOverride(UnrealCanvasTransportBarDefs::ButtonSize)
		.HeightOverride(UnrealCanvasTransportBarDefs::ButtonSize)
		.Visibility(this, &SUnrealCanvasTransportBar::GetStepVisibility)
		[
			SNew(SButton)
			.AddMetaData<FTagMetaData>(FTagMetaData(Delta < 0 ? TEXT("UnrealCanvas.TransportBar.StepBack") : TEXT("UnrealCanvas.TransportBar.StepForward")))
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.ContentPadding(FMargin(0.f))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			.ToolTipText(Delta < 0 ? LOCTEXT("StepBackTip", "Previous frame (,)") : LOCTEXT("StepForwardTip", "Next frame (.)"))
			.OnClicked_Lambda([this, Delta]()
			{
				OnStepFrame.ExecuteIfBound(Delta);
				return FReply::Handled();
			})
			[
				// Sequencer's step glyphs, for the same reason play uses its transport icons.
				SNew(SImage)
				.Image(FAppStyle::Get().GetBrush(Delta < 0 ? "Animation.Backward_Step" : "Animation.Forward_Step"))
				.ColorAndOpacity(FSlateColor::UseForeground())
			]
		];
}

EVisibility SUnrealCanvasTransportBar::GetStepVisibility() const
{
	return (OnStepFrame.IsBound() && UnrealCanvasFrameTime::IsUsableFps(FrameRate.Get(0.f)))
		? EVisibility::Visible : EVisibility::Collapsed;
}

FReply SUnrealCanvasTransportBar::OnPlayPauseClicked()
{
	OnTogglePlay.ExecuteIfBound();
	return FReply::Handled();
}

const FSlateBrush* SUnrealCanvasTransportBar::PlayPauseBrush() const
{
	// Sequencer's transport icons, so a Unreal Canvas clip is controlled by the glyphs this editor already uses
	// for one -- and so there is no Unreal Canvas-owned art to keep in step with a style change.
	return IsPlaying.Get(false)
		? FAppStyle::Get().GetBrush("Animation.Pause")
		: FAppStyle::Get().GetBrush("Animation.Forward");
}

TOptional<float> SUnrealCanvasTransportBar::ScrubPercent() const
{
	return FMath::Clamp(Progress.Get(0.f), 0.f, 1.f);
}

FText SUnrealCanvasTransportBar::TimeText() const
{
	const FTimespan Total = Duration.Get(FTimespan::Zero());
	if (Total.GetTicks() <= 0)
	{
		// Nothing rather than 0:00 / 0:00. A clip that has not reported its length yet is still opening,
		// and a readout of zeroes reads as a clip of zero length -- i.e. as a failure.
		return FText::GetEmpty();
	}

	// Derived from the same fraction the bar draws, deliberately: during a drag that fraction is where the
	// user is pointing rather than where the decoder is, and a readout taken from the player instead would
	// disagree with the bar directly above it for as long as the seek took.
	const FTimespan Elapsed(
		static_cast<int64>(FMath::Clamp(Progress.Get(0.f), 0.f, 1.f) * static_cast<double>(Total.GetTicks())));

	const bool bLongForm = Total.GetTotalSeconds() >= UnrealCanvasTransportBarDefs::LongFormSeconds;
	const FText Time = FText::Format(
		LOCTEXT("TransportTime", "{0} / {1}"),
		UnrealCanvasTransportBarDefs::Format(Elapsed, bLongForm),
		UnrealCanvasTransportBarDefs::Format(Total, bLongForm));

	// With a frame rate, the frame first: the number `,` and `.` move, and the last one they can reach,
	// both 0-based, as the web player shows them.
	const double Fps = FrameRate.Get(0.f);
	const int32 FrameCount = UnrealCanvasFrameTime::FrameCountFor(Total.GetTotalSeconds(), Fps);
	if (FrameCount <= 0)
	{
		return Time;
	}
	const int32 Frame = UnrealCanvasFrameTime::ClampFrame(UnrealCanvasFrameTime::TimeToFrame(Elapsed.GetTotalSeconds(), Fps), FrameCount);
	return FText::Format(LOCTEXT("TransportFrameTime", "f {0} / {1}    {2}"),
		FText::AsNumber(Frame, &FNumberFormattingOptions::DefaultNoGrouping()),
		FText::AsNumber(FrameCount - 1, &FNumberFormattingOptions::DefaultNoGrouping()), Time);
}

TOptional<float> SUnrealCanvasTransportBar::FractionAt(const FGeometry& MyGeometry, const FVector2D& ScreenPosition) const
{
	if (!TrackHost.IsValid())
	{
		return {};
	}

	const FGeometry TrackGeometry = FindChildGeometry(MyGeometry, TrackHost.ToSharedRef());
	if (!TrackGeometry.IsUnderLocation(FVector2f(ScreenPosition)))
	{
		return {};
	}

	const float Width = static_cast<float>(TrackGeometry.GetLocalSize().X);
	if (Width <= 0.f)
	{
		return {};
	}

	const FVector2D Local = FVector2D(TrackGeometry.AbsoluteToLocal(FVector2f(ScreenPosition)));
	return FMath::Clamp(static_cast<float>(Local.X) / Width, 0.f, 1.f);
}

FReply SUnrealCanvasTransportBar::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton || !OnScrub.IsBound())
	{
		return FReply::Unhandled();
	}

	const TOptional<float> Fraction = FractionAt(MyGeometry, FVector2D(MouseEvent.GetScreenSpacePosition()));
	if (!Fraction.IsSet())
	{
		// Unhandled on purpose: outside the track this row has nothing to do with the click, and a
		// transport that swallowed it would make the node underneath undraggable by its own body.
		return FReply::Unhandled();
	}

	bScrubbing = true;
	OnScrub.Execute(*Fraction);

	// Captured so a drag that leaves the track -- which every drag to 0% or 100% does -- keeps scrubbing
	// instead of stopping at the edge the pointer happened to cross.
	return FReply::Handled().CaptureMouse(SharedThis(this));
}

FReply SUnrealCanvasTransportBar::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!bScrubbing || !TrackHost.IsValid())
	{
		return FReply::Unhandled();
	}

	// Not FractionAt: under capture the pointer is routinely outside the track, and declining there would
	// freeze the drag exactly where it matters. Clamped instead, which is what an <input type=range> does.
	const FGeometry TrackGeometry = FindChildGeometry(MyGeometry, TrackHost.ToSharedRef());
	const float Width = static_cast<float>(TrackGeometry.GetLocalSize().X);
	if (Width > 0.f)
	{
		const FVector2D Local = FVector2D(TrackGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()));
		OnScrub.ExecuteIfBound(FMath::Clamp(static_cast<float>(Local.X) / Width, 0.f, 1.f));
	}

	return FReply::Handled();
}

FReply SUnrealCanvasTransportBar::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!bScrubbing || MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	bScrubbing = false;
	return FReply::Handled().ReleaseMouseCapture();
}

FCursorReply SUnrealCanvasTransportBar::OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const
{
	return FractionAt(MyGeometry, FVector2D(CursorEvent.GetScreenSpacePosition())).IsSet()
		? FCursorReply::Cursor(EMouseCursor::Hand)
		: FCursorReply::Unhandled();
}

#undef LOCTEXT_NAMESPACE
