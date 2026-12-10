// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PaletteEditor/SMetaHumanCharacterPaletteEditorViewport.h"

void SMetaHumanCharacterPaletteEditorViewport::AddOverlayWidget(TSharedRef<SWidget> InWidget, int32 InZOrder)
{
	ViewportOverlay->AddSlot(InZOrder)
	[
		InWidget
	];
}

void SMetaHumanCharacterPaletteEditorViewport::RemoveOverlayWidget(TSharedRef<SWidget> InWidget)
{
	ViewportOverlay->RemoveSlot(InWidget);
}
