// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class ToolPresetEditor : ModuleRules
	{
		public ToolPresetEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[] {
					"Core",					
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"ApplicationCore",
					"AssetTools",
					"ContentBrowser",
					"ContentBrowserData",
					"CoreUObject",
					"DeveloperSettings",
					"EditorConfig",
					"EditorFramework",
					"EditorStyle",
					"Engine",
					"InputCore",
					"Projects",
					"Slate",
					"SlateCore",
					"ToolPresetAsset",
					"ToolWidgets",
					"UnrealEd",
				}
			);
		}
	}
}
