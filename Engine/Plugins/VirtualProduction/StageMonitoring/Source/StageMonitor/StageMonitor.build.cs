// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class StageMonitor : ModuleRules
{
	public StageMonitor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"AsyncFunctionResult",
				"Core",
				"CoreUObject",
				"Engine",
				"StageDataCore",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"GameplayTags",
				"Json",
				"JsonUtilities",
				"Serialization",
				"StageMonitorCommon",
				"VPRoles",
				"VPUtilities",
				
			}
		);
	}
}
