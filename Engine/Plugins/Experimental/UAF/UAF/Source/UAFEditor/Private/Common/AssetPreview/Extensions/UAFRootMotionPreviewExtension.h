// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Common/AssetPreview/IUAFPreviewExtension.h"
#include "Common/AssetPreview/Extensions/IUAFRootMotionPreviewProvider.h"
#include "Input/Reply.h"

namespace UE::UAF::Editor
{

class IUAFAssetViewportTimelinePreview;
class IUAFRootMotionPreviewProvider;

/**
 * Provides support for continous, looping, and no root motion consumption
 * Also provides root motion visualization.
 */
class FUAFRootMotionPreviewExtension : public IUAFPreviewExtension
{
public:

	FUAFRootMotionPreviewExtension(
		TWeakPtr<IUAFAssetViewportTimelinePreview> InTimeline,
		TWeakPtr<IUAFRootMotionPreviewProvider> InRootMotionProvider);

	//~ Begin IUAFPreviewExtension Interface
	virtual void OnRegistered() override;
	virtual void OnAssetChanged() override;
	virtual void Tick(float InDeltaSeconds) override;
	virtual TSharedPtr<SWidget> BuildToggleButton() override;
	//~ End IUAFPreviewExtension Interface

private:

	/** Cycle between different root motion modes on click */
	FReply OnRootMotionButtonClicked();

	/** Timeline preview ref, used for playback queries, scene world access, and floor visibility. */
	TWeakPtr<IUAFAssetViewportTimelinePreview> WeakTimeline;

	/** Root motion provider ref, used for trajectory data and per-frame root motion mutations. */
	TWeakPtr<IUAFRootMotionPreviewProvider> WeakRootMotionProvider;

	/** User's requested root motion processing mode. Ignore = off. */
	EUAFRootMotionPreviewMode RootMotionMode = EUAFRootMotionPreviewMode::LoopAndReset;

	/** Working copy of trajectory samples, refreshed from the root motion provider on each asset change. */
	TArray<FUAFTrajectoryPreviewSample> TrajectorySamples;

	/** True while the floor has been hidden due to underground trajectory. */
	bool bFloorHiddenForRootMotion = false;
};

} // namespace UE::UAF::Editor
