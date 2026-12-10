// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Recording/RecordingIndicator.h"

#include "CoreGlobals.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/GenericApplication.h"
#include "Input/Reply.h"
#include "Internationalization/Text.h"
#include "Layout/Geometry.h"
#include "Math/Color.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Optional.h"
#include "Recording/RecordingFrameSource.h"
#include "Recording/SceneCaptureRecorder.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateLayoutTransform.h"
#include "SceneCaptureRecordingTypes.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SceneCaptureRecordingIndicator"

namespace UE::SceneCaptureToolset::Recording
{
	namespace
	{
		const FLinearColor IndicatorRed(0.9f, 0.05f, 0.05f, 1.f);

		/** Where the user last left the control window this session, so the next recording's window opens there. */
		TOptional<FVector2D> GLastRecordingWindowPosition;

		/** The control window's offset from the viewport's top-right corner, roughly its own width to the left. */
		const FVector2D WindowOffsetFromViewportCorner(-340.0, 40.0);

		/** A red frame on the inside edge of its slot. Inside rather than around, so it shows even in a fullscreen viewport. */
		class SRecordingBorder final : public SLeafWidget
		{
		public:
			SLATE_BEGIN_ARGS(SRecordingBorder)
			{
			}
			SLATE_END_ARGS()

			void Construct(const FArguments& InArgs)
			{
				SetVisibility(EVisibility::HitTestInvisible);
			}

			virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
				FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
			{
				constexpr float Thickness = 3.f;
				const FVector2f Size = AllottedGeometry.GetLocalSize();
				const FSlateBrush* Brush = FCoreStyle::Get().GetBrush("WhiteBrush");
				const auto DrawStrip = [&AllottedGeometry, &OutDrawElements, LayerId, Brush](FVector2f Position, FVector2f StripSize)
				{
					FSlateDrawElement::MakeBox(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(StripSize, FSlateLayoutTransform(Position)),
						Brush, ESlateDrawEffect::None, IndicatorRed);
				};
				DrawStrip(FVector2f(0.f, 0.f), FVector2f(Size.X, Thickness));
				DrawStrip(FVector2f(0.f, Size.Y - Thickness), FVector2f(Size.X, Thickness));
				DrawStrip(FVector2f(0.f, 0.f), FVector2f(Thickness, Size.Y));
				DrawStrip(FVector2f(Size.X - Thickness, 0.f), FVector2f(Thickness, Size.Y));
				return LayerId;
			}

		protected:
			/** Zero, since the border fills whatever slot it is given. */
			virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override
			{
				return FVector2D::ZeroVector;
			}
		};
	}

	FRecordingIndicator::FRecordingIndicator(IRecordingFrameSource& InSource)
		: Source(InSource)
	{
		Border = SNew(SOverlay)
			.Visibility(EVisibility::HitTestInvisible)
			+ SOverlay::Slot()
			.HAlign(HAlign_Fill)
			.VAlign(VAlign_Fill)
			[
				SNew(SRecordingBorder)
			];
		Source.AttachOverlay(Border.ToSharedRef());

		if (!FSlateApplication::IsInitialized())
		{
			return;
		}
		if (GIsEditor && !IsRunningCommandlet())
		{
			// A separate top-level window, which the frame grabber leaves out of the recording wherever it is dragged.
			Window = SNew(SWindow)
				.Title(LOCTEXT("RecordingWindowTitle", "Viewport recording"))
				.SizingRule(ESizingRule::Autosized)
				.SupportsMinimize(false)
				.SupportsMaximize(false)
				.HasCloseButton(false)
				.IsTopmostWindow(true)
				.FocusWhenFirstShown(false)
				.ActivationPolicy(EWindowActivationPolicy::Never)
				.AutoCenter(EAutoCenter::None)
				.ScreenPosition(GetInitialWindowPosition())
				[
					MakeControls()
				];
			// Swallows Alt+F4 and every other close request, so the window lives exactly as long as the recording.
			Window->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride::CreateLambda([](const TSharedRef<SWindow>&)
			{
			}));
			FSlateApplication::Get().AddWindow(Window.ToSharedRef(), /*bShowImmediately*/ true);
		}
		else
		{
			// No editor to host a window, so the controls go in the viewport's corner, where they are recorded.
			OverlayControls = SNew(SBox)
				.Visibility(EVisibility::SelfHitTestInvisible)
				.HAlign(HAlign_Right)
				.VAlign(VAlign_Top)
				.Padding(8.f)
				[
					SNew(SBorder)
					.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, 0.6f))
					[
						MakeControls()
					]
				];
			Source.AttachOverlay(OverlayControls.ToSharedRef());
		}
	}

	FRecordingIndicator::~FRecordingIndicator()
	{
		if (Window && FSlateApplication::IsInitialized())
		{
			GLastRecordingWindowPosition = FVector2D(Window->GetPositionInScreen());
			Window->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride());
			Window->RequestDestroyWindow();
		}
		if (OverlayControls)
		{
			Source.DetachOverlay(OverlayControls.ToSharedRef());
		}
		Source.DetachOverlay(Border.ToSharedRef());
	}

	void FRecordingIndicator::Update(const FSceneCaptureRecordingStatus& Status, float FinalizeFraction)
	{
		if (!StateText)
		{
			return;
		}
		// The "*" stands in for a recording dot; the red text carries the meaning.
		FString Text;
		if (Status.bFinalizing)
		{
			const int32 Percent = FMath::Clamp(FMath::FloorToInt32(FinalizeFraction * 100.f), 0, 100);
			Text = FText::Format(LOCTEXT("RecordingFinalizing", "* Finalizing {0}%"), FText::AsNumber(Percent)).ToString();
		}
		else
		{
			const int32 TotalSeconds = FMath::Max(0, FMath::FloorToInt32(Status.ElapsedSeconds));
			const FText Clock = FText::FromString(FString::Printf(TEXT("%02d:%02d"), TotalSeconds / 60, TotalSeconds % 60));
			Text = FText::Format(LOCTEXT("RecordingActive", "* Recording viewport {0}"), Clock).ToString();
		}
		// Set only on change, since STextBlock treats every new FText as a change and invalidates.
		if (Text != ShownText)
		{
			ShownText = Text;
			StateText->SetText(FText::FromString(ShownText));
		}
		if (StopButton)
		{
			StopButton->SetVisibility(Status.bFinalizing ? EVisibility::Collapsed : EVisibility::Visible);
		}
	}

	TSharedRef<SWidget> FRecordingIndicator::MakeControls()
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(8.f, 4.f)
			[
				SAssignNew(StateText, STextBlock)
				.ColorAndOpacity(IndicatorRed)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(4.f)
			[
				SAssignNew(StopButton, SButton)
				.Text(LOCTEXT("RecordingStop", "Stop"))
				.ToolTipText(LOCTEXT("RecordingStopTip", "Stop recording and keep the video"))
				.OnClicked_Lambda([]()
				{
					FSceneCaptureRecorder::Get().StopFromUser();
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(4.f)
			[
				SNew(SButton)
				.Text(LOCTEXT("RecordingCancel", "Cancel"))
				.ToolTipText(LOCTEXT("RecordingCancelTip", "Stop recording and discard the video"))
				.OnClicked_Lambda([]()
				{
					FSceneCaptureRecorder::Get().CancelFromUser();
					return FReply::Handled();
				})
			];
	}

	FVector2D FRecordingIndicator::GetInitialWindowPosition() const
	{
		if (GLastRecordingWindowPosition.IsSet())
		{
			return GLastRecordingWindowPosition.GetValue();
		}
		if (const TOptional<FVector2D> ViewportCorner = Source.GetViewportTopRightOnScreen())
		{
			return ViewportCorner.GetValue() + WindowOffsetFromViewportCorner;
		}
		FDisplayMetrics DisplayMetrics;
		FSlateApplication::Get().GetCachedDisplayMetrics(DisplayMetrics);
		const FPlatformRect& WorkArea = DisplayMetrics.PrimaryDisplayWorkAreaRect;
		return FVector2D(WorkArea.Right, WorkArea.Top) + WindowOffsetFromViewportCorner;
	}
}

#undef LOCTEXT_NAMESPACE
