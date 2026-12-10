// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Vector2D.h"
#include "UnrealCanvasMCPToolMacro.h"
#include "UnrealCanvasToolList.h"

/**
 * A drag of files that another program on this computer carries over this editor: Unreal Canvas App, whose drag cannot
 * reach another process. The program reports where the cursor is while it is over this editor, and this editor plays
 * those reports as a drag of the files over its own widgets, so the Content Browser and the level viewport answer as
 * they answer files dragged from the desktop: phase "over" moves the drag to a point, "drop" drops it there, "leave"
 * ends it. Points are desktop pixels. One drag at a time: a report for other files ends the one in progress, and a
 * drag with no report for a few seconds ends on its own.
 *
 * Answers {over: "contentBrowser" | "level" | "other" | "none", accepts, dropped}: what is under the point ("none":
 * no window of this editor is on top there), whether a drop there would be taken, and for "drop" whether it was.
 */
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasDragFilesAtTool, "DragFilesAt");

namespace UE::UnrealCanvasBridge
{
	/**
	 * Whether ScreenPoint, in desktop pixels, is on a window of this process that no other program's window covers there.
	 * An editor that renders offscreen has no windows on the desktop, so there its own windows' rectangles decide.
	 */
	bool IsOnOwnWindow(const FVector2f& ScreenPoint);

	/** A drag carried over the editor needs a Content Browser or a level to drop into, so a level editor offers it. */
	void AddRemoteDragTools(FUnrealCanvasToolList& OutTools);
}
