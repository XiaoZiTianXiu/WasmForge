// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedTargetTypes(TargetType.Editor, TargetType.Program)]
public class StatusBar : ModuleRules
{
	public StatusBar(ReadOnlyTargetRules Target)
		 : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"EditorFramework",
				"EditorStyle",
				"EditorSubsystem",
				"Engine",
				"InputCore",
				"Slate",
				"SlateCore",
				"InputCore",
				"EditorFramework",
				"SourceControlWindows",
				"UnsavedAssetsTracker",
				"ToolMenus",
				"ToolWidgets",
				"UnrealEd",
				"AssetTools",
				"SourceControl"
			});

		DynamicallyLoadedModuleNames.AddRange(
			new string[] {
				"MainFrame",
				"OutputLog",
				"ContentBrowser", 
			});

		PrivateIncludePathModuleNames.AddRange(
			new string[] {
				"MainFrame",
				"OutputLog",
				"ContentBrowser",
			});
	}
}
