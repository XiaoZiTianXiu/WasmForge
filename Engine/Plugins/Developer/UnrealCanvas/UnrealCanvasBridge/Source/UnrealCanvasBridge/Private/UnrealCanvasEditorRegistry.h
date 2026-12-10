// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"

/**
 * The per-user list of running editors, for linking an app without a level (UnrealCanvasApp) to an editor
 * with one: its server lists the folder, drops entries whose process is gone and sends level
 * work to an editor whose entry has a level editor. Each editor keeps one JSON file named after its
 * process ID in <UserSettingsDir>/UnrealEngine/<SharedFolderName>/Editors.
 */
namespace UE::UnrealCanvasBridge::EditorRegistry
{
	struct FEntry
	{
		/** Whether this editor has a level editor, and so can take level work. */
		bool bHasLevelEditor = false;
		/** 0 when the MCP server is not running. */
		uint16 MCPServerPort = 0;
		uint16 ViewportStreamPort = 0;
		/** The window stream's port (UnrealCanvasWindowShareProtocol.h); 0 until the first shared window opens. */
		uint16 WindowSharePort = 0;
		/** Package name of the level open in the editor, e.g. /Game/Maps/Main. */
		FString Level;
	};

	/** Writes or rewrites this process's entry. */
	void Publish(const FEntry& Entry);

	/** Deletes this process's entry. */
	void Withdraw();
}
