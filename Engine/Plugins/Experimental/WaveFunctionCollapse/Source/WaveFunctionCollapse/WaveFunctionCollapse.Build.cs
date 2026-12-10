// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class WaveFunctionCollapse : ModuleRules
{
	public WaveFunctionCollapse(ReadOnlyTargetRules Target) : base(Target)
	{
		ShortName = "WFC";

		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"EditorSubsystem",
				"EditorStyle",
				"LevelEditor",
				"EditorFramework",
				"UnrealEd",
				"Blutility",
				"UMG",
				"UMGEditor",
				"AssetTools",
				"PropertyEditor",
			}
		);
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"InputCore",
				"Engine",
				"Slate",
				"SlateCore",
			}
		);
	}
}
