// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class Buoyancy : ModuleRules
{
	public Buoyancy(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"Engine",
				"Water",
				"ChaosUserDataPT",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"ChaosCore",
				"Chaos",
				"PhysicsCore",
				"DeveloperSettings",
			}
		);
	}
}