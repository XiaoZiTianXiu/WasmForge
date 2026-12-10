// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UnrealCanvasMCPToolMacro.h"
#include "UnrealCanvasToolList.h"

/**
 * MCP tool: runs one console command as typed in the editor's console, and returns what it printed and what was logged
 * while it ran.
 * Tool name: RunConsoleCommand
 */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasRunConsoleCommandTool, "RunConsoleCommand");

namespace UE::UnrealCanvasBridge
{
	void AddConsoleCommandTools(FUnrealCanvasToolList& OutTools);
}
