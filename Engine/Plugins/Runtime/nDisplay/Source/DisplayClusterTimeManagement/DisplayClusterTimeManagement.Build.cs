// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class DisplayClusterTimeManagement : ModuleRules
{
	public DisplayClusterTimeManagement(ReadOnlyTargetRules ROTargetRules) : base(ROTargetRules)
	{
		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"DisplayClusterConfiguration",
				"Engine",
			});

		PrivateIncludePathModuleNames.AddRange(
			new string[] {
				"DisplayCluster",
			});
	}
}
