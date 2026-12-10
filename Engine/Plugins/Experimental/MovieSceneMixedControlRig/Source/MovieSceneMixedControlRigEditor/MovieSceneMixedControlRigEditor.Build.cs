// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class MovieSceneMixedControlRigEditor : ModuleRules
	{
		public MovieSceneMixedControlRigEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"Slate",
					"SlateCore",
					"UnrealEd",
					"EditorFramework",
					"LevelEditor",
					"LevelSequence",
					"MovieScene",
					"MovieSceneAnimMixer",
					"MovieSceneAnimMixerEditor",
					"MovieSceneTools",
					"MovieSceneTracks",
					"Sequencer",
					"ControlRig",
					"ControlRigEditor",
					"UAFAnimNode",
					"AsyncFunctionResult",
					"MovieSceneAnimMixerScripting",
				}
			);

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"ToolsetCore",
				}
			);
		}
	}
}
