// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class MovieSceneAnimMixer : ModuleRules
	{
		public MovieSceneAnimMixer(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"DeveloperSettings",
					"MovieScene",
					"MovieSceneTracks",
					"AnimGraphRuntime",
					"UAF",
					"UAFAnimGraph",
					"UAFAnimNode",
					"GameplayTags",
					"SlateCore",
					"UAFMirroring"
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"MovieSceneTracks",
				}
			);

			if (Target.bBuildDeveloperTools)
			{
				PrivateDependencyModuleNames.Add("Settings");
			}

			if (Target.bBuildWithEditorOnlyData && Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.AddRange(new string[]
					{
						"EditorFramework",
						"UnrealEd",
					});
			}
		}
	}
}