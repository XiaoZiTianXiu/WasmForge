// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UnrealCanvasMCPToolMacro.h"
#include "UnrealCanvasToolList.h"

/**
 * Media job tools: Unreal Canvas's video work (transcode, trim, transform, merge, encode an image sequence, extract a
 * frame), run by the editor instead of ffmpeg. A job starts with MediaJobStart and is polled with MediaJobStatus;
 * parameters are camelCase, as the transform plan Unreal Canvas already sends is.
 */
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasMediaJobStartTool, "MediaJobStart");
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasMediaJobStatusTool, "MediaJobStatus");
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasMediaJobCancelTool, "MediaJobCancel");

namespace UE::UnrealCanvasBridge
{
	/** The media job tools need no level, so an app without one (UnrealCanvasApp) offers them too. */
	void AddMediaTools(FUnrealCanvasToolList& OutTools);
}
