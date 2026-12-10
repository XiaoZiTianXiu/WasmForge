// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PaperEditorViewportClient.h"

class FCanvas;
class UPaperTileSet;

//////////////////////////////////////////////////////////////////////////
// FTileSetEditorViewportClient

class FTileSetEditorViewportClient : public FPaperEditorViewportClient
{
public:
	FTileSetEditorViewportClient(UPaperTileSet* InTileSet);

	// FViewportClient interface
	virtual void Draw(FViewport* Viewport, FCanvas* Canvas) override;
	// End of FViewportClient interface

	// FEditorViewportClient interface
	virtual FLinearColor GetBackgroundColor() const override;
	// End of FEditorViewportClient interface

	void ToggleShowTilesWithCollision();
	bool IsShowTilesWithCollisionChecked() const;

	void ToggleShowTilesWithMetaData();
	bool IsShowTilesWithMetaDataChecked() const;
public:
	// Tile set
	TWeakObjectPtr<UPaperTileSet> TileSetBeingEdited;

	bool bShowTilesWithCollision;
	bool bShowTilesWithMetaData;
	bool bHasValidPaintRectangle;
	FViewportSelectionRectangle ValidPaintRectangle;
	int32 CurrentSelectedTileIndex;
};
