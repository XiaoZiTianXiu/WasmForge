// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Common/AssetPreview/Extensions/UAFNotifyPanelExtension.h"

#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimTypes.h"
#include "Common/AssetPreview/IUAFAssetViewportTimelinePreview.h"
#include "Fonts/SlateFontInfo.h"
#include "Internationalization/Text.h"
#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Text/STextBlock.h"

#include "Common/AssetPreview/Widgets/Shared/SMouseWheelHandler.h"

#define LOCTEXT_NAMESPACE "FUAFNotifyPanelExtension"

namespace UE::UAF::Editor
{

namespace
{

/** Read-only single-track notify viewer. */
class SAnimSequenceNotifyViewer : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAnimSequenceNotifyViewer) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const UAnimSequenceBase* InSequence, int32 InTrackIndex)
	{
		WeakSequence = InSequence;
		TrackIndex = InTrackIndex;

		SetToolTipText(TAttribute<FText>::CreateLambda([this]() { return HoveredTooltip; }));
	}

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
	{
		const UAnimSequenceBase* Sequence = WeakSequence.Get();
		if (!Sequence || !Sequence->AnimNotifyTracks.IsValidIndex(TrackIndex))
		{
			return LayerId;
		}

		const float AnimLength = Sequence->GetPlayLength();
		if (AnimLength <= 0.f)
		{
			return LayerId;
		}

		const float Width = static_cast<float>(AllottedGeometry.GetLocalSize().X);
		constexpr float TrackHeight = 24.0f;
		constexpr float BarVerticalPadding = 3.0f;
		constexpr float PinHalfSize = 6.0f;

		static const FSlateFontInfo FontInfo = FCoreStyle::GetDefaultFontStyle("Regular", 7);
		const ESlateDrawEffect Effects = ShouldBeEnabled(bParentEnabled) ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;

		const FSlateBrush* TrackBackgroundBrush = FAppStyle::GetBrush("WhiteBrush");
		const FLinearColor TrackColor = FLinearColor(0.35f, 0.35f, 0.35f, 0.4f);

		FSlateDrawElement::MakeBox(
			OutDrawElements, LayerId,
			AllottedGeometry.ToPaintGeometry(FVector2D(Width, TrackHeight), FSlateLayoutTransform(FVector2D(0.f, 0.f))),
			TrackBackgroundBrush, Effects, TrackColor);

		const TArray<FVector2D> SeparatorLine = { FVector2D(0.f, TrackHeight - 1.f), FVector2D(Width, TrackHeight - 1.f) };
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId,
			AllottedGeometry.ToPaintGeometry(), SeparatorLine, Effects,
			FLinearColor(0.1f, 0.1f, 0.1f, 0.3f));

		// @TODO: Consider switching to keyframe diamond for icon, instead of notify box styling
		const FSlateBrush* NotifyBoxBrush = FAppStyle::GetBrush("SpecialEditableTextImageNormal");

		const FAnimNotifyTrack& Track = Sequence->AnimNotifyTracks[TrackIndex];
		for (const FAnimNotifyEvent* NotifyPtr : Track.Notifies)
		{
			if (!NotifyPtr)
			{
				continue;
			}
			const FAnimNotifyEvent& Notify = *NotifyPtr;

			const float TriggerTime = Notify.GetTriggerTime();
			const float Duration = Notify.GetDuration();
			const float NodeX = (TriggerTime / AnimLength) * Width;

			// Per-event color, overridden by the notify class's editor color when one is bound.
			FLinearColor NodeColor = FLinearColor(Notify.NotifyColor);
			if (Notify.Notify)
			{
				NodeColor = Notify.Notify->GetEditorColor();
			}
			else if (Notify.NotifyStateClass)
			{
				NodeColor = Notify.NotifyStateClass->GetEditorColor();
			}

			if (Duration > 0.f)
			{
				const float EndX = (Notify.GetEndTriggerTime() / AnimLength) * Width;
				const float BarWidth = FMath::Max(EndX - NodeX, 2.f);
				const float BarY = BarVerticalPadding;
				const float BarHeight = TrackHeight - BarVerticalPadding * 2.f;

				FSlateDrawElement::MakeBox(
					OutDrawElements, LayerId + 1,
					AllottedGeometry.ToPaintGeometry(FVector2D(BarWidth, BarHeight), FSlateLayoutTransform(FVector2D(NodeX, BarY))),
					NotifyBoxBrush, Effects, NodeColor);
			}
			else
			{
				FSlateDrawElement::MakeBox(
					OutDrawElements, LayerId + 1,
					AllottedGeometry.ToPaintGeometry(
						FVector2D(PinHalfSize * 2.f, PinHalfSize * 2.f),
						FSlateLayoutTransform(FVector2D(NodeX - PinHalfSize, (TrackHeight - PinHalfSize * 2.f) * 0.5f))),
					NotifyBoxBrush, Effects, NodeColor);
			}

			const FString LabelString = Notify.NotifyName.IsNone()
				? (Notify.Notify ? Notify.Notify->GetClass()->GetName() : TEXT("Notify"))
				: Notify.NotifyName.ToString();

			FSlateDrawElement::MakeText(
				OutDrawElements, LayerId + 2,
				AllottedGeometry.ToPaintGeometry(FSlateLayoutTransform(FVector2D(NodeX + PinHalfSize + 2.f, BarVerticalPadding))),
				FText::FromString(LabelString),
				FontInfo, Effects, FLinearColor::Black);
		}

		return LayerId + 3;
	}

	virtual FVector2D ComputeDesiredSize(float) const override
	{
		return FVector2D(0.f, 24.f);
	}

	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		const UAnimSequenceBase* Sequence = WeakSequence.Get();
		if (!Sequence || !Sequence->AnimNotifyTracks.IsValidIndex(TrackIndex))
		{
			return FReply::Unhandled();
		}

		const float AnimLength = Sequence->GetPlayLength();
		if (AnimLength <= 0.f)
		{
			return FReply::Unhandled();
		}

		const FVector2D LocalPos = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
		const float Width = static_cast<float>(MyGeometry.GetLocalSize().X);
		constexpr float TrackHeight = 24.0f;
		constexpr float PinHalfSize = 6.0f;

		HoveredTooltip = FText::GetEmpty();

		const FAnimNotifyTrack& Track = Sequence->AnimNotifyTracks[TrackIndex];
		for (const FAnimNotifyEvent* NotifyPtr : Track.Notifies)
		{
			if (!NotifyPtr)
			{
				continue;
			}
			const FAnimNotifyEvent& Notify = *NotifyPtr;

			const float TriggerTime = Notify.GetTriggerTime();
			const float Duration = Notify.GetDuration();
			const float NodeX = (TriggerTime / AnimLength) * Width;

			float HitLeft;
			float HitRight;
			if (Duration > 0.f)
			{
				HitLeft = NodeX - PinHalfSize;
				HitRight = (Notify.GetEndTriggerTime() / AnimLength) * Width + PinHalfSize;
			}
			else
			{
				HitLeft = NodeX - PinHalfSize;
				HitRight = NodeX + PinHalfSize;
			}

			if (LocalPos.X >= HitLeft && LocalPos.X <= HitRight &&
				LocalPos.Y >= 0.f && LocalPos.Y <= TrackHeight)
			{
				const FText Frame = FText::AsNumber(Sequence->GetFrameAtTime(TriggerTime));
				const FText Seconds = FText::AsNumber(TriggerTime);
				if (Duration > 0.f)
				{
					HoveredTooltip = FText::Format(
						LOCTEXT("NotifyTipLong", "@ {0} sec (frame {1}) for {2} sec"),
						Seconds, Frame, FText::AsNumber(Duration));
				}
				else
				{
					HoveredTooltip = FText::Format(
						LOCTEXT("NotifyTipShort", "@ {0} sec (frame {1})"), Seconds, Frame);
				}
				break;
			}
		}

		return FReply::Unhandled();
	}

private:
	TWeakObjectPtr<const UAnimSequenceBase> WeakSequence;
	int32 TrackIndex = 0;
	FText HoveredTooltip;
};

} // anonymous namespace


FUAFNotifyPanelExtension::FUAFNotifyPanelExtension(TWeakPtr<IUAFAssetViewportTimelinePreview> InTimeline)
	: WeakTimeline(InTimeline)
{
}

void FUAFNotifyPanelExtension::OnAssetChanged()
{
	if (TSharedPtr<IUAFAssetViewportTimelinePreview> Timeline = WeakTimeline.Pin())
	{
		WeakAnimSequence = Cast<UAnimSequenceBase>(Timeline->GetCurrentAsset());
	}
	else
	{
		WeakAnimSequence = nullptr;
	}

	NotifyPanelState = ENotifyPanelState::Hidden;
	NotifyDisplayIndex = 0;
	if (NotifyPanelBox.IsValid())
	{
		NotifyPanelBox->SetVisibility(EVisibility::Collapsed);
	}
}

TSharedPtr<SWidget> FUAFNotifyPanelExtension::BuildToggleButton()
{
	return SNew(SButton)
		.ButtonStyle(FAppStyle::Get(), "SimpleButton")
		.OnClicked(FOnClicked::CreateSP(this, &FUAFNotifyPanelExtension::OnNotifiesButtonClicked))
		[
			SNew(STextBlock)
			.Text(LOCTEXT("NotifiesButton", "Notifies"))
			.TextStyle(FAppStyle::Get(), "SmallText")
			.ColorAndOpacity(FLinearColor::White)
		];
}

TSharedPtr<SWidget> FUAFNotifyPanelExtension::BuildExpansionPanel()
{
	SAssignNew(NotifyPanelBox, SBox)
		.Visibility(EVisibility::Collapsed)
		.HeightOverride(24.f);
	return NotifyPanelBox;
}

FReply FUAFNotifyPanelExtension::OnNotifiesButtonClicked()
{
	switch (NotifyPanelState)
	{
		case ENotifyPanelState::Hidden:
			NotifyPanelState = ENotifyPanelState::OneTrack;
			break;
		case ENotifyPanelState::OneTrack:
			NotifyPanelState = ENotifyPanelState::AllTracks;
			break;
		case ENotifyPanelState::AllTracks:
			NotifyPanelState = ENotifyPanelState::Hidden;
			NotifyDisplayIndex = 0;
			break;
	}
	RefreshNotifyPanel();
	return FReply::Handled();
}

void FUAFNotifyPanelExtension::RefreshNotifyPanel()
{
	if (!NotifyPanelBox.IsValid())
	{
		return;
	}

	if (NotifyPanelState == ENotifyPanelState::Hidden)
	{
		NotifyPanelBox->SetVisibility(EVisibility::Collapsed);
		return;
	}

	UAnimSequenceBase* AnimSequence = WeakAnimSequence.Get();
	if (!AnimSequence || AnimSequence->AnimNotifyTracks.IsEmpty())
	{
		NotifyPanelBox->SetVisibility(EVisibility::Collapsed);
		return;
	}

	const int32 TotalTracks = AnimSequence->AnimNotifyTracks.Num();
	int32 StartTrack = 0;
	int32 NumTracks = TotalTracks;
	if (NotifyPanelState == ENotifyPanelState::OneTrack)
	{
		NotifyDisplayIndex = FMath::Clamp(NotifyDisplayIndex, 0, TotalTracks - 1);
		StartTrack = NotifyDisplayIndex;
		NumTracks = 1;
	}

	// Align our label with timeline
	float LabelWidth = 100.f;
	if (TSharedPtr<IUAFAssetViewportTimelinePreview> Timeline = WeakTimeline.Pin())
	{
		LabelWidth = Timeline->GetExtensionLabelWidth();
	}

	TSharedRef<SVerticalBox> TrackRows = SNew(SVerticalBox);

	for (int32 TrackIndex = StartTrack; TrackIndex < StartTrack + NumTracks; ++TrackIndex)
	{
		const FText TrackName = FText::FromName(AnimSequence->AnimNotifyTracks[TrackIndex].TrackName);

		TrackRows->AddSlot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SBox)
				.WidthOverride(LabelWidth)
				.HeightOverride(24.f)
				.VAlign(VAlign_Center)
				.Padding(FMargin(4.f, 0.f, 0.f, 0.f))
				[
					SNew(STextBlock)
					.Text(TrackName)
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
					.ColorAndOpacity(FLinearColor::White)
				]
			]

			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			[
				SNew(SAnimSequenceNotifyViewer, AnimSequence, TrackIndex)
			]
		];
	}

	TSharedRef<SMouseWheelHandler> ScrollWrapper = SNew(SMouseWheelHandler)[ TrackRows ];
	ScrollWrapper->OnScrollUp = FSimpleDelegate::CreateSP(this, &FUAFNotifyPanelExtension::CycleNotifyBackward);
	ScrollWrapper->OnScrollDown = FSimpleDelegate::CreateSP(this, &FUAFNotifyPanelExtension::CycleNotifyForward);

	// Vertical-arrow cursor only when scrolling will actually cycle a track.
	if (NotifyPanelState == ENotifyPanelState::OneTrack && TotalTracks > 1)
	{
		ScrollWrapper->SetCursor(EMouseCursor::ResizeUpDown);
	}

	const float PanelHeight = static_cast<float>(NumTracks) * 24.f;
	NotifyPanelBox->SetHeightOverride(PanelHeight);
	NotifyPanelBox->SetContent(ScrollWrapper);
	NotifyPanelBox->SetVisibility(EVisibility::Visible);
}

void FUAFNotifyPanelExtension::CycleNotifyForward()
{
	if (NotifyPanelState != ENotifyPanelState::OneTrack)
	{
		return;
	}
	UAnimSequenceBase* Sequence = WeakAnimSequence.Get();
	if (!Sequence)
	{
		return;
	}
	const int32 NumTracks = Sequence->AnimNotifyTracks.Num();
	if (NumTracks <= 1)
	{
		return;
	}
	NotifyDisplayIndex = (NotifyDisplayIndex + 1) % NumTracks;
	RefreshNotifyPanel();
}

void FUAFNotifyPanelExtension::CycleNotifyBackward()
{
	if (NotifyPanelState != ENotifyPanelState::OneTrack)
	{
		return;
	}
	UAnimSequenceBase* Sequence = WeakAnimSequence.Get();
	if (!Sequence)
	{
		return;
	}
	const int32 NumTracks = Sequence->AnimNotifyTracks.Num();
	if (NumTracks <= 1)
	{
		return;
	}
	NotifyDisplayIndex = (NotifyDisplayIndex - 1 + NumTracks) % NumTracks;
	RefreshNotifyPanel();
}

} // namespace UE::UAF::Editor

#undef LOCTEXT_NAMESPACE
