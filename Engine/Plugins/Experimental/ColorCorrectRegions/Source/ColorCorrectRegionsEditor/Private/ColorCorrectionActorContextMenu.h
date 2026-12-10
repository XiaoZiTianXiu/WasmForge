// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ActorMode.h"
#include "LevelEditor.h"

class FColorCorrectionActorContextMenu
{
public:
	/** Create all required callbacks for context menu's widget and button creation. */
	void RegisterContextMenuExtender();

	/** Release context menu related resources such as handles. */ 
	void UnregisterContextMenuExtender();

private:
	/** Context menu extender. */
	FLevelEditorModule::FLevelViewportMenuExtender_SelectedActors CCRLevelViewportContextMenuExtender;

	/** Handle to context menu extender delegate. */
	FDelegateHandle ContextMenuExtenderDelegateHandle;
};
