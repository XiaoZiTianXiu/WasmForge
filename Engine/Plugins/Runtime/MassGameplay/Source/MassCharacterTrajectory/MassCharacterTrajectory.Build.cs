// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class MassCharacterTrajectory : ModuleRules
	{
		public MassCharacterTrajectory(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

			PublicDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"CoreUObject",
					"Engine",
					"MassCore",
					"MassEntity",
					"MassCommon",
					"MassMovement",
					"PoseSearch",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"MassSpawner",
				}
			);
		}
	}
}
