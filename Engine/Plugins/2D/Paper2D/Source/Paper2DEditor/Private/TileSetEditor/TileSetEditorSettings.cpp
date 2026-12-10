// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TileSetEditor/TileSetEditorSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TileSetEditorSettings)

//////////////////////////////////////////////////////////////////////////
// UTileSetEditorSettings

UTileSetEditorSettings::UTileSetEditorSettings()
	: DefaultBackgroundColor(0, 0, 127)
	, bShowGridByDefault(true)
	, ExtrusionAmount(2)
	, bPadToPowerOf2(true)
	, bFillWithTransparentBlack(true)
{
}

