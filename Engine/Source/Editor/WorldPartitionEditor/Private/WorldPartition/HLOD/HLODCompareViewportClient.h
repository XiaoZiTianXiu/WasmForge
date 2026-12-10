// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorViewportClient.h"

class FPreviewScene;
class SHLODCompareWindow;
class SEditorViewport;

class FHLODCompareViewportClient : public FEditorViewportClient
{
public:
	FHLODCompareViewportClient(FPreviewScene* InPreviewScene, const TSharedRef<SEditorViewport>& InEditorViewportWidget, TWeakPtr<SHLODCompareWindow> InCompareWindow);

	// FEditorViewportClient interface
	virtual void PerspectiveCameraMoved() override;
	virtual void SetViewMode(EViewModeIndex InViewModeIndex) override;
	virtual void Draw(FViewport* InViewport, FCanvas* Canvas) override;

	void SyncCameraFrom(const FHLODCompareViewportClient& Other);
	void SyncViewModeFrom(const FHLODCompareViewportClient& Other);

	/** Set a sibling viewport client to sync buffer visualization mode from before each draw. */
	void SetSiblingClient(TWeakPtr<FHLODCompareViewportClient> InSibling) { SiblingClient = InSibling; }

private:
	TWeakPtr<SHLODCompareWindow> CompareWindow;
	TWeakPtr<FHLODCompareViewportClient> SiblingClient;
	bool bIsSyncing = false;
};
