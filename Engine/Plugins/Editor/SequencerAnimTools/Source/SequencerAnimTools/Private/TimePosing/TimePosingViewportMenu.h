// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace UE::AIE::TimePosing::ViewportMenu
{
	/**
	 * Adds the Time Posing toggle and its settings submenu to the level viewport's Transform
	 * toolbar menu, anchored immediately after Control Rig's Motion Paths entry.
	 *
	 * Must run once UToolMenus is available - the module registers it through
	 * UToolMenus::RegisterStartupCallback rather than calling it directly from StartupModule.
	 */
	void RegisterTimePosingToolbarEntry();

	/** Removes everything RegisterTimePosingToolbarEntry added. Safe to call after UToolMenus is gone. */
	void UnregisterTimePosingToolbarEntry();
}
