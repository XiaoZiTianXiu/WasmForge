// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;


public class DisplayClusterMultiUser : ModuleRules
{
	public DisplayClusterMultiUser(ReadOnlyTargetRules ROTargetRules) : base(ROTargetRules)
	{
		// Types used by the public settings class (DisplayClusterMultiUserSettings.h)
		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"DeveloperSettings",
			});

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"ConcertSyncClient",
				"DisplayClusterConfiguration",
				"Engine",
				"MediaAssets"
			});
	}
}
