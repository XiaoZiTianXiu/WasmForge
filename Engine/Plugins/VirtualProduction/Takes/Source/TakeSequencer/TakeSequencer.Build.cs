// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class TakeSequencer : ModuleRules
{
	public TakeSequencer(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				
				"Slate",
				"SlateCore",
				"UnrealEd"
			}
		);

		PublicDependencyModuleNames.AddRange(
			new string[] {
                "MovieScene",
                "MovieSceneTracks",
                "MovieSceneTools",
				"Sequencer",
				"TakeMovieScene",
				"Engine",
            }
        );
	}
}
