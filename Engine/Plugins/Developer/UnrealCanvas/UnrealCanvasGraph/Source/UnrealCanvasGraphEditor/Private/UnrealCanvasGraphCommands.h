// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"

/**
 * Keyboard commands for the Unreal Canvas graph surface.
 *
 * The Engine's FGraphEditorCommands has no zoom/framing entries -- in Blueprints those live at the
 * asset-editor level and each editor binds its own. Framing is not optional for a canvas that can
 * span thousands of units, so Unreal Canvas declares its own here and matches the web UI's keys: F frames
 * the selection, Home frames everything.
 *
 * These are also the only zoom input the agent test harness has. SNodePanel zooms on the mouse
 * wheel alone and the Slate inspector cannot synthesise a wheel event, so without a keyboard path
 * an automated run is stuck at whatever zoom the last ZoomToFit chose -- and below a zoom
 * threshold graph nodes drop to a low-detail LOD whose titles and pins are not in the widget tree
 * at all, i.e. unverifiable.
 */
class FUnrealCanvasGraphCommands : public TCommands<FUnrealCanvasGraphCommands>
{
public:
	FUnrealCanvasGraphCommands();

	virtual void RegisterCommands() override;

	/** Frame the selected nodes; falls back to framing everything when nothing is selected. */
	TSharedPtr<FUICommandInfo> FrameSelection;

	/** Frame the whole graph. */
	TSharedPtr<FUICommandInfo> FrameAll;

	/** Maximize the selected node's result over the canvas; pressed again, restore. Space, matching
	 *  the web UI (`useUndoRedo.ts`) -- the same key doing both halves is what makes it feel like a
	 *  toggle rather than a mode. */
	TSharedPtr<FUICommandInfo> ToggleMaximize;

	/** Compare the two selected nodes' results side by side under a draggable seam. W, matching the web
	 *  UI. Two selected nodes rather than a mode you enter first: the selection already
	 *  says which two, so a compare that had to be armed before choosing would ask twice. */
	TSharedPtr<FUICommandInfo> CompareSelection;

	/** Run the selected node. The node's own Run button is the primary affordance -- this is the
	 *  keyboard path to the same call. */
	TSharedPtr<FUICommandInfo> RunSelection;

	/** Stop the selected node's run. Deliberately NOT the same key as Run: the two mistakes are not
	 *  symmetric. Running twice costs a duplicate version; stopping by accident throws away a
	 *  generation that may be minutes in. */
	TSharedPtr<FUICommandInfo> CancelSelection;
};
