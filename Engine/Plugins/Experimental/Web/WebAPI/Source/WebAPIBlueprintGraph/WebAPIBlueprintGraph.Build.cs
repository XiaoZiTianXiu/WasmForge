// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class WebAPIBlueprintGraph : ModuleRules
{
	public WebAPIBlueprintGraph(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"ApplicationCore",
				"AssetRegistry",
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore",
				"Json",
				"Slate",
				"SlateCore",
				"WebAPI",
			}
		);
		
		if (Target.bBuildEditor == true)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"AssetTools",
					"BlueprintGraph",
					"EditorStyle",
					"GraphEditor",
					"Kismet",
					"KismetCompiler",
					"KismetWidgets",
					"Projects",
					"PropertyEditor",
					"ToolMenus",
					"UnrealEd"
				});
		}
	}
}
