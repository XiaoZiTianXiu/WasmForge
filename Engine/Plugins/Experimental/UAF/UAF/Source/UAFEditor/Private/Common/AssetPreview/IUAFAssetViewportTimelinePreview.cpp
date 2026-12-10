// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Common/AssetPreview/IUAFAssetViewportTimelinePreview.h"

#include "AdvancedPreviewScene.h"
#include "EditorWidgetsModule.h"
#include "Fonts/FontMeasure.h"
#include "Fonts/SlateFontInfo.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "ITransportControl.h"
#include "Modules/ModuleManager.h"
#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateColor.h"
#include "SWorkspaceViewport.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "IUAFAssetViewportTimelinePreview"

namespace UE::UAF::Editor
{

namespace
{


/** Scrubber widget showing current playback position with a track background */
class SAnimTimelineScrubber : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAnimTimelineScrubber) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, TSharedRef<IUAFAssetViewportTimelinePreview> InTimeline)
	{
		WeakTimeline = InTimeline;
		RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SAnimTimelineScrubber::TickRepaint));
	}

	EActiveTimerReturnType TickRepaint(double /*InCurrentTime*/, float /*InDeltaTime*/)
	{
		Invalidate(EInvalidateWidgetReason::Paint);
		return EActiveTimerReturnType::Continue;
	}

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
	{
		const ESlateDrawEffect Effects = ShouldBeEnabled(bParentEnabled) ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;
		const float Width  = static_cast<float>(AllottedGeometry.GetLocalSize().X);
		const float TotalHeight = static_cast<float>(AllottedGeometry.GetLocalSize().Y);  

		// Reusable rounded-box brush (no outline, FixedRadius corners at 4px)
		static const FSlateBrush RoundedBrush = []()
		{
			FSlateBrush Brush;
			Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
			Brush.OutlineSettings.CornerRadii = FVector4(4.f, 4.f, 4.f, 4.f);
			Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
			return Brush;
		}();

		constexpr float TrackHeight = 11.f;
		const float TrackY = (TotalHeight - TrackHeight) * 0.5f;

		FSlateDrawElement::MakeBox(
			OutDrawElements, LayerId,
			AllottedGeometry.ToPaintGeometry(FVector2D(Width, TrackHeight), FSlateLayoutTransform(FVector2D(0.f, TrackY))),
			&RoundedBrush, Effects, FLinearColor(0.22f, 0.22f, 0.22f, 0.7f));

		// Draw spaced tick boxes across the scrubber for visual reference
		constexpr float TickWidth = 6.f;
		constexpr float TickHeight = 7.f;
		constexpr float TickStep = 8.f;
		constexpr float TickPad  = 8.f;
		const float TickY = TrackY + (TrackHeight - TickHeight) * 0.5f;
		const FSlateBrush* WhiteBrush = FAppStyle::GetBrush("WhiteBrush");
		for (float TickX = TickPad; TickX + TickWidth <= Width - TickPad; TickX += TickStep)
		{
			FSlateDrawElement::MakeBox(
				OutDrawElements, LayerId,
				AllottedGeometry.ToPaintGeometry(FVector2D(TickWidth, TickHeight), FSlateLayoutTransform(FVector2D(TickX, TickY))),
				WhiteBrush, Effects, FLinearColor(0.6f, 0.6f, 0.6f, 1.f));
		}

		// Scrubber handle
		constexpr float HandleW = 6.f;
		const float NormPos = GetNormalizedPosition();
		const float HandleX = NormPos * Width - HandleW * 0.5f;
		FSlateDrawElement::MakeBox(
			OutDrawElements, LayerId + 1,
			AllottedGeometry.ToPaintGeometry(FVector2D(HandleW, TotalHeight), FSlateLayoutTransform(FVector2D(HandleX, 0.f))),
			&RoundedBrush, Effects, FLinearColor::White);

		return LayerId + 2;
	}

	virtual FVector2D ComputeDesiredSize(float) const override
	{
		return FVector2D(0.f, 16.f);  // fills parent width, 16px tall for handle overhang
	}

	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
		{
			ScrubToLocal(MyGeometry, MouseEvent.GetScreenSpacePosition());

			// DetectDrag avoids stealing capture from the viewport's own camera-rotation logic.
			return FReply::Handled().DetectDrag(SharedThis(this), EKeys::LeftMouseButton);
		}
		return FReply::Unhandled();
	}

	virtual FReply OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}

	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		if (HasMouseCapture())
		{
			ScrubToLocal(MyGeometry, MouseEvent.GetScreenSpacePosition());

			return FReply::Handled();
		}
		return FReply::Unhandled();
	}

	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && HasMouseCapture())
		{
			return FReply::Handled().ReleaseMouseCapture();
		}
		return FReply::Unhandled();
	}

private:
	float GetNormalizedPosition() const
	{
		if (TSharedPtr<IUAFAssetViewportTimelinePreview> Timeline = WeakTimeline.Pin())
		{
			const float Length = Timeline->GetLength();
			if (Length > 0.f)
			{
				return FMath::Clamp(Timeline->GetCurrentTime() / Length, 0.f, 1.f);
			}
		}
		return 0.f;
	}

	void ScrubToLocal(const FGeometry& MyGeometry, const FVector2D& ScreenPos)
	{
		TSharedPtr<IUAFAssetViewportTimelinePreview> Timeline = WeakTimeline.Pin();
		if (!Timeline.IsValid()) 
		{ 
			return; 
		}

		const FVector2D LocalPos = MyGeometry.AbsoluteToLocal(ScreenPos);
		const float Width = static_cast<float>(MyGeometry.GetLocalSize().X);
		if (Width <= 0.f) 
		{ 
			return; 
		}

		const float NormX = FMath::Clamp(static_cast<float>(LocalPos.X) / Width, 0.f, 1.f);
		Timeline->SetCurrentTime(NormX * Timeline->GetLength());
		Timeline->SetPlaying(false);
	}

	TWeakPtr<IUAFAssetViewportTimelinePreview> WeakTimeline;
};


/** Overlay used to draw a 1px line to indicate playback position on top of extensions (For Curves, notifies, etc). */
class SPlaybackPositionOverlay : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SPlaybackPositionOverlay) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, TSharedRef<IUAFAssetViewportTimelinePreview> InTimeline)
	{
		WeakTimeline = InTimeline;

		SetVisibility(EVisibility::HitTestInvisible);

		RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SPlaybackPositionOverlay::TickRepaint));
	}

	EActiveTimerReturnType TickRepaint(double /*InCurrentTime*/, float /*InDeltaTime*/)
	{
		Invalidate(EInvalidateWidgetReason::Paint);
		return EActiveTimerReturnType::Continue;
	}

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
	{
		float PlaybackRatio = 0.f;
		if (TSharedPtr<IUAFAssetViewportTimelinePreview> Timeline = WeakTimeline.Pin())
		{
			const float Length = Timeline->GetLength();
			if (Length > 0.f)
			{
				PlaybackRatio = Timeline->GetCurrentTime() / Length;
			}
		}

		const float Width  = static_cast<float>(AllottedGeometry.GetLocalSize().X);
		const float Height = static_cast<float>(AllottedGeometry.GetLocalSize().Y);
		const float LineX  = PlaybackRatio * Width;

		const ESlateDrawEffect Effects = ShouldBeEnabled(bParentEnabled) ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;

		FSlateDrawElement::MakeBox(
			OutDrawElements, LayerId,
			AllottedGeometry.ToPaintGeometry(FVector2D(1.f, Height), FSlateLayoutTransform(FVector2D(LineX, 0.f))),
			FAppStyle::GetBrush("WhiteBrush"), Effects, FLinearColor(1.f, 1.f, 1.f, 0.7f));

		return LayerId + 1;
	}

	virtual FVector2D ComputeDesiredSize(float) const override
	{
		return FVector2D(0.f, 0.f);  // fills parent via SOverlay
	}

private:
	TWeakPtr<IUAFAssetViewportTimelinePreview> WeakTimeline;
};

} // anonymous namespace


//////////////////////////////////////////////////////////////////////////
// IUAFAssetViewportTimelinePreview

TSharedRef<SWidget> IUAFAssetViewportTimelinePreview::OnConstructAssetPreviewWidget()
{
	if (CachedTimelineWidget.IsValid())
	{
		return CachedTimelineWidget.ToSharedRef();
	}

	// Build viewport
	IUAFAssetViewportPreview::OnConstructAssetPreviewWidget();

	// Build the expansion area
	TSharedRef<SVerticalBox> ExpansionArea = SNew(SVerticalBox);
	OnPopulateExtensionPanels(ExpansionArea);

	// Build the scrubber 
	TSharedRef<SHorizontalBox> ScrubberRow = SNew(SHorizontalBox);
	OnPopulateScrubber(ScrubberRow);

	// Build the extension toggle button row 
	TSharedRef<SHorizontalBox> ToggleButtonRow = SNew(SHorizontalBox);
	OnPopulateToggleButtons(ToggleButtonRow);

	// Build the transport control row (play/pause/step + speed)
	TSharedRef<SHorizontalBox> TransportRow = SNew(SHorizontalBox);
	OnPopulateTransportControls(TransportRow);

	// Transparent background
	static const FSlateBrush BackgroundBrush = []()
	{
		FSlateBrush Brush;
		Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
		Brush.OutlineSettings.CornerRadii = FVector4(6.f, 6.f, 6.f, 6.f);
		Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
		return Brush;
	}();

	TSharedRef<SWidget> OverlayPanel =
		SAssignNew(BackgroundBorder, SBorder)
		.BorderImage(&BackgroundBrush)
		.BorderBackgroundColor(TAttribute<FSlateColor>::CreateSP(this, &IUAFAssetViewportTimelinePreview::GetBackgroundColor))
		.Padding(TAttribute<FMargin>::CreateSP(this, &IUAFAssetViewportTimelinePreview::GetBackgroundPadding))
		[
			SNew(SVerticalBox)

			// Expansion panels (curves/notifies) - full width
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.f, 0.f, 4.f, 0.f))
			[
				ExpansionArea
			]

			// Scrubber row - full width
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.f, 2.f, 4.f, 2.f))
			[
				ScrubberRow
			]

			// Transport controls (toggle buttons + playback) - centered
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(FMargin(0.f, 2.f, 0.f, 0.f))
			[
				SNew(SVerticalBox)

				// Top: toggle buttons (Curves, Notifies, etc.)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				[
					ToggleButtonRow
				]

				// Bottom: transport controls + speed
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				[
					TransportRow
				]
			]
		];

	// Wrap the viewport in an SOverlay and anchor the panel to the bottom
	CachedTimelineWidget = SNew(SOverlay)

		// Layer 0: the full-size viewport
		+ SOverlay::Slot()
		[
			ViewportWidget.ToSharedRef()
		]

		// Layer 1: the floating panel, anchored to bottom, full width with padding
		+ SOverlay::Slot()
		.VAlign(VAlign_Bottom)
		.HAlign(HAlign_Fill)
		.Padding(FMargin(16.f, 0.f, 16.f, 8.f))
		[
			OverlayPanel
		];

	return CachedTimelineWidget.ToSharedRef();
}

void IUAFAssetViewportTimelinePreview::SetAnyExpansionPanelVisible(bool bVisible)
{
	bAnyExpansionPanelVisible = bVisible;
}

void IUAFAssetViewportTimelinePreview::SetOverlayBackgroundAlpha(float InAlpha)
{
	BackgroundAlpha = FMath::Clamp(InAlpha, 0.f, 1.f);
	if (BackgroundBorder.IsValid())
	{
		BackgroundBorder->Invalidate(EInvalidateWidgetReason::Paint);
	}
}

FMargin IUAFAssetViewportTimelinePreview::GetBackgroundPadding() const
{
	const float TopPad = bAnyExpansionPanelVisible ? 6.f : 4.f;
	return FMargin(0.f, TopPad, 0.f, 4.f);
}

FSlateColor IUAFAssetViewportTimelinePreview::GetBackgroundColor() const
{
	return FSlateColor(FLinearColor(0.1f, 0.1f, 0.1f, BackgroundAlpha));
}

void IUAFAssetViewportTimelinePreview::OnCustomizePreviewScene(FAdvancedPreviewScene& InPreviewScene, FEditorViewportClient& InEditorViewportClient)
{
	PreviewScene = &InPreviewScene;

	RegisterExtensions(Extensions);
	for (TSharedRef<IUAFPreviewExtension>& Extension : Extensions)
	{
		Extension->OnRegistered();
	}
}

UWorld* IUAFAssetViewportTimelinePreview::GetPreviewWorld() const
{
	return PreviewScene ? PreviewScene->GetWorld() : nullptr;
}

void IUAFAssetViewportTimelinePreview::BroadcastAssetChanged()
{
	for (const TSharedRef<IUAFPreviewExtension>& Extension : Extensions)
	{
		Extension->OnAssetChanged();
	}
}

void IUAFAssetViewportTimelinePreview::OnPostWorldTick(float InDeltaTime)
{
	for (const TSharedRef<IUAFPreviewExtension>& Extension : Extensions)
	{
		Extension->Tick(InDeltaTime);
	}
}

void IUAFAssetViewportTimelinePreview::OnPopulateExtensionPanels(TSharedRef<SVerticalBox> InExpansionArea)
{
	// Two-pass layout:
	//   1. Extensions that don't want the playback-position overlay stack at the top.
	//   2. Extensions that do want the playback-position overlay stack at the top

	for (const TSharedRef<IUAFPreviewExtension>& Extension : Extensions)
	{
		if (Extension->WantsPlaybackPositionOverlay())
		{
			continue;
		}
		TSharedPtr<SWidget> Panel = Extension->BuildExpansionPanel();
		if (Panel.IsValid())
		{
			InExpansionArea->AddSlot()
			.AutoHeight()
			[
				Panel.ToSharedRef()
			];
		}
	}

	TSharedRef<SVerticalBox> OverlayGroupBox = SNew(SVerticalBox);
	bool bAnyOverlayPanel = false;
	for (const TSharedRef<IUAFPreviewExtension>& Extension : Extensions)
	{
		if (!Extension->WantsPlaybackPositionOverlay())
		{
			continue;
		}
		TSharedPtr<SWidget> Panel = Extension->BuildExpansionPanel();
		if (Panel.IsValid())
		{
			OverlayGroupBox->AddSlot()
			.AutoHeight()
			[
				Panel.ToSharedRef()
			];
			bAnyOverlayPanel = true;
		}
	}

	if (bAnyOverlayPanel)
	{
		InExpansionArea->AddSlot()
		.AutoHeight()
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				OverlayGroupBox
			]
			+ SOverlay::Slot()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBox).WidthOverride(GetExtensionLabelWidth())
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.f)
				[
					SNew(SPlaybackPositionOverlay, SharedThis(this))
				]
			]
		];
	}
}

void IUAFAssetViewportTimelinePreview::OnPopulateScrubber(TSharedRef<SHorizontalBox> InScrubberRow)
{
	// Playback info display (time / frame / percentage).
	TWeakPtr<IUAFAssetViewportTimelinePreview> WeakSelf = SharedThis(this);
	InScrubberRow->AddSlot()
	.AutoWidth()
	[
		SNew(SBox)
		.WidthOverride(GetExtensionLabelWidth())
		.HeightOverride(16.f)
		.VAlign(VAlign_Center)
		.Padding(FMargin(4.f, 0.f, 0.f, 0.f))
		[
			SNew(STextBlock)
			.Text_Lambda([WeakSelf]() -> FText
			{
				TSharedPtr<IUAFAssetViewportTimelinePreview> Pinned = WeakSelf.Pin();
				if (!Pinned.IsValid()) 
				{ 
					return FText::GetEmpty(); 
				}

				const float CurrentTime = Pinned->GetCurrentTime();
				const float Length = Pinned->GetLength();
				if (Length <= 0.f) 
				{ 
					return FText::GetEmpty(); 
				}

				const float PlaybackRatio = FMath::Clamp(CurrentTime / Length, 0.f, 1.f);
				const int32 Percentage = FMath::RoundToInt(PlaybackRatio * 100.f);
				const int32 Frame = FMath::RoundToInt(CurrentTime * Pinned->GetSamplingFrameRate());
				return FText::FromString(FString::Printf(TEXT("%.2fs  f%d  %d%%"), CurrentTime, Frame, Percentage));
			})
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 7))
			.ColorAndOpacity(FLinearColor::White.CopyWithNewOpacity(0.85f))
		]
	];

	// Scrubber fills the remaining width
	InScrubberRow->AddSlot()
	.FillWidth(1.f)
	[
		SNew(SAnimTimelineScrubber, SharedThis(this))
	];
}

void IUAFAssetViewportTimelinePreview::OnPopulateToggleButtons(TSharedRef<SHorizontalBox> InButtonRow)
{
	// Extension-contributed toggle buttons go first (left side of the row).
	for (const TSharedRef<IUAFPreviewExtension>& Extension : Extensions)
	{
		TSharedPtr<SWidget> Button = Extension->BuildToggleButton();
		if (Button.IsValid())
		{
			InButtonRow->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(2.f, 0.f))
			[
				Button.ToSharedRef()
			];
		}
	}

	// Thin vertical separator before the BG opacity control.
	InButtonRow->AddSlot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(FMargin(8.f, 2.f, 4.f, 2.f))
	[
		SNew(SBox)
		.WidthOverride(1.f)
		.HeightOverride(12.f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor::White.CopyWithNewOpacity(0.2f))
		]
	];

	// Background opacity controls
	InButtonRow->AddSlot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(FMargin(2.f, 0.f))
	[
		SNew(STextBlock)
		.Text_Lambda([this]() -> FText
		{
			const int32 Pct = FMath::RoundToInt(GetOverlayBackgroundAlpha() * 100.f);
			return FText::Format(LOCTEXT("BgOpPctFmt", "Transparency: {0}%"), FText::AsNumber(Pct));
		})
		.TextStyle(FAppStyle::Get(), "SmallText")
		.ColorAndOpacity(FLinearColor::White)
	];

	InButtonRow->AddSlot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(FMargin(4.f, 0.f, 2.f, 0.f))
	[
		SNew(SBox)
		.WidthOverride(80.f)
		[
			SNew(SSlider)
			.MinValue(0.f)
			.MaxValue(1.f)
			.StepSize(0.1f)
			.MouseUsesStep(true)
			.Value_Lambda([this]() { return GetOverlayBackgroundAlpha(); })
			.OnValueChanged_Lambda([this](float NewValue)
			{
				const float Snapped = FMath::RoundToFloat(NewValue * 10.f) / 10.f;
				SetOverlayBackgroundAlpha(Snapped);
			})
		]
	];
}

void IUAFAssetViewportTimelinePreview::OnPopulateTransportControls(TSharedRef<SHorizontalBox> InTransportRow)
{
	FEditorWidgetsModule& EditorWidgetsModule = FModuleManager::LoadModuleChecked<FEditorWidgetsModule>("EditorWidgets");

	FTransportControlArgs TransportControlArgs;
	TransportControlArgs.OnForwardPlay     = FOnClicked::CreateSP(this, &IUAFAssetViewportTimelinePreview::OnClick_Forward);
	TransportControlArgs.OnBackwardPlay    = FOnClicked::CreateSP(this, &IUAFAssetViewportTimelinePreview::OnClick_Backward);
	TransportControlArgs.OnForwardStep     = FOnClicked::CreateSP(this, &IUAFAssetViewportTimelinePreview::OnClick_ForwardStep);
	TransportControlArgs.OnBackwardStep    = FOnClicked::CreateSP(this, &IUAFAssetViewportTimelinePreview::OnClick_BackwardStep);
	TransportControlArgs.OnForwardEnd      = FOnClicked::CreateSP(this, &IUAFAssetViewportTimelinePreview::OnClick_ForwardEnd);
	TransportControlArgs.OnBackwardEnd     = FOnClicked::CreateSP(this, &IUAFAssetViewportTimelinePreview::OnClick_BackwardEnd);
	TransportControlArgs.OnToggleLooping   = FOnClicked::CreateSP(this, &IUAFAssetViewportTimelinePreview::OnClick_ToggleLoop);
	TransportControlArgs.OnGetLooping      = FOnGetLooping::CreateLambda([this]() { return IsLooping(); });
	TransportControlArgs.OnGetPlaybackMode = FOnGetPlaybackMode::CreateLambda([this]() -> EPlaybackMode::Type
	{
		if (IsPlaying())
		{
			return IsReverse() ? EPlaybackMode::PlayingReverse : EPlaybackMode::PlayingForward;
		}
		return EPlaybackMode::Stopped;
	});

	InTransportRow->AddSlot()
	.AutoWidth()
	.HAlign(HAlign_Center)
	.VAlign(VAlign_Center)
	[
		EditorWidgetsModule.CreateTransportControl(TransportControlArgs)
	];

	// Play speed dropdown: 0.25x / 0.5x / 1x / 2x
	InTransportRow->AddSlot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(FMargin(6.f, 0.f, 0.f, 0.f))
	[
		SNew(SComboButton)
		.HasDownArrow(true)
		.ButtonStyle(FAppStyle::Get(), "SimpleButton")
		.ForegroundColor(FLinearColor::White)
		.ButtonContent()
		[
			SNew(STextBlock)
			.Text_Lambda([this]() -> FText
			{
				return FText::Format(LOCTEXT("PlayRateDisplay", "{0}x"), FText::AsNumber(GetPlayRate()));
			})
			.TextStyle(FAppStyle::Get(), "SmallText")
			.ColorAndOpacity(FLinearColor::White)
		]
		.OnGetMenuContent(FOnGetContent::CreateLambda([this]() -> TSharedRef<SWidget>
		{
			static const float PlayRates[] = { 0.25f, 0.5f, 1.0f, 2.0f };

			FMenuBuilder MenuBuilder(true, nullptr);
			for (float Rate : PlayRates)
			{
				MenuBuilder.AddMenuEntry(
					FText::Format(LOCTEXT("PlayRateEntry", "{0}x"), FText::AsNumber(Rate)),
					FText::GetEmpty(),
					FSlateIcon(),
					FUIAction(FExecuteAction::CreateLambda([this, Rate]()
					{
						SetPlayRate(Rate);
					}))
				);
			}
			return MenuBuilder.MakeWidget();
		}))
	];
}

FReply IUAFAssetViewportTimelinePreview::OnClick_Forward()
{
	const bool bIsReverse = IsReverse();
	const bool bIsPlaying = IsPlaying();

	if (bIsReverse && bIsPlaying)
	{
		// Was playing in reverse - flip to forward without stopping
		SetReverse(false);
	}
	else if (bIsPlaying)
	{
		// Already playing forward - pause
		SetPlaying(false);
	}
	else
	{
		// Stopped - start playing forward from the beginning if at the end
		if (GetCurrentTime() >= GetLength())
		{
			SetCurrentTime(0.0f);
		}
		SetReverse(false);
		SetPlaying(true);
	}
	return FReply::Handled();
}

FReply IUAFAssetViewportTimelinePreview::OnClick_Backward()
{
	const bool bIsReverse = IsReverse();
	const bool bIsPlaying = IsPlaying();

	if (!bIsReverse && bIsPlaying)
	{
		// Playing forward - flip to reverse
		SetReverse(true);
	}
	else if (bIsPlaying)
	{
		// Already playing in reverse - pause
		SetPlaying(false);
	}
	else
	{
		// Stopped - jump to end and play in reverse if at start
		if (GetCurrentTime() <= 0.0f)
		{
			SetCurrentTime(GetLength());
		}
		SetPlaying(true);
		SetReverse(true);
	}
	return FReply::Handled();
}

FReply IUAFAssetViewportTimelinePreview::OnClick_ForwardStep()
{
	SetPlaying(false);
	StepForward();
	return FReply::Handled();
}

FReply IUAFAssetViewportTimelinePreview::OnClick_BackwardStep()
{
	SetPlaying(false);
	StepBackward();
	return FReply::Handled();
}

FReply IUAFAssetViewportTimelinePreview::OnClick_ForwardEnd()
{
	SetPlaying(false);
	SetCurrentTime(GetLength());
	return FReply::Handled();
}

FReply IUAFAssetViewportTimelinePreview::OnClick_BackwardEnd()
{
	SetPlaying(false);
	SetCurrentTime(0.f);
	return FReply::Handled();
}

FReply IUAFAssetViewportTimelinePreview::OnClick_ToggleLoop()
{
	SetLooping(!IsLooping());
	return FReply::Handled();
}


//////////////////////////////////////////////////////////////////////////

} // namespace UE::UAF::Editor

#undef LOCTEXT_NAMESPACE
