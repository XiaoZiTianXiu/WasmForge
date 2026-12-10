// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class InstancedActors : ModuleRules
	{
		public InstancedActors(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

			PublicDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"CoreUObject",
					"Engine",
					"GameplayTags",
					"MassCore",
					"MassEntity",
					"MassCommon",
					"MassActors",
					"MassRepresentation",
					"MassSpawner",
					"MassLOD",
					"MassSmartObjects",
					"MassSignals",
					"DataRegistry",
					"DeveloperSettings",
					"NetCore",
					"GameFeatures"
				}
			);

			if (Target.bBuildEditor == true)
			{
				PrivateDependencyModuleNames.Add("UnrealEd");
			}

			if (Target.Configuration != UnrealTargetConfiguration.Shipping)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[] {
						"InputCore",
						"MassGameplayDebug"
					}
				);
			}

			SetupGameplayDebuggerSupport(Target);
			SetupIrisSupport(Target);
		}
	}
}
