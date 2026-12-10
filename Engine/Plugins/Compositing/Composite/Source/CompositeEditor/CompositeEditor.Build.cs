// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class CompositeEditor : ModuleRules
{
	public CompositeEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"Composite",
			}
		);
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"ApplicationCore",
				"AppFramework",
				"AssetRegistry",
				"ColorGradingEditor",
				"CompositeCore",
				"ConcertSyncClient",
				"ContentBrowserData",
				"DetailCustomizations",
				"EditorWidgets",
				"EditorScriptingUtilities",
				"InputCore",
				"LevelEditor",
				"LevelSequence",
				"MediaAssets",
				"MediaFrameworkUtilities",
				"MediaProfileEditor",
				"MovieScene",
				"MovieSceneTracks",
				"MovieSceneTools",
				"ObjectMixerEditor",
				"Projects",
				"PropertyEditor",
				"UnrealEd",
				"SceneOutliner",
				"Sequencer",
                "Slate",
                "SlateCore",
                "ToolMenus",
                "ToolWidgets",
                "WorkspaceMenuStructure",
			}
		);
	}
}
