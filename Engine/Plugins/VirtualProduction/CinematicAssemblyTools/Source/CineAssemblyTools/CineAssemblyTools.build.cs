// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class CineAssemblyTools : ModuleRules
	{
		public CineAssemblyTools(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Engine",
					"LevelSequence",
					"NamingTokens",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Json",
					"JsonUtilities",
					"MovieScene",
					"MovieSceneTracks",
					"SlateCore",
					"UniversalObjectLocator"
				}
			);

			if (Target.bBuildEditor == true)
			{
				PrivateDependencyModuleNames.Add("MovieSceneTools");
			}
		}
	}
}
