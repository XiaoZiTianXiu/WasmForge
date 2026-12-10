// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using UnrealBuildTool.Rules;

public class PluginReferenceViewer : ModuleRules
{
	public PluginReferenceViewer(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateIncludePathModuleNames.AddRange(
			new string[] {
			}
		);

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"InputCore",
				"Engine",
				"Slate",
				"SlateCore",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"AssetManagerEditor",
				"AssetRegistry",
				"EditorFramework",
				"PluginUtils",
				"Projects",
				"ApplicationCore",
				"UnrealEd",
				"GameplayTags",
				"GraphEditor",
				"EditorWidgets",
				"ToolMenus",
				"ToolWidgets",
				"PluginBrowser",
				"ContentBrowserData"
			}
		);
	}
}
