// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Common/AssetPreview/IUAFPreviewExtension.h"
#include "Input/Reply.h"

namespace UE::UAF::Editor
{

class IUAFAssetViewportTimelinePreview;
class IUAFViewportCameraController;

/**
 * Locks the camera to preview actor
 */
class FUAFCameraLockPreviewExtension : public IUAFPreviewExtension
{
public:

	FUAFCameraLockPreviewExtension(
		TWeakPtr<IUAFAssetViewportTimelinePreview> InTimeline,
		TWeakPtr<IUAFViewportCameraController> InCamera);

	//~ Begin IUAFPreviewExtension Interface
	virtual void Tick(float InDeltaSeconds) override;
	virtual TSharedPtr<SWidget> BuildToggleButton() override;
	//~ End IUAFPreviewExtension Interface

private:

	FReply OnLockCameraButtonClicked();

	/** Timeline preview ref, used to query playback state. */
	TWeakPtr<IUAFAssetViewportTimelinePreview> WeakTimeline;

	/** Camera controller ref. Reads tracked actor and reads/writes camera location. */
	TWeakPtr<IUAFViewportCameraController> WeakCamera;

	/** True when the camera should lock with the tracked actor during playback. */
	bool bCameraLocked = false;

	/** Last tracked actor world location captured by Tick, valid only while playing & locked. */
	FVector LastTrackedPosition = FVector::ZeroVector;

	/** Guards LastTrackedPosition. Cleared on pause/unlock/extension start so the next tick re-anchors. */
	bool bLastTrackedPositionValid = false;
};

} // namespace UE::UAF::Editor
