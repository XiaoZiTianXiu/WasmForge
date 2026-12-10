// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Common/AssetPreview/IUAFPreviewExtension.h"
#include "Input/Reply.h"

class SBox;
class UAnimSequenceBase;

namespace UE::UAF::Editor
{

class IUAFAssetViewportTimelinePreview;

/**
 * Notify track viewer extension. Supports scroll to cycle between notify tracks
 * 
 * @TODO: Better UI / UX. Visualizing a instantaneous notify with little to no 
 * screen real estate for text is difficult.
 */
class FUAFNotifyPanelExtension : public IUAFPreviewExtension
{
public:

	FUAFNotifyPanelExtension(TWeakPtr<IUAFAssetViewportTimelinePreview> InTimeline);

	//~ Begin IUAFPreviewExtension Interface
	virtual void OnAssetChanged() override;
	virtual TSharedPtr<SWidget> BuildToggleButton() override;
	virtual TSharedPtr<SWidget> BuildExpansionPanel() override;
	virtual bool WantsPlaybackPositionOverlay() const override { return true; }
	//~ End IUAFPreviewExtension Interface

private:

	enum class ENotifyPanelState : uint8 
	{ 
		Hidden, 
		OneTrack, 
		AllTracks 
	};

	FReply OnNotifiesButtonClicked();
	void RefreshNotifyPanel();
	void CycleNotifyForward();
	void CycleNotifyBackward();

	/** Timeline preview ref, used to resolve the current asset on change. */
	TWeakPtr<IUAFAssetViewportTimelinePreview> WeakTimeline;

	/** Cached current sequence, resolved from Timeline->GetCurrentAsset() on each asset change. */
	TWeakObjectPtr<UAnimSequenceBase> WeakAnimSequence;

	/** Current panel state, cycled by the Notifies toggle button. */
	ENotifyPanelState NotifyPanelState = ENotifyPanelState::Hidden;

	/** Index of the notify track displayed in FirstTrack mode, cycled by mouse-wheel scroll. */
	int32 NotifyDisplayIndex = 0;

	/** Container holding the rebuilt panel content, visibility flipped on toggle. */
	TSharedPtr<SBox> NotifyPanelBox;
};

} // namespace UE::UAF::Editor
