// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class HarmonixMidiEditor : ModuleRules
{
    public HarmonixMidiEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		//OptimizeCode = CodeOptimization.Never;

        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange
		(
			new string[] {
				"Core",
                "CoreUObject",
				"Slate",
				"SlateCore",
				"PropertyEditor",
				"GraphEditor",
				"EditorStyle",
				"Settings",
				"BlueprintGraph",
				"EditorFramework"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			 new string[] {
					"Engine",
					"UnrealEd",
					"HarmonixMidi",
					"AssetDefinition",
					"DetailCustomizations",
					"InputCore",
					"ContentBrowser",
					"AssetTools",
					"ToolMenus",
				}
		 );
	}
}
