// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Common/AssetPreview/Extensions/UAFCameraLockPreviewExtension.h"

#include "Common/AssetPreview/IUAFAssetViewportTimelinePreview.h"
#include "Common/AssetPreview/Extensions/IUAFViewportCameraController.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "FUAFCameraLockPreviewExtension"

namespace UE::UAF::Editor
{

FUAFCameraLockPreviewExtension::FUAFCameraLockPreviewExtension(
	TWeakPtr<IUAFAssetViewportTimelinePreview> InTimeline,
	TWeakPtr<IUAFViewportCameraController> InCamera)
	: WeakTimeline(InTimeline)
	, WeakCamera(InCamera)
{
}

/**
 * Note: No `OnAssetChanged` override is intentional: on asset switch, the next-tick delta
 * against the stale LastTrackedPosition lets the camera preserve its relative offset
 */

void FUAFCameraLockPreviewExtension::Tick(float InDeltaSeconds)
{
	TSharedPtr<IUAFAssetViewportTimelinePreview> Timeline = WeakTimeline.Pin();
	TSharedPtr<IUAFViewportCameraController> Camera = WeakCamera.Pin();
	if (!Timeline.IsValid() || !Camera.IsValid())
	{
		bLastTrackedPositionValid = false;
		return;
	}

	const bool bShouldLock = bCameraLocked && Timeline->IsPlaying();
	if (!bShouldLock)
	{
		// Drop the anchor so the next eligible tick re-anchors rather than dumping a stale delta.
		bLastTrackedPositionValid = false;
		return;
	}

	const FVector TrackedNow = Camera->GetTrackedActorLocation();
	if (bLastTrackedPositionValid)
	{
		const FVector Delta = TrackedNow - LastTrackedPosition;
		if (!Delta.IsNearlyZero())
		{
			Camera->SetCameraLocation(Camera->GetCameraLocation() + Delta);
		}
	}
	LastTrackedPosition = TrackedNow;
	bLastTrackedPositionValid = true;
}

FReply FUAFCameraLockPreviewExtension::OnLockCameraButtonClicked()
{
	bCameraLocked = !bCameraLocked;
	bLastTrackedPositionValid = false;
	return FReply::Handled();
}

TSharedPtr<SWidget> FUAFCameraLockPreviewExtension::BuildToggleButton()
{
	return SNew(SButton)
		.ButtonStyle(FAppStyle::Get(), "SimpleButton")
		.OnClicked(FOnClicked::CreateSP(this, &FUAFCameraLockPreviewExtension::OnLockCameraButtonClicked))
		.ToolTipText(LOCTEXT("LockCameraTooltip", "Lock camera to follow the tracked actor during playback"))
		[
			SNew(STextBlock)
			.Text(TAttribute<FText>::CreateLambda([this]() -> FText
			{
				return bCameraLocked
					? LOCTEXT("CameraLockOn",  "Camera Lock")
					: LOCTEXT("CameraLockOff", "Camera Lock (Off)");
			}))
			.TextStyle(FAppStyle::Get(), "SmallText")
			.ColorAndOpacity(TAttribute<FSlateColor>::CreateLambda([this]() -> FSlateColor
			{
				const float Alpha = bCameraLocked ? 1.f : 0.45f;
				return FSlateColor(FLinearColor::White.CopyWithNewOpacity(Alpha));
			}))
		];
}

} // namespace UE::UAF::Editor

#undef LOCTEXT_NAMESPACE
