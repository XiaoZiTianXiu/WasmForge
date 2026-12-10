// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SEditorViewport.h"

class FRigMapperPreviewScene;
class FRigMapperPreviewViewModel;

/**
 * Viewport half of the cross-rig live preview: renders the source and target rigs side by side in an
 * FRigMapperPreviewScene.
 *
 * Uses a stock FEditorViewportClient with no toolbar - there are no gizmos, editor mode or custom
 * debug drawing to support.
 */
class SRigMapperPreviewViewport : public SEditorViewport
{
public:
	SLATE_BEGIN_ARGS(SRigMapperPreviewViewport)
	{
	}
	SLATE_END_ARGS()

	void Construct(
		const FArguments& InArgs,
		const TSharedRef<FRigMapperPreviewScene>& InPreviewScene,
		const TSharedRef<FRigMapperPreviewViewModel>& InViewModel);

	virtual ~SRigMapperPreviewViewport() override;

protected:
	//~ SEditorViewport interface
	virtual TSharedRef<FEditorViewportClient> MakeEditorViewportClient() override;
	//~ End of SEditorViewport interface

private:
	/** Frames the camera on both rigs' combined bounds, so a face and a full body both frame sensibly. */
	void FocusOnPreviewBounds();

	/**
	 * Strong: MakeEditorViewportClient hands FEditorViewportClient a raw FPreviewScene* that it keeps for
	 * its whole lifetime, and this widget can outlive the toolkit that would otherwise release the scene.
	 */
	TSharedPtr<FRigMapperPreviewScene> PreviewScene;

	// Weak: the toolkit owns the view model, and nothing here hands a raw pointer to it to anything.
	TWeakPtr<FRigMapperPreviewViewModel> ViewModelPtr;

	TSharedPtr<FEditorViewportClient> ViewportClient;

	FDelegateHandle PlacementChangedHandle;
};
