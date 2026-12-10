// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"

class UUnrealCanvasBridgeSettings;

namespace UE::UnrealCanvasBridge
{
	/** Which groups of build settings the Unreal Canvas Bridge settings page lists. */
	struct FUnrealCanvasSettingsVisibility
	{
		/** Version Selection Mode, Pinned Version, Refresh Versions, Show Preview and Unreleased Builds,
		 *  Show Version Toolbar in Panel. */
		bool bVersionSelection = true;

		/** Build Source, Artifactory Server URL, Builds Search Paths. */
		bool bBuildSource = true;

		/** Use Developer Mode, Developer Mode URL. */
		bool bDeveloperMode = true;
	};

	/**
	 * True on an internal engine build, whose settings page lists every build setting. Any other engine
	 * runs the one build its plugin ships, so its page lists a group only when DecideSettingsVisibility
	 * finds a choice in it.
	 *
	 * -UnrealCanvasPublicBuild makes an internal build answer false, to check the page other engines get.
	 */
	bool ListsAllBuildSettings();

	/**
	 * Decide which groups of build settings the settings page lists. Pure.
	 *
	 * With bListAll false, the build source group is never listed: such an engine reads the public release
	 * store whatever those settings hold. The other groups are listed only when a setting in them already
	 * departs from what the engine starts with, which has to stay reachable to be changed back. How many
	 * versions are installed does not count: after an update the earlier release is still there, and going
	 * back to it is not offered.
	 *
	 * @param bListAll            ListsAllBuildSettings().
	 * @param Settings            The settings as loaded.
	 */
	FUnrealCanvasSettingsVisibility DecideSettingsVisibility(
		bool bListAll,
		const UUnrealCanvasBridgeSettings& Settings);
}
