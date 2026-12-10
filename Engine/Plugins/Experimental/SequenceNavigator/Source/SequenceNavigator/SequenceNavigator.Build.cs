// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class SequenceNavigator : ModuleRules
{
	public SequenceNavigator(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicIncludePaths.AddRange(new string[]
		{
		});

		PrivateIncludePaths.AddRange(new string[]
		{
		});

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"SequencerCore"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"AppFramework",
			"BlueprintGraph",
			"CoreUObject",
			"DeveloperSettings",
			"Engine",
			"InputCore",
			"LevelSequence",
			"MovieScene",
			"MovieSceneTools",
			"MovieSceneTracks",
			"Projects",
			"Sequencer",
			"Slate",
			"SlateCore",
			"SourceControl",
			"ToolMenus",
			"ToolWidgets",
			"UnrealEd",
			"WorkspaceMenuStructure"
		});

		DynamicallyLoadedModuleNames.AddRange(new string[]
		{
		});
	}
}
