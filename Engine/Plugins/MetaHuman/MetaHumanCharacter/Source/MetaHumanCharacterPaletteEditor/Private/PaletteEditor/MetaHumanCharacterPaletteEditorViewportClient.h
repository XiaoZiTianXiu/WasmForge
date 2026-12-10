// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorViewportClient.h"

class FMetaHumanCharacterPaletteViewportClient : public FEditorViewportClient
{
public:
	FMetaHumanCharacterPaletteViewportClient(FEditorModeTools* InModeToos, FPreviewScene* InPreviewScene);

	//~Begin FEditorViewportClient interface
	virtual void Tick(float InDeltaSeconds) override;
	virtual void Draw(FViewport* InViewport, FCanvas* InCanvas) override;
	//~End FEditorViewportClientInterface

	FText OverlayText;
};
