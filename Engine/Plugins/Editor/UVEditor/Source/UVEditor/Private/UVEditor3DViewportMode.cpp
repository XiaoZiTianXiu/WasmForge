// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UVEditor3DViewportMode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UVEditor3DViewportMode)

#define LOCTEXT_NAMESPACE "UUVEditor3DViewportMode"

const FEditorModeID UUVEditor3DViewportMode::EM_ModeID = TEXT("EM_UVEditor3DViewportModeId");

UUVEditor3DViewportMode::UUVEditor3DViewportMode()
{
	Info = FEditorModeInfo(
		EM_ModeID,
		LOCTEXT("ModeName", "UV 3D Viewport Dummy Mode"),
		FSlateIcon(),
		false);
}

#undef LOCTEXT_NAMESPACE
