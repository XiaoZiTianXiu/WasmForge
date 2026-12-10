// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AutoRTFM/Defines.h"
#include "CoreMinimal.h"

extern UNREALED_API class UUnrealEdEngine* GUnrealEd;

AUTORTFM_DISABLE UNREALED_API int32 EditorInit( class IEngineLoop& EngineLoop );

/**
 * Similar to EditorInit(), but the IMainFrameModule is recreated rather than just created.
 * This function is useful e.g., to load a new layout without having to restart the whole editor.
 */
AUTORTFM_DISABLE UNREALED_API int32 EditorReinit();

AUTORTFM_DISABLE UNREALED_API void EditorExit();
