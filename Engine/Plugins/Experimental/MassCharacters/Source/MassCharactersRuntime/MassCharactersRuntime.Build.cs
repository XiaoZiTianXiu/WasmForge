// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MassCharactersRuntime : ModuleRules
{
	public MassCharactersRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"Engine",
				"GameFeatures",
				"NetCore",
				"MassCore",
				"MassEntity",
				"MassActors",
				"MassCommon",
				"MassLOD",
				"MassReplication",
				"MassSimulation",
				"MassSpawner",
				"MassNetwork",
				"MassRepresentation",
				"MassMovement",
				"ModularGameplay",
				"WorldConditions",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AnimToTexture",
				"CoreUObject",
				"Chooser",
				"DataRegistry",
				"Projects",
			}
		);
		
		SetupIrisSupport(Target);
	}
}
