// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AnimationAssistantToolset : ModuleRules
{
	public AnimationAssistantToolset(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"ToolsetRegistry",
				"MovieScene",
				"MovieSceneTracks",
				"LevelSequence",
			}
			);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"PythonScriptPlugin",
				"Slate",
				"SlateCore",
				"UnrealEd",
				"Sequencer",
				"SequencerScripting",
				"SequencerScriptingEditor",
				"MovieSceneTools",
				"BlueprintGraph",
				"Kismet",
			}
			);
	}
}
