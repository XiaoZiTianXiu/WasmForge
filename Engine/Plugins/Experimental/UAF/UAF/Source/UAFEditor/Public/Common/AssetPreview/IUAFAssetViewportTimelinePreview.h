// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Common/AssetPreview/IUAFAssetViewportPreview.h"
#include "Common/AssetPreview/IUAFPreviewExtension.h"
#include "Styling/SlateColor.h"

#define UE_API UAFEDITOR_API

class FAdvancedPreviewScene;
class FEditorViewportClient;
class SHorizontalBox;
class SVerticalBox;
class SBorder;
class UWorld;

/**
 * Note: In this experimental state we frequently mention an 'IAssetPreviewCustomization' API. At a high level, imagine this as an in-progress future API.
 * Similar to detail customizations where you can register a widget for some particular type & it automatically gets used (Ex: In content browser previews).
 * Our goal is to make a MVP that fully explores the space of what we want before we integrate with this API.
 */
namespace UE::UAF::Editor
{

/**
 * Experimental. May be removed / relocated whenever we switch to the future generic content browser IAssetPreviewCustomization API.
 *
 * Base class for asset previews that want to use a viewport w/ timeline & transport controls (Play, pause, etc).
 * Builds a semi-transparent overlay at the bottom-center of the viewport to host timeline.
 * Support registration of extensions to display possibly asset specific controls or info.
 *
 * @TODO: Later on consider removing "UAF" aspect from this class name.
 */
class IUAFAssetViewportTimelinePreview : public IUAFAssetViewportPreview
{

protected:

	//~ Begin IUAFAssetViewportPreview Interface
	UE_API virtual TSharedRef<SWidget> OnConstructAssetPreviewWidget() override;
	UE_API virtual void OnCustomizePreviewScene(FAdvancedPreviewScene& InPreviewScene, FEditorViewportClient& InEditorViewportClient) override;
	UE_API virtual void OnPostWorldTick(float InDeltaTime) override;
	//~ End IUAFAssetViewportPreview Interface

protected:

	/** Lays out extensions based on if they want to be part of the timeline scrubber overlay or not. */
	UE_API virtual void OnPopulateExtensionPanels(TSharedRef<SVerticalBox> InExpansionArea);

	/** Builds scrubber and timeline indicator. */
	UE_API virtual void OnPopulateScrubber(TSharedRef<SHorizontalBox> InScrubberRow);

	/** Creates extension toggle buttons & transparency controls */
	UE_API virtual void OnPopulateToggleButtons(TSharedRef<SHorizontalBox> InButtonRow);

	/** Creates standard engine transport controls and connects control callbacks as appropriate */
	UE_API virtual void OnPopulateTransportControls(TSharedRef<SHorizontalBox> InTransportRow);

	/** Set if any panel is visble, used to resize layout */
	void SetAnyExpansionPanelVisible(bool bVisible);

	/** Set background transparency */
	void SetOverlayBackgroundAlpha(float InAlpha);

	/** Returns the current overlay background alpha. */
	float GetOverlayBackgroundAlpha() const { return BackgroundAlpha; }

public:

	/** True while the preview is actively advancing. */
	virtual bool IsPlaying() const { return false; }

	/** True while playback direction is reversed. */
	virtual bool IsReverse() const { return false; }

	/** True while playback wraps around at the boundary. */
	virtual bool IsLooping() const { return false; }

	/** Current playback time in seconds. */
	virtual float GetCurrentTime() const { return 0.f; }

	/** Total playback length in seconds. Zero if no asset is loaded. */
	virtual float GetLength() const { return 0.f; }

	/** Current play rate multiplier (1.0 = real time). */
	virtual float GetPlayRate() const { return 1.f; }

	/** Start/stop playback. */
	virtual void SetPlaying(bool /*bPlay*/) {}

	/** Reverse / forward playback direction. */
	virtual void SetReverse(bool /*bReverse*/) {}

	/** Loop on/off. */
	virtual void SetLooping(bool /*bLoop*/) {}

	/** Jump to a specific time in seconds. */
	virtual void SetCurrentTime(float /*Time*/) {}

	/** Set the play rate multiplier. */
	virtual void SetPlayRate(float /*Rate*/) {}

	/** Step a single frame forward. */
	virtual void StepForward() {}

	/** Step a single frame backward. */
	virtual void StepBackward() {}

	/** Sampling rate of the underlying source, in Hz. Default: 30. */
	virtual float GetSamplingFrameRate() const { return 30.f; }

	/** Toggle the preview floor's visibility (used by e.g. root-motion auto-hide on dipping trajectories). */
	virtual void SetPreviewFloorVisible(bool bVisible) {}

	/** Returns the preview scene's world (for debug draw, etc.). Null if scene not yet customized. */
	UE_API UWorld* GetPreviewWorld() const;

	/** Width (px) reserved for the leading label column on extension panel rows. Aligns row content with the scrubber. */
	virtual float GetExtensionLabelWidth() const { return 100.f; }

protected:

	/** Override to add extensions for your asset preview. */
	virtual void RegisterExtensions(TArray<TSharedRef<IUAFPreviewExtension>>& OutExtensions) {}

	/** Broadcast asset change to extensions */
	UE_API void BroadcastAssetChanged();

	/** Preview scene pointer. */
	FAdvancedPreviewScene* PreviewScene = nullptr;

private:

	/** Cached result of OnConstructAssetPreviewWidget to avoid rebuilding on repeat calls. */
	TSharedPtr<SWidget> CachedTimelineWidget;

	/** Transparent background, stored for runtime transparency and padding updates. */
	TSharedPtr<SBorder> BackgroundBorder;

	/** Whether any expansion panel is currently visible. */
	bool bAnyExpansionPanelVisible = false;

	/** Current overlay background alpha. Changed via SetOverlayBackgroundAlpha(). */
	float BackgroundAlpha = 0.70f;

	/** Padding getter - called on every layout pass via TAttribute binding. */
	FMargin GetBackgroundPadding() const;

	/** Color getter - called on every paint pass via TAttribute binding. */
	FSlateColor GetBackgroundColor() const;

	/** Transport callback helpers. */
	FReply OnClick_Forward();
	FReply OnClick_Backward();
	FReply OnClick_ForwardStep();
	FReply OnClick_BackwardStep();
	FReply OnClick_ForwardEnd();
	FReply OnClick_BackwardEnd();
	FReply OnClick_ToggleLoop();

	/** Registered extensions in registration order. */
	TArray<TSharedRef<IUAFPreviewExtension>> Extensions;
};

} // namespace UE::UAF::Editor

#undef UE_API
