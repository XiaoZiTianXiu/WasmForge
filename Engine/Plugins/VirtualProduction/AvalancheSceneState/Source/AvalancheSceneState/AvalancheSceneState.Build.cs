// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AvalancheSceneState : ModuleRules
{
	public AvalancheSceneState(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"AvalancheRemoteControl",
				"AvalancheSequence",
				"AvalancheTag",
				"Core",
				"CoreUObject",
				"SceneState",
				"SceneStateBinding",
				"SceneStateTasks",
				"SceneStateGameplay",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Avalanche",
				"Engine",
				"PropertyBindingUtils",
				"RemoteControl",
				"RemoteControlLogic",
				"SceneStateEvent",
			}
		);

		if (Target.Type == TargetRules.TargetType.Editor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"SceneStateBlueprint",
					"SceneStateBlueprintEditor",
				});
		}
	}
}