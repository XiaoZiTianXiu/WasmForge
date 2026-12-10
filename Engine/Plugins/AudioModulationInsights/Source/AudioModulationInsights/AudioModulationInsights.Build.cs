// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AudioModulationInsights : ModuleRules
{
	public AudioModulationInsights(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"AudioInsights",
				"Core",
				"CoreUObject",
			}
		);
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AudioMixerCore",
				"InputCore",
				"Projects",
				"Slate",
				"SlateCore",
				"TraceAnalysis",
			}
		);

		if (Target.bCompileAgainstEditor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AudioInsightsEditor",
					"Engine",
				}
			);
		}
	}
}
