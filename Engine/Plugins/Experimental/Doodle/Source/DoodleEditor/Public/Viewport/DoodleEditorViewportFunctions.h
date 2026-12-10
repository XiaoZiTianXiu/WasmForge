// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Templates/SharedPointerFwd.h"

#define UE_API DOODLEEDITOR_API

class SEditorViewport;

namespace UE::Doodle
{

class IEditorContext;
class SEditorOverlay;
struct FDoodleScene;
struct FShareRequest;

/** Opens the doodle overlay in the viewport. Returns the overlay (already opened or newly opened), or null. */
TSharedPtr<SEditorOverlay> OpenViewportOverlay(TSharedPtr<SEditorViewport> InEditorViewport);

/** Returns the doodle overlay open in the viewport, or null if it is not open. */
TSharedPtr<SEditorOverlay> FindViewportOverlay(TSharedPtr<const SEditorViewport> InEditorViewport);

/** Finds the scratch scene of the default mode in the viewport's overlay */
UE_API const FDoodleScene* FindViewportScratchScene(TSharedPtr<const SEditorViewport> InEditorViewport);

/** Finds the editor viewport associated with the given share request, if any. */
UE_API TSharedPtr<SEditorViewport> FindEditorViewport(const FShareRequest& InRequest);

/** Finds the editor viewport associated with the given editor context, if any. */
UE_API TSharedPtr<SEditorViewport> FindEditorViewport(const IEditorContext& InContext);

} // UE::Doodle

#undef UE_API
