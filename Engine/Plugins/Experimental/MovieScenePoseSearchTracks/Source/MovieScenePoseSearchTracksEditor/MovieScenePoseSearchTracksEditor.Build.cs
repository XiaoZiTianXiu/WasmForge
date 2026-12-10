// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class MovieScenePoseSearchTracksEditor : ModuleRules
	{
		public MovieScenePoseSearchTracksEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"MovieScene",
					"MovieSceneTracks",
					"MovieSceneTools",
					"MovieScenePoseSearchTracks",
					"MovieSceneAnimMixer",
					"MovieSceneAnimMixerEditor",
					"LevelSequence",
					"AnimGraphRuntime",
					"UAF",
					"UAFAnimGraph",
					"UAFAnimNode",
					"UAFPoseSearch",
					"Sequencer",
					"SequencerCore",
					"SlateCore",
					"Slate",
					"UnrealEd",
					"PoseSearch"
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AsyncFunctionResult",
					"MovieSceneAnimMixerScripting",
					"ToolsetCore",
				}
			);
		}
	}
}