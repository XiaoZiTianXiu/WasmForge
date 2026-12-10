// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class FRigMapperPreviewScene;
class FRigMapperPreviewViewModel;
class SRigMapperPreviewViewport;
struct FAssetData;

/**
 * SRigMapperPreviewPanel
 *
 * Contents of the definition editor's Preview tab: rig/animation pickers and transport controls above a
 * viewport, with a status line below.
 *
 * Owns no state beyond widget handles - every control reads and writes FRigMapperPreviewViewModel, so
 * the panel can be closed and reopened without losing the preview setup.
 *
 * Co-owns the view model with the toolkit: an SDockTab can keep this panel alive past the toolkit's
 * OnClose, so the toolkit cannot rely on its own Reset() to destroy the view model.
 */
class SRigMapperPreviewPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRigMapperPreviewPanel)
	{
	}
	SLATE_END_ARGS()

	void Construct(
		const FArguments& InArgs,
		const TSharedRef<FRigMapperPreviewViewModel>& InViewModel,
		const TSharedRef<FRigMapperPreviewScene>& InPreviewScene);

private:
	TSharedRef<SWidget> BuildAssetPickerRow();
	TSharedRef<SWidget> BuildTransportRow();
	TSharedRef<SWidget> BuildIsolateRow();

	FString GetSourceMeshPath() const;
	FString GetTargetMeshPath() const;
	FString GetSourceAnimationPath() const;

	void OnSourceMeshChanged(const FAssetData& InAssetData);
	void OnTargetMeshChanged(const FAssetData& InAssetData);
	void OnSourceAnimationChanged(const FAssetData& InAssetData);

	FReply OnPlayPauseClicked();
	FText GetPlayPauseText() const;

	/** @return True when an animation is set and isolate is off, since isolate pauses and overrides the source. */
	bool CanUsePlayback() const;
	FText GetPlaybackDisabledReason() const;

	ECheckBoxState GetIsolateCheckState() const;
	void OnIsolateCheckStateChanged(ECheckBoxState InState);

	float GetInjectionValue() const;
	void OnInjectionValueChanged(float InValue);

	/** @return True while isolate is on; gates the injection value slider. */
	bool IsInjectionEnabled() const;

	FReply OnRefreshClicked();

	float GetNormalizedPlaybackPosition() const;
	void OnPlaybackSliderMoved(float InNormalizedPosition);

	/** @return Isolate state, setup problem and mapping stats on one line; the tooltip has the full text. */
	FText GetStatusText() const;

	/** @return The status parts one per line, plus the live override count. */
	FText GetStatusToolTipText() const;

	TArray<FString> GetStatusParts() const;

	/** Strong - see the co-ownership note in the class comment. */
	TSharedPtr<FRigMapperPreviewViewModel> ViewModel;
	TSharedPtr<SRigMapperPreviewViewport> Viewport;
};
