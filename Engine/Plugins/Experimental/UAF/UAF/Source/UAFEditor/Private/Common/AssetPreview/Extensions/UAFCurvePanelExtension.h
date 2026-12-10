// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Common/AssetPreview/IUAFPreviewExtension.h"
#include "Input/Reply.h"

class SBox;
class UAnimSequence;

namespace UE::UAF::Editor
{

class IUAFAssetViewportTimelinePreview;

/**
 * Curve viewer extension. Supports scroll to cycle between curves
 */
class FUAFCurvePanelExtension : public IUAFPreviewExtension
{
public:

	FUAFCurvePanelExtension(TWeakPtr<IUAFAssetViewportTimelinePreview> InTimeline);

	//~ Begin IUAFPreviewExtension Interface
	virtual void OnAssetChanged() override;
	virtual TSharedPtr<SWidget> BuildToggleButton() override;
	virtual TSharedPtr<SWidget> BuildExpansionPanel() override;
	virtual bool WantsPlaybackPositionOverlay() const override { return true; }
	//~ End IUAFPreviewExtension Interface

private:

	enum class ECurvePanelState : uint8 
	{ 
		Hidden,
		OneCurve, 
		AllCurves 
	};

	FReply OnCurvesButtonClicked();
	void RefreshCurvePanel();
	void CycleCurveForward();
	void CycleCurveBackward();

	/** Timeline preview ref, used to resolve the current asset on change. */
	TWeakPtr<IUAFAssetViewportTimelinePreview> WeakTimeline;

	/** Cached current sequence, resolved from Timeline->GetCurrentAsset() on each asset change. */
	TWeakObjectPtr<UAnimSequence> WeakAnimSequence;

	/** Current panel state, cycled by the Curves toggle button. */
	ECurvePanelState CurvePanelState = ECurvePanelState::Hidden;

	/** Index of the curve displayed in OneCurve mode, cycled by mouse-wheel scroll. */
	int32 CurveDisplayIndex = 0;

	/** Container holding the rebuilt panel content, visibility flipped on toggle. */
	TSharedPtr<SBox> CurvePanelBox;
};

} // namespace UE::UAF::Editor
