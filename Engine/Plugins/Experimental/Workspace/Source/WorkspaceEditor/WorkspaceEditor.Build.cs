// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class WorkspaceEditor : ModuleRules
	{
		public WorkspaceEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"UnrealEd",
					"PropertyBindingUtils",
				});

			PublicIncludePathModuleNames.AddRange(
				new string[]
				{
					"SceneOutliner", 
				});
			
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"CoreUObject",
					"Engine",
					"AssetTools",
					"ApplicationCore",
					"SlateCore",
					"Slate",
					"InputCore",
					"PropertyEditor",
					"GraphEditor",
					"ToolWidgets",
					"ToolMenus",
					"AssetDefinition",
					"SourceControl", 
					"KismetWidgets",
					"DesktopWidgets",
					"Settings",
					"EditorWidgets",
					"Json",
					"JsonUtilities",
					"AssetRegistry",
					"ContentBrowser",
					"SceneOutliner",
					"EditorInteractiveToolsFramework",
					"InteractiveToolsFramework",
					"EditorFramework",
					"AdvancedPreviewScene"
				}
			);
		}
	}
}