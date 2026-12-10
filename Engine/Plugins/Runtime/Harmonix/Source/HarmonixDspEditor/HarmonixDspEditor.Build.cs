// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class HarmonixDspEditor : ModuleRules
{
	public HarmonixDspEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		//OptimizeCode = CodeOptimization.Never;

		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange
		(
			new string[]
			{
				"Core",
				"CoreUObject",
				"DeveloperSettings"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AudioEditor",
				"ContentBrowser",
				"CurveEditor",
				"Engine",
				"EditorWidgets",
				"EditorScriptingUtilities",
				"Harmonix",
				"HarmonixEditor",
				"HarmonixMidi",
				"HarmonixDsp",
				"UnrealEd",
				"Json",
				"AssetRegistry",
				"AssetDefinition",
				"AssetTools",
				"PropertyEditor",
				"DetailCustomizations",
				"Slate",
				"SlateCore",
				"Settings",
				"ToolMenus",
				"InputCore"
			}
		);
	}
}
