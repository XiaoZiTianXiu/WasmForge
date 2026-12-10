// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AnimGenOfflineRuntime : ModuleRules
{
	public AnimGenOfflineRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"CineCameraRigs",
				"MovieSceneAnimMixer",
				"UAFAnimGraph",
				"UAFAnimNode",
				"UAF",
				"IKRig",
				"MovieSceneTracks",
				"MovieScene",
				"UniversalObjectLocator"
			}
			);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Engine",
				"SlateCore",
				"LevelSequence"
			}
			);

	}
}
