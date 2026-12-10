// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class VPUtilitiesEditor : ModuleRules
{
	public VPUtilitiesEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
                "Blutility",
				"Core",
				"CoreUObject",
				"EditorSubsystem",
				"Engine",
				"Slate",
				"SlateCore",
				"VPUtilities",                
				"VREditor",
            }
        );

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
                "CinematicCamera",
				"EditorFramework",
				"EditorStyle",
				"GameplayTags",
				"InputCore",
				"LevelEditor",
				"OSC",
				"PlacementMode",
				"Settings",
				"TimeManagement",
				"UMG",
				"UMGEditor",
				"UnrealEd",
				"VPBookmark",
				"VPRoles",
				"VPSettings",
				"WorkspaceMenuStructure",
            }
		);
	}
}
