// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "UnrealCanvasMCPToolMacro.h"
#include "UnrealCanvasToolList.h"

/**
 * MCP tool: the console variables, and commands, whose names contain a text, those starting with it first, with each
 * variable's value: what the editor's console offers as it autocompletes.
 * Tool name: SearchConsoleVariables
 */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasSearchConsoleVariablesTool, "SearchConsoleVariables");

/**
 * MCP tool: one console variable's value, default, type, help and what set it last.
 * Tool name: GetConsoleVariable
 */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasGetConsoleVariableTool, "GetConsoleVariable");

/**
 * MCP tool: sets a console variable as the editor's console does, and reads it back.
 * Tool name: SetConsoleVariable
 */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasSetConsoleVariableTool, "SetConsoleVariable");

namespace UE::UnrealCanvasBridge
{
	void AddConsoleVariableTools(FUnrealCanvasToolList& OutTools);
}

namespace UE::UnrealCanvasBridge::ConsoleVariables
{
	/**
	 * The names that contain Query, ignoring case: those starting with it first, then the rest, each part in
	 * alphabetical order. An empty Query matches every name.
	 */
	TArray<FString> RankNames(TArray<FString> Names, const FString& Query);
}
