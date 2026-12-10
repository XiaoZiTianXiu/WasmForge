// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAnimGenOfflineSimpleViewProgress.h"
#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflineModule.h"
#include "ISequencer.h"
#include "Math/UnrealMathUtility.h"
#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"
#include "Styling/StyleColors.h"

namespace UE::AnimGenOffline
{
	void SAnimGenOfflineSimpleViewProgress::Construct(const FArguments& InArgs, TSharedRef<ISequencer> InSequencer)
	{
		WeakSequencer = InSequencer;
		SetVisibility(EVisibility::HitTestInvisible);
		SetClipping(EWidgetClipping::ClipToBounds);
		SetCanTick(true);
	}

	FVector2D SAnimGenOfflineSimpleViewProgress::ComputeDesiredSize(float LayoutScaleMultiplier) const
	{
		return FVector2D::ZeroVector;
	}

	void SAnimGenOfflineSimpleViewProgress::Tick(const FGeometry& AllottedGeometry, double CurrentTime, float DeltaTime)
	{
		const bool bWasGenerating = bGenerating;
		bGenerating = false;
		const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
		const FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
		if (Sequencer.IsValid() && Sequencer->IsSimpleView() && Manager)
		{
			const TOptional<FAnimGenOfflineGenerationManager::FProgressSnapshot> Snapshot = Manager->GetProgressForSequencer(*Sequencer);
			if (Snapshot.IsSet())
			{
				bGenerating = true;
				DisplayedProgress = ProgressSmoothing.Update(Snapshot->Progress, Snapshot->JobSerial, CurrentTime);
			}
		}

		if (bGenerating)
		{
			if (!ActiveTimer.IsValid())
			{
				ActiveTimer = RegisterActiveTimer(0.0f, FWidgetActiveTimerDelegate::CreateSP(this, &SAnimGenOfflineSimpleViewProgress::KeepRepainting));
			}
		}
		else
		{
			ProgressSmoothing.Reset();
			if (ActiveTimer.IsValid())
			{
				UnRegisterActiveTimer(ActiveTimer.ToSharedRef());
				ActiveTimer.Reset();
			}
		}

		if (bGenerating || bWasGenerating)
		{
			Invalidate(EInvalidateWidgetReason::Paint);
		}
	}

	EActiveTimerReturnType SAnimGenOfflineSimpleViewProgress::KeepRepainting(double CurrentTime, float DeltaTime)
	{
		const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
		const FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
		if (!bGenerating || !Sequencer.IsValid() || !Sequencer->IsSimpleView() || !Manager ||
			!Manager->GetProgressForSequencer(*Sequencer).IsSet())
		{
			bGenerating = false;
			ProgressSmoothing.Reset();
			ActiveTimer.Reset();
			Invalidate(EInvalidateWidgetReason::Paint);
			return EActiveTimerReturnType::Stop;
		}
		return EActiveTimerReturnType::Continue;
	}

	int32 SAnimGenOfflineSimpleViewProgress::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
	{
		const FVector2D Size = AllottedGeometry.GetLocalSize();
		if (!bGenerating || Size.X <= 2.0f || Size.Y <= 0.0f)
		{
			return LayerId;
		}

		const ESlateDrawEffect DrawEffects = bParentEnabled ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;
		const FLinearColor ProgressColor = FStyleColors::AccentBlue.GetSpecifiedColor() * InWidgetStyle.GetColorAndOpacityTint();
		const FSlateBrush* Brush = FAppStyle::GetBrush("WhiteBrush");
		const float BarHeight = FMath::Min(3.0f, static_cast<float>(Size.Y));
		const float BarWidth = Size.X - 2.0f;
		const FVector2D BarOffset(1.0f, Size.Y - BarHeight);
		const float FilledWidth = BarWidth * DisplayedProgress;
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
			AllottedGeometry.ToPaintGeometry(FVector2D(BarWidth, BarHeight), FSlateLayoutTransform(BarOffset)),
			Brush, DrawEffects, FLinearColor(0.0f, 0.0f, 0.0f, 0.5f) * InWidgetStyle.GetColorAndOpacityTint());

		const float TrailWidth = 100.0f;
		const float ProgressEndX = BarOffset.X + FilledWidth;
		const float TrailStartX = FMath::Max(ProgressEndX - TrailWidth, 0.0f);
		const float VisibleTrailWidth = ProgressEndX - TrailStartX;
		if (FilledWidth > 0.0f && VisibleTrailWidth > 0.0f)
		{
			const float TrailMaxOpacity = 0.25f * ProgressColor.A;
			const float TrailStartOpacity = TrailMaxOpacity * (1.0f - VisibleTrailWidth / TrailWidth);
			TArray<FSlateGradientStop> GradientStops;
			GradientStops.Reserve(2);
			GradientStops.Emplace(FVector2D::ZeroVector, ProgressColor.CopyWithNewOpacity(TrailStartOpacity));
			GradientStops.Emplace(FVector2D(VisibleTrailWidth, 0.0f), ProgressColor.CopyWithNewOpacity(TrailMaxOpacity));
			FSlateDrawElement::MakeGradient(OutDrawElements, ++LayerId,
				AllottedGeometry.ToPaintGeometry(FVector2D(VisibleTrailWidth, Size.Y), FSlateLayoutTransform(FVector2D(TrailStartX, 0.0f))),
				MoveTemp(GradientStops), Orient_Vertical, DrawEffects);
		}

		FSlateDrawElement::MakeBox(OutDrawElements, ++LayerId,
			AllottedGeometry.ToPaintGeometry(FVector2D(FilledWidth, BarHeight), FSlateLayoutTransform(BarOffset)),
			Brush, DrawEffects, ProgressColor);
		return LayerId;
	}
}
