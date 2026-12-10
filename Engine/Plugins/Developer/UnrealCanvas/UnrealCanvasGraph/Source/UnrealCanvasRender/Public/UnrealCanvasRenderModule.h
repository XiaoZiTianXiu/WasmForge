// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

/**
 * Its own category rather than LogUnrealCanvasBridge, which is what the moved code logged to.
 *
 * Keeping the old one would have made this module depend on UnrealCanvasBridge for a log declaration --
 * the exact dependency the split exists to remove, reintroduced by one include.
 */
UNREALCANVASRENDER_API DECLARE_LOG_CATEGORY_EXTERN(LogUnrealCanvasRender, Log, All);

class FUnrealCanvasRenderModule : public IModuleInterface
{
};
