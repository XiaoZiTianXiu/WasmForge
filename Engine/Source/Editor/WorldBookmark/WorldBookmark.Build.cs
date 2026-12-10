// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedTargetTypes(TargetType.Editor, TargetType.Program)]
public class WorldBookmark : ModuleRules
{
	public WorldBookmark(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"SlateCore",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"ApplicationCore",
				"AssetDefinition",
				"AssetRegistry",
				"AssetTools",
				"ContentBrowser",
				"ContentBrowserData",
				"CoreUObject",
				"DeveloperSettings",
				"EditorSubsystem",
				"EditorConfig",
				"Engine",
				"InputCore",
				"Json",
				"JsonUtilities",
				"LevelEditor",
				"Projects",
				"PropertyEditor",
				"SceneOutliner",
				"SourceControl",
				"Slate",
				"ToolMenus",
				"ToolWidgets",
				"UncontrolledChangelists",
				"UnrealEd",
				"WorkspaceMenuStructure"
			}
		);
	}
}
