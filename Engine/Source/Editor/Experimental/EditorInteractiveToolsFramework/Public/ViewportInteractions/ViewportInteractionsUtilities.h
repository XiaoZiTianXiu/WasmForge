// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

class UViewportInteractionsBehaviorSource;
class FEditorModeTools;

namespace UE::Editor::ViewportInteractions
{
/**
 * Convenience function to add "standard" movement interactions to the specified Viewport Interactions Behavior Source
 * e.g. Movement, Rotation, View Angle, Orbit, Panning, FOV, etc
 */
EDITORINTERACTIVETOOLSFRAMEWORK_API void AddDefaultCameraMovementInteractions(UViewportInteractionsBehaviorSource* InInteractionsBehaviorSource);

EDITORINTERACTIVETOOLSFRAMEWORK_API void AddDefaultDragToolsInteractions(UViewportInteractionsBehaviorSource* InInteractionsBehaviorSource);

}
