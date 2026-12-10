// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ContextualAnimationEditor : ModuleRules
{
	public ContextualAnimationEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"AIModule",
				"NavigationSystem",
				"ContextualAnimation",
				"MotionWarping",
				"GameplayTags"
			}
			);			
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Engine",
				"Slate",
				"SlateCore",
				"InputCore",
				"EditorFramework",
				"UnrealEd",
				"LevelEditor",
				"DetailCustomizations",
				"EditorStyle",
				"Projects",
				"AssetTools",
				"EditorWidgets",
				"PropertyEditor",
				"KismetWidgets",
				"AdvancedPreviewScene",
				"GraphEditor",
				"SequencerWidgets",
				"MovieScene",
				"SequencerCore",
				"Sequencer",
				"MovieSceneTracks",
				"MovieSceneTools",
				"ClassViewer",
				"Persona",
				"RenderCore",
				"BlueprintGraph",
				"AnimGraph"
			}
			);
	}
}
