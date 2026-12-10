// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class CacheTrackRecorder : ModuleRules
{
	public CacheTrackRecorder(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new[] {
				"Core",
				"CoreUObject",
				"Engine",
				"LevelEditor",
				"LevelSequence",
				"MovieScene",
				"TakesCore",
				"TakeMovieScene",
				"Settings",
				"Slate",
				"SlateCore",
				"UnrealEd",
			}
		);

		PublicDependencyModuleNames.AddRange(
			new[] {
				"TakeTrackRecorders",
				"Sequencer",
			}
		);
	}
}
