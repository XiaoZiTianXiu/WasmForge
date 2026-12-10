// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class DoodleSequencer : ModuleRules
{
	public DoodleSequencer(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Doodle",
				"DoodleEditor",
				"DoodleMovieScene",
				"Engine",
				"InputCore",
				"LevelSequence",
				"MovieScene",
				"MovieSceneTracks",
				"Sequencer",
				"SequencerCore",
				"Slate",
				"SlateCore",
				"UnrealEd",
			}
		);
	}
}
