// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class VirtualScoutingEditor : ModuleRules
{
	public VirtualScoutingEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
			}
		);

		PrivateDependencyModuleNames.AddRange(new string[]
			{
				"OpenXRHMD",
				"OpenXRInput",
				"UnrealEd",
				"VREditor",
				"VirtualScoutingOpenXR",
				"EnhancedInput",
				"HeadMountedDisplay",
				"InputCore",
				"InputEditor",
				"InteractiveToolsFramework",
				"LevelEditor",
				"RenderCore",
				"Slate",
				"SlateCore",
				"UMG",
				"VirtualScouting",
				"XRCreative",
			}
		);
	}
}
