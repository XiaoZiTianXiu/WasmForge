// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Common/AssetPreview/Extensions/UAFCurvePanelExtension.h"

#include "Animation/AnimCurveTypes.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Common/AssetPreview/IUAFAssetViewportTimelinePreview.h"
#include "Curves/RichCurve.h"
#include "Fonts/FontMeasure.h"
#include "Fonts/SlateFontInfo.h"
#include "Framework/Application/SlateApplication.h"
#include "Internationalization/Text.h"
#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#include "Common/AssetPreview/Widgets/Shared/SMouseWheelHandler.h"

#define LOCTEXT_NAMESPACE "FUAFCurvePanelExtension"

namespace UE::UAF::Editor
{

namespace
{

/**
 * Lightweight FRichCurve drawer that bypasses FCurveEditor / SCurveViewerPanel. 
 * Avoids creating an undo client and dealing with retainer rendering (Don't need, no keyframes).
 */
class SSimpleCurveViewer : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SSimpleCurveViewer) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs,
		const FRichCurve* InCurve,
		float InInputMax,
		float InValueMin,
		float InValueMax)
	{
		Curve = InCurve;
		InputMax = InInputMax;
		ValueMin = InValueMin;
		ValueMax = InValueMax;
		CurveColor = FLinearColor::White;
	}

	void SetCurveColor(FLinearColor NewColor)
	{
		CurveColor = NewColor;
		Invalidate(EInvalidateWidgetReason::Paint);
	}

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
	{
		if (!Curve || InputMax <= 0.f)
		{
			return LayerId;
		}

		const float Width = static_cast<float>(AllottedGeometry.GetLocalSize().X);
		const float Height = static_cast<float>(AllottedGeometry.GetLocalSize().Y);
		if (Width <= 0.f || Height <= 0.f)
		{
			return LayerId;
		}

		const float ValueRange = ValueMax - ValueMin;
		if (ValueRange <= SMALL_NUMBER)
		{
			return LayerId;
		}

		// Rebuild only when the geometry that drives sample positions has changed.
		if (Width != CachedWidth || Height != CachedHeight)
		{
			// ~1 sample per 2 pixels.
			const int32 NumSamples = FMath::Clamp(FMath::FloorToInt(Width * 0.5f), 64, 400);
			CachedPoints.Reset(NumSamples);
			for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
			{
				const float SampleTime = (static_cast<float>(SampleIndex) / static_cast<float>(NumSamples - 1)) * InputMax;
				const float Value = Curve->Eval(SampleTime);
				const float PixelX = (SampleTime / InputMax) * Width;
				const float NormalizedY = (Value - ValueMin) / ValueRange;
				const float PixelY = Height * (1.f - NormalizedY);
				CachedPoints.Add(FVector2D(PixelX, PixelY));
			}
			CachedWidth = Width;
			CachedHeight = Height;
		}

		const ESlateDrawEffect Effects = ShouldBeEnabled(bParentEnabled) ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;
		FSlateDrawElement::MakeLines(
			OutDrawElements, LayerId,
			AllottedGeometry.ToPaintGeometry(),
			CachedPoints, Effects, CurveColor, /*bAntialias=*/true, /*Thickness=*/1.5f);

		return LayerId + 1;
	}

	virtual FVector2D ComputeDesiredSize(float) const override
	{
		return FVector2D(0.f, 0.f);
	}

private:
	const FRichCurve* Curve = nullptr;
	float InputMax = 1.f;
	float ValueMin = 0.f;
	float ValueMax = 1.f;
	FLinearColor CurveColor = FLinearColor::White;

	mutable TArray<FVector2D> CachedPoints;
	mutable float CachedWidth = -1.f;
	mutable float CachedHeight = -1.f;
};


/**
 * Min / Max Labels for the curve viewer. 
 * Generally designed to match persona (Private, we don't want a dependency anyway).
 */
class SCurveBoundsOverlay : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SCurveBoundsOverlay) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, double InInputMin, double InInputMax, double InValueMin, double InValueMax)
	{
		TopLeftLabel = FText::AsNumber(InValueMax);
		TopRightLabel = FText::AsNumber(InValueMax);
		BottomLeftLabel = FText::AsNumber(InValueMin);
		BottomRightLabel = FText::AsNumber(InValueMin);
	}

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
	{
		constexpr float LabelOffsetPx = 2.0f;
		const float Width = static_cast<float>(AllottedGeometry.GetLocalSize().X);
		const float Height = static_cast<float>(AllottedGeometry.GetLocalSize().Y);
		static const FSlateFontInfo FontInfo = FCoreStyle::GetDefaultFontStyle("Regular", 8);
		TSharedRef<FSlateFontMeasure> FontMeasureService = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		const ESlateDrawEffect DrawEffects = ShouldBeEnabled(bParentEnabled) ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;

		auto DrawLabel = [&AllottedGeometry, &LayerId, &OutDrawElements, DrawEffects](const FText& InText, const FPaintGeometry& InLabelGeometry)
		{
			FSlateDrawElement::MakeText(
				OutDrawElements, LayerId, InLabelGeometry, InText, FontInfo,
				DrawEffects, FLinearColor::White.CopyWithNewOpacity(0.65f));
		};

		DrawLabel(TopLeftLabel, AllottedGeometry.ToPaintGeometry(FSlateLayoutTransform(FVector2D(LabelOffsetPx, LabelOffsetPx))));

		FVector2D LabelSize = FontMeasureService->Measure(TopRightLabel, FontInfo);
		DrawLabel(TopRightLabel, AllottedGeometry.ToPaintGeometry(FSlateLayoutTransform(FVector2D(Width - (LabelSize.X + LabelOffsetPx), LabelOffsetPx))));

		LabelSize = FontMeasureService->Measure(BottomLeftLabel, FontInfo);
		DrawLabel(BottomLeftLabel, AllottedGeometry.ToPaintGeometry(FSlateLayoutTransform(FVector2D(LabelOffsetPx, Height - (LabelSize.Y + LabelOffsetPx)))));

		LabelSize = FontMeasureService->Measure(BottomRightLabel, FontInfo);
		DrawLabel(BottomRightLabel, AllottedGeometry.ToPaintGeometry(FSlateLayoutTransform(FVector2D(Width - (LabelSize.X + LabelOffsetPx), Height - (LabelSize.Y + LabelOffsetPx)))));

		return LayerId + 1;
	}

	virtual FVector2D ComputeDesiredSize(float) const override
	{
		return FVector2D(8.0f, 8.0f);
	}

private:
	FText TopLeftLabel;
	FText TopRightLabel;
	FText BottomLeftLabel;
	FText BottomRightLabel;
};


/**
 * Hover-aware wrapper for a curve row. Boosts curve transprency on hover.
 */
class SCurveRowContainer : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCurveRowContainer) {}
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, TSharedRef<SSimpleCurveViewer> InCurveViewer, const FLinearColor& InBaseColor)
	{
		CurveViewer = InCurveViewer;
		BaseColor = InBaseColor;

		ChildSlot
		[
			InArgs._Content.Widget
		];
	}

	virtual void OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		SCompoundWidget::OnMouseEnter(MyGeometry, MouseEvent);
		SetCurveOpacity(1.0f);
	}

	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override
	{
		SCompoundWidget::OnMouseLeave(MouseEvent);
		SetCurveOpacity(0.6f);
	}

private:
	void SetCurveOpacity(float Alpha)
	{
		TSharedPtr<SSimpleCurveViewer> Viewer = CurveViewer.Pin();
		if (Viewer.IsValid())
		{
			Viewer->SetCurveColor(BaseColor.CopyWithNewOpacity(Alpha));
		}
	}

	TWeakPtr<SSimpleCurveViewer> CurveViewer;
	FLinearColor BaseColor;
};

} // anonymous namespace


FUAFCurvePanelExtension::FUAFCurvePanelExtension(TWeakPtr<IUAFAssetViewportTimelinePreview> InTimeline)
	: WeakTimeline(InTimeline)
{
}

void FUAFCurvePanelExtension::OnAssetChanged()
{
	if (TSharedPtr<IUAFAssetViewportTimelinePreview> Timeline = WeakTimeline.Pin())
	{
		WeakAnimSequence = Cast<UAnimSequence>(Timeline->GetCurrentAsset());
	}
	else
	{
		WeakAnimSequence = nullptr;
	}

	CurvePanelState = ECurvePanelState::Hidden;
	CurveDisplayIndex = 0;
	if (CurvePanelBox.IsValid())
	{
		CurvePanelBox->SetVisibility(EVisibility::Collapsed);
	}
}

TSharedPtr<SWidget> FUAFCurvePanelExtension::BuildToggleButton()
{
	return SNew(SButton)
		.ButtonStyle(FAppStyle::Get(), "SimpleButton")
		.OnClicked(FOnClicked::CreateSP(this, &FUAFCurvePanelExtension::OnCurvesButtonClicked))
		[
			SNew(STextBlock)
			.Text(LOCTEXT("CurvesButton", "Curves"))
			.TextStyle(FAppStyle::Get(), "SmallText")
			.ColorAndOpacity(FLinearColor::White)
		];
}

TSharedPtr<SWidget> FUAFCurvePanelExtension::BuildExpansionPanel()
{
	SAssignNew(CurvePanelBox, SBox)
		.Visibility(EVisibility::Collapsed)
		.HeightOverride(60.f);
	return CurvePanelBox;
}

FReply FUAFCurvePanelExtension::OnCurvesButtonClicked()
{
	switch (CurvePanelState)
	{
		case ECurvePanelState::Hidden:
			CurvePanelState = ECurvePanelState::OneCurve;
			break;
		case ECurvePanelState::OneCurve:
			CurvePanelState = ECurvePanelState::AllCurves;
			break;
		case ECurvePanelState::AllCurves:
			CurvePanelState = ECurvePanelState::Hidden;
			CurveDisplayIndex = 0;
			break;
	}
	RefreshCurvePanel();
	return FReply::Handled();
}

void FUAFCurvePanelExtension::RefreshCurvePanel()
{
	if (!CurvePanelBox.IsValid())
	{
		return;
	}

	if (CurvePanelState == ECurvePanelState::Hidden)
	{
		CurvePanelBox->SetVisibility(EVisibility::Collapsed);
		return;
	}

	UAnimSequence* AnimSequence = WeakAnimSequence.Get();
	if (!AnimSequence || !AnimSequence->GetDataModel())
	{
		CurvePanelBox->SetVisibility(EVisibility::Collapsed);
		return;
	}

	const TArray<FFloatCurve>& FloatCurves = AnimSequence->GetDataModel()->GetFloatCurves();
	if (FloatCurves.IsEmpty())
	{
		CurvePanelBox->SetVisibility(EVisibility::Collapsed);
		return;
	}

	float LabelWidth = 100.f;
	if (TSharedPtr<IUAFAssetViewportTimelinePreview> Timeline = WeakTimeline.Pin())
	{
		LabelWidth = Timeline->GetExtensionLabelWidth();
	}

	const float AnimLength = AnimSequence->GetPlayLength();

	int32 StartIndex = 0;
	int32 NumCurves = FloatCurves.Num();
	if (CurvePanelState == ECurvePanelState::OneCurve)
	{
		CurveDisplayIndex = FMath::Clamp(CurveDisplayIndex, 0, FloatCurves.Num() - 1);
		StartIndex = CurveDisplayIndex;
		NumCurves = 1;
	}

	TSharedRef<SVerticalBox> CurveRows = SNew(SVerticalBox);

	for (int32 CurveIndex = StartIndex; CurveIndex < StartIndex + NumCurves; ++CurveIndex)
	{
		const FFloatCurve& FloatCurve = FloatCurves[CurveIndex];
		const FLinearColor CurveColor = FloatCurve.GetColor();

		// Label curve min / max
		float RawValueMin = 0.f;
		float RawValueMax = 0.f;
		FloatCurve.FloatCurve.GetValueRange(RawValueMin, RawValueMax);

		// Pad value range so flat curves don't collapse to a single line at the row's center.
		const float ValueSpan = RawValueMax - RawValueMin;
		const float ValuePadding = (ValueSpan > SMALL_NUMBER) ? ValueSpan * 0.2f : 1.f;
		const float ValueMin = RawValueMin - ValuePadding;
		const float ValueMax = RawValueMax + ValuePadding;

		TSharedRef<SSimpleCurveViewer> CurveViewer = SNew(SSimpleCurveViewer,
			&FloatCurve.FloatCurve, AnimLength, ValueMin, ValueMax);
		CurveViewer->SetCurveColor(CurveColor.CopyWithNewOpacity(0.6f));

		// Color curve row backgrounds desaturated similar to persona
		const FLinearColor RowBgColor = CurveColor.Desaturate(0.75f);
		const FName CurveName = FloatCurve.GetName();

		CurveRows->AddSlot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)

			// Curve Label
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SBox)
				.WidthOverride(LabelWidth)
				.HeightOverride(32.f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(SBox)
						.WidthOverride(6.f)
						[
							SNew(SColorBlock)
							.Color(CurveColor)
						]
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					.VAlign(VAlign_Center)
					.Padding(FMargin(4.f, 0.f, 0.f, 0.f))
					[
						SNew(STextBlock)
						.Text(FText::FromName(CurveName))
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
						.ColorAndOpacity(FLinearColor::White)
					]
				]
			]

			// Curve Container
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			[
				SNew(SCurveRowContainer, CurveViewer, CurveColor)
				[
					SNew(SBox)
					.HeightOverride(32.f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush("AnimTimeline.Outliner.DefaultBorder"))
						.BorderBackgroundColor(RowBgColor)
						.Padding(0.f)
						[
							SNew(SOverlay)
							+ SOverlay::Slot()
							[
								CurveViewer
							]
							+ SOverlay::Slot()
							[
								SNew(SCurveBoundsOverlay, 0., (double)AnimLength, (double)ValueMin, (double)ValueMax)
							]
						]
					]
				]
			]
		];
	}

	TSharedRef<SMouseWheelHandler> ScrollWrapper = SNew(SMouseWheelHandler)
	[ 
		CurveRows 
	];
	ScrollWrapper->OnScrollUp = FSimpleDelegate::CreateSP(this, &FUAFCurvePanelExtension::CycleCurveBackward);
	ScrollWrapper->OnScrollDown = FSimpleDelegate::CreateSP(this, &FUAFCurvePanelExtension::CycleCurveForward);

	// Vertical-arrow cursor only when scrolling will actually cycle a curve.
	if (CurvePanelState == ECurvePanelState::OneCurve && FloatCurves.Num() > 1)
	{
		ScrollWrapper->SetCursor(EMouseCursor::ResizeUpDown);
	}

	const float PanelHeight = static_cast<float>(NumCurves) * 32.f;
	CurvePanelBox->SetHeightOverride(PanelHeight);
	CurvePanelBox->SetContent(ScrollWrapper);
	CurvePanelBox->SetVisibility(EVisibility::Visible);
}

void FUAFCurvePanelExtension::CycleCurveForward()
{
	if (CurvePanelState != ECurvePanelState::OneCurve)
	{
		return;
	}
	UAnimSequence* Sequence = WeakAnimSequence.Get();
	if (!Sequence || !Sequence->GetDataModel())
	{
		return;
	}
	const int32 Total = Sequence->GetDataModel()->GetFloatCurves().Num();
	if (Total <= 1)
	{
		return;
	}
	CurveDisplayIndex = (CurveDisplayIndex + 1) % Total;
	RefreshCurvePanel();
}

void FUAFCurvePanelExtension::CycleCurveBackward()
{
	if (CurvePanelState != ECurvePanelState::OneCurve)
	{
		return;
	}
	UAnimSequence* Sequence = WeakAnimSequence.Get();
	if (!Sequence || !Sequence->GetDataModel())
	{
		return;
	}
	const int32 Total = Sequence->GetDataModel()->GetFloatCurves().Num();
	if (Total <= 1)
	{
		return;
	}
	CurveDisplayIndex = (CurveDisplayIndex - 1 + Total) % Total;
	RefreshCurvePanel();
}

} // namespace UE::UAF::Editor

#undef LOCTEXT_NAMESPACE
