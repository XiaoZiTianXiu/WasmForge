// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class TakesCore : ModuleRules
{
	public TakesCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"NamingTokens", 
				"TakeMovieScene",
			}
		);

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"AssetRegistry",
				"LevelSequence",
				"SlateCore",
				"MovieScene",
				"MovieSceneTracks",
				"Engine",
				"SequenceRuntimeRecorder",
				"SerializedRecorderInterface"
			}
		);
		
		PublicIncludePathModuleNames.AddRange(
			new string[]
			{
				"TakeRecorderNamingTokens",
				"TakeTrackRecorders"
			}
		);

		if (Target.bBuildEditor == true)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"EditorFramework",
					"UnrealEd",
				}
			);

			PublicDependencyModuleNames.AddRange(
				new string[] {
					"MovieSceneTools",
					"LevelSequenceEditor",
				}
			);
		}
	}
}
