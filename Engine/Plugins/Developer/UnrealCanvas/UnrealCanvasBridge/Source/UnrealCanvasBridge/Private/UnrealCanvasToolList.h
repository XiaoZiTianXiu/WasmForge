// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "IModelContextProtocolTool.h"
#include "Templates/SharedPointer.h"

namespace UE::UnrealCanvasBridge
{
	/**
	 * The MCP tools UnrealCanvasBridge registers. Each tool feature adds its own from its own file
	 * (AddCutoutTools, AddMeshOpsTools, ...), so adding a tool to a feature touches only that feature.
	 */
	struct FUnrealCanvasToolList
	{
		/** Tools that need no level. An app without one (UnrealCanvasApp) offers only these. */
		TArray<TSharedRef<IModelContextProtocolTool>> PanelTools;

		/** Tools that work on a level, registered only where a level editor exists. */
		TArray<TSharedRef<IModelContextProtocolTool>> LevelTools;
	};
}

namespace UE::UnrealCanvasBridge::Private
{
	/** Every tool UnrealCanvasBridge registers: the panel tools, plus the level tools when bWithLevelTools. */
	TArray<TSharedRef<IModelContextProtocolTool>> MakeAllTools(bool bWithLevelTools);
}
