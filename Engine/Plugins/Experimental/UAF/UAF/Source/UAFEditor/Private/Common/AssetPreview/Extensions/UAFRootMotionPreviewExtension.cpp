// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Common/AssetPreview/Extensions/UAFRootMotionPreviewExtension.h"

#include "Common/AssetPreview/IUAFAssetViewportTimelinePreview.h"
#include "Common/AssetPreview/Extensions/IUAFRootMotionPreviewProvider.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "FUAFRootMotionPreviewExtension"

namespace UE::UAF::Editor
{

FUAFRootMotionPreviewExtension::FUAFRootMotionPreviewExtension(
	TWeakPtr<IUAFAssetViewportTimelinePreview> InTimeline,
	TWeakPtr<IUAFRootMotionPreviewProvider> InRootMotionProvider)
	: WeakTimeline(InTimeline)
	, WeakRootMotionProvider(InRootMotionProvider)
{
}

void FUAFRootMotionPreviewExtension::OnRegistered()
{
	if (TSharedPtr<IUAFRootMotionPreviewProvider> RootMotionProvider = WeakRootMotionProvider.Pin())
	{
		RootMotionProvider->SetRootMotionMode(RootMotionMode);
	}
}

void FUAFRootMotionPreviewExtension::OnAssetChanged()
{
	TSharedPtr<IUAFAssetViewportTimelinePreview> Timeline = WeakTimeline.Pin();
	TSharedPtr<IUAFRootMotionPreviewProvider> RootMotionProvider = WeakRootMotionProvider.Pin();
	if (!Timeline.IsValid() || !RootMotionProvider.IsValid())
	{
		return;
	}

	// Re-apply mode after the reset since enabling preview may have reset internal state.
	RootMotionProvider->ResetPreviewTransform();
	RootMotionProvider->SetRootMotionMode(RootMotionMode);

	RootMotionProvider->GetTrajectorySamples(TrajectorySamples);

	if (bFloorHiddenForRootMotion)
	{
		Timeline->SetPreviewFloorVisible(true);
		bFloorHiddenForRootMotion = false;
	}
}

void FUAFRootMotionPreviewExtension::Tick(float InDeltaSeconds)
{
	TSharedPtr<IUAFAssetViewportTimelinePreview> Timeline = WeakTimeline.Pin();
	TSharedPtr<IUAFRootMotionPreviewProvider> RootMotionProvider = WeakRootMotionProvider.Pin();
	if (!Timeline.IsValid() || !RootMotionProvider.IsValid())
	{
		return;
	}

	// No-op when mode == Ignore.
	RootMotionProvider->ConsumeRootMotion();

	// Non-persistent debug lines auto-flush at frame end. Redrawing every tick keeps them visible.
	if (RootMotionMode != EUAFRootMotionPreviewMode::Ignore && !TrajectorySamples.IsEmpty())
	{
		UWorld* World = Timeline->GetPreviewWorld();
		if (World && RootMotionProvider->DoesCurrentAssetHaveRootMotion())
		{
			const int32 NumSamples = TrajectorySamples.Num() - 1;
			const float AnimLength = Timeline->GetLength();
			const float CurrentTime = Timeline->GetCurrentTime();
			const FTransform ReferenceTransform = RootMotionProvider->GetRootMotionReferenceTransform();
			const FVector ReferenceLocation = ReferenceTransform.GetLocation();

			// Hide the floor when the trajectory dips underground so it doesn't occlude the character.
			{
				constexpr float FloorHideZThreshold = -10.f;
				const float FloatIndex = (AnimLength > 0.f) ? ((CurrentTime / AnimLength) * static_cast<float>(NumSamples)) : 0.f;
				const int32 PrevIdx = FMath::Clamp(FMath::FloorToInt(FloatIndex), 0, NumSamples);
				const int32 NextIdx = FMath::Clamp(FMath::CeilToInt(FloatIndex),  0, NumSamples);
				const float PrevWorldZ = ReferenceLocation.Z + TrajectorySamples[PrevIdx].DeltaTransform.GetLocation().Z;
				const float NextWorldZ = ReferenceLocation.Z + TrajectorySamples[NextIdx].DeltaTransform.GetLocation().Z;
				const bool bShouldHide = (PrevWorldZ < FloorHideZThreshold) || (NextWorldZ < FloorHideZThreshold);
				if (bShouldHide != bFloorHiddenForRootMotion)
				{
					Timeline->SetPreviewFloorVisible(!bShouldHide);
					bFloorHiddenForRootMotion = bShouldHide;
				}
			}

			// Draw transform axis's periodically to indicate orientation along root motion
			const float SamplingFrameRate = Timeline->GetSamplingFrameRate();
			const float AxisInterval = (SamplingFrameRate > 0.f) ? (5.f / SamplingFrameRate) : 0.2f;
			float NextAxisTime = 0.f;

			// ReferenceTransform updates every loop to anchor the next cycle's root motion. See: GetRootMotionReferenceTransform.
			static const FColor TrajectoryColor(0, 200, 255);
			FTransform PrevWorldTransform = ReferenceTransform;
			for (int32 SampleIndex = 0; SampleIndex <= NumSamples; ++SampleIndex)
			{
				const FUAFTrajectoryPreviewSample& Sample = TrajectorySamples[SampleIndex];
				const FTransform WorldTransform = Sample.DeltaTransform * ReferenceTransform;

				DrawDebugPoint(World, WorldTransform.GetLocation(), 4.f, TrajectoryColor, /*bPersistent=*/false);
				if (SampleIndex > 0)
				{
					DrawDebugLine(World, PrevWorldTransform.GetLocation(), WorldTransform.GetLocation(), TrajectoryColor, /*bPersistent=*/false, /*LifeTime=*/-1.f, /*DepthPriority=*/0, /*Thickness=*/0.5f);
				}

				// Use absolute root bone rotation rather than the root motion delta rotation. 
				// Bone orientation correctly shows capsule facing for backward/strafing animations
				const float SampleTime = (static_cast<float>(SampleIndex) / static_cast<float>(NumSamples)) * AnimLength;
				if (SampleTime >= NextAxisTime)
				{
					NextAxisTime += AxisInterval;
					const FQuat WorldRotation = ReferenceTransform.GetRotation() * Sample.RootBoneRotation;
					const FRotationMatrix RotationMatrix(WorldRotation.Rotator());
					constexpr float AxisScale = 8.f;

					// Left (+X) = red, Forward (+Y) = green, Up (+Z) = blue
					DrawDebugLine(World, WorldTransform.GetLocation(), WorldTransform.GetLocation() + RotationMatrix.GetScaledAxis(EAxis::X) * AxisScale, FColor::Red.WithAlpha(128),   /*bPersistent=*/false, /*LifeTime=*/-1.f, /*DepthPriority=*/0, /*Thickness=*/1.5f);
					DrawDebugLine(World, WorldTransform.GetLocation(), WorldTransform.GetLocation() + RotationMatrix.GetScaledAxis(EAxis::Y) * AxisScale, FColor::Green.WithAlpha(128), /*bPersistent=*/false, /*LifeTime=*/-1.f, /*DepthPriority=*/0, /*Thickness=*/1.5f);
					DrawDebugLine(World, WorldTransform.GetLocation(), WorldTransform.GetLocation() + RotationMatrix.GetScaledAxis(EAxis::Z) * AxisScale, FColor::Blue.WithAlpha(128),  /*bPersistent=*/false, /*LifeTime=*/-1.f, /*DepthPriority=*/0, /*Thickness=*/1.5f);
				}

				PrevWorldTransform = WorldTransform;
			}

			// Draw a sphere at capsule root to clearly visualize offset root (Ex: tilts / leans during arc runs)
			DrawDebugSphere(World, RootMotionProvider->GetCurrentRootLocation(), 5.f, 8, FColor::Black, /*bPersistent=*/false);

			// Draw world origin so we always have a frame of reference
			DrawDebugLine(World, FVector::ZeroVector, FVector::UnitX() * 24.0f, FColor::Black.WithAlpha(128), /*bPersistent=*/false, /*LifeTime=*/-1.f, /*DepthPriority=*/0, /*Thickness=*/1.0f);
			DrawDebugLine(World, FVector::ZeroVector, FVector::UnitY() * 24.0f, FColor::Black.WithAlpha(128), /*bPersistent=*/false, /*LifeTime=*/-1.f, /*DepthPriority=*/0, /*Thickness=*/1.0f);
			DrawDebugLine(World, FVector::ZeroVector, FVector::UnitZ() * 24.0f, FColor::Black.WithAlpha(128), /*bPersistent=*/false, /*LifeTime=*/-1.f, /*DepthPriority=*/0, /*Thickness=*/1.0f);
		}
	}
	else if (bFloorHiddenForRootMotion)
	{
		Timeline->SetPreviewFloorVisible(true);
		bFloorHiddenForRootMotion = false;
	}
}

FReply FUAFRootMotionPreviewExtension::OnRootMotionButtonClicked()
{
	switch (RootMotionMode)
	{
		case EUAFRootMotionPreviewMode::LoopAndReset:
			RootMotionMode = EUAFRootMotionPreviewMode::Loop;
			break;
		case EUAFRootMotionPreviewMode::Loop:
			RootMotionMode = EUAFRootMotionPreviewMode::Ignore;
			break;
		case EUAFRootMotionPreviewMode::Ignore:
			RootMotionMode = EUAFRootMotionPreviewMode::LoopAndReset;
			break;
	}

	// Restart from frame 0 on every toggle so users see the new mode's effect immediately.
	TSharedPtr<IUAFAssetViewportTimelinePreview> Timeline = WeakTimeline.Pin();
	TSharedPtr<IUAFRootMotionPreviewProvider> RootMotionProvider = WeakRootMotionProvider.Pin();

	if (RootMotionProvider.IsValid())
	{
		RootMotionProvider->ResetPreviewTransform();
		RootMotionProvider->SetRootMotionMode(RootMotionMode);
	}

	if (Timeline.IsValid())
	{
		Timeline->SetCurrentTime(0.f);
	}

	return FReply::Handled();
}

TSharedPtr<SWidget> FUAFRootMotionPreviewExtension::BuildToggleButton()
{
	return SNew(SButton)
		.ButtonStyle(FAppStyle::Get(), "SimpleButton")
		.OnClicked(FOnClicked::CreateSP(this, &FUAFRootMotionPreviewExtension::OnRootMotionButtonClicked))
		[
			SNew(STextBlock)
			.Text(TAttribute<FText>::CreateLambda([this]() -> FText
			{
				switch (RootMotionMode)
				{
					case EUAFRootMotionPreviewMode::LoopAndReset:
						return LOCTEXT("RootMotionOn", "Root Motion");
					case EUAFRootMotionPreviewMode::Loop:
						return LOCTEXT("RootMotionContinuous", "Root Motion (Continuous)");
					default:
						return LOCTEXT("RootMotionOff", "Root Motion (Off)");
				}
			}))
			.TextStyle(FAppStyle::Get(), "SmallText")
			.ColorAndOpacity(TAttribute<FSlateColor>::CreateLambda([this]() -> FSlateColor
			{
				const float Alpha = (RootMotionMode != EUAFRootMotionPreviewMode::Ignore) ? 1.f : 0.45f;
				return FSlateColor(FLinearColor::White.CopyWithNewOpacity(Alpha));
			}))
		];
}

} // namespace UE::UAF::Editor

#undef LOCTEXT_NAMESPACE
