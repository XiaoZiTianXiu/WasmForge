// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"

class SWidget;
struct FUnrealCanvasPreviewControl;

namespace UnrealCanvasPreviewControls
{
	/**
	 * Draw a viewer's controls as a row of toggles and buttons, blind to what any of them do.
	 *
	 * In UnrealCanvasViewers rather than in either host because there are now two hosts and the row is not the
	 * interesting part of either. The Slate graph editor's maximized view had the only implementation, and
	 * the Canvas result workspace -- which builds its preview through the same registry and receives the
	 * same `FUnrealCanvasBuiltPreview` -- simply never drew `Controls`. Every viewer control was therefore
	 * invisible on that host: Recenter (the mesh's "sit it on the ground"), the skeleton and surface
	 * toggles, and anything a viewer adds later.
	 *
	 * That is worth stating plainly because it did not look like one missing widget. It was reported as
	 * three separate absences -- no ground button, no lighting options, no screenshot button -- and the
	 * ones that already existed were simply not being asked for.
	 *
	 * Takes the descriptors by view and copies each one into its widget: the array is a snapshot and the
	 * closures inside it are what the widget calls for the rest of its life. Rebuild the row when the body
	 * changes rather than holding it, since a control's closures point at a specific viewer instance.
	 *
	 * Every control is tagged `UnrealCanvas.PreviewControl.<Id>` from its own id, so a new control is drivable by
	 * a headless test the moment it exists, with nothing added here.
	 */
	UNREALCANVASVIEWERS_API TSharedRef<SWidget> MakeControlRow(TConstArrayView<FUnrealCanvasPreviewControl> Controls);
}
