// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedTargetTypes(TargetType.Editor, TargetType.Program)]
public class WorldPartitionEditor : ModuleRules
{
    public WorldPartitionEditor(ReadOnlyTargetRules Target) : base(Target)
    {     
        PrivateDependencyModuleNames.AddRange(
            new string[] {
				"ApplicationCore",
				"CommonMenuExtensions",
				"ContentBrowser",
				"ContentBrowserData",
				"Core",
				"CoreUObject",
				"DataLayerEditor",
				"DeveloperSettings",
				"EditorFramework",
				"EditorSubsystem",
				"EditorWidgets",
				"Engine",
				"ImageCore",
				"InputCore",
				"Json",
				"LevelEditor",	
				"MainFrame",
				"PropertyEditor",				
				"SceneOutliner",
				"Slate",
				"SlateCore",
				"RenderCore",
				"Renderer",
				"RHI",				
				"ToolMenus",
				"ToolsetCore",
				"UnrealEd",
				"WorldBrowser"
			}
		);

        DynamicallyLoadedModuleNames.AddRange(
            new string[] {
				"AssetTools",
            }
		);

		PrivateIncludePathModuleNames.AddRange
		(
			new string[]
			{
				"WorkspaceMenuStructure",
			}
		);

		PrivateIncludePaths.AddRange(
			new string[] {
			}
		);
	}
}
