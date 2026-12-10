// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SkeletalMeshModelingToolsEditorModeToolkit.h"

class FSkeletalMeshModelingToolsEditorModeToolkit;
class FUICommandList;

namespace UE::SkeletalMeshModelingTools
{
	/**
	 * Extends the Persona viewport toolbar, which is shared by all skeletal mesh editors. Each toolbar instance binds
	 * to the editing tools mode of the editor that owns it, so this is safe to call again whenever a mode is entered.
	 */
	void ExtendSkeletalMeshEditorViewportToolbar();

	/** Rebuilds the viewport toolbars so they pick up editing tools modes that were entered or exited */
	void RefreshSkeletalMeshEditorViewportToolbar();

	void RemoveSkeletalMeshEditorViewportToolbarExtensions();
}
