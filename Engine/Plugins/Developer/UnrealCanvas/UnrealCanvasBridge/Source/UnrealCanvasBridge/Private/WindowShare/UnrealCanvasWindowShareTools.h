// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UnrealCanvasMCPToolMacro.h"
#include "UnrealCanvasToolList.h"

/**
 * An asset editor shown live in an Unreal Canvas card, from an editor that renders offscreen.
 * OpenAssetEditorInCard opens the asset's editor in a window of its own and returns the window stream's port and the
 * window's id; the card reads frames and sends input on that port (UnrealCanvasWindowShareProtocol.h). Parameters
 * are camelCase; a windowId is the decimal string of the stream's u32 window id.
 */
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasOpenAssetEditorInCardTool, "OpenAssetEditorInCard");
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasResizeSharedWindowTool, "ResizeSharedWindow");
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasCloseSharedWindowTool, "CloseSharedWindow");
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasListSharedWindowsTool, "ListSharedWindows");

namespace UE::UnrealCanvasBridge
{
	/** Asset editors need an editor, not a level, so an editor without a level editor offers these too. */
	void AddWindowShareTools(FUnrealCanvasToolList& OutTools);
}
