// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AudioInsights : ModuleRules
{
	public AudioInsights(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange
		(
			new string[]
			{
				"Core",
				"RewindDebuggerRuntimeInterface",
				"TraceInsights",
				"TraceServices",
				"ToolWidgets",
			}
		);	
		
		PrivateDependencyModuleNames.AddRange
		(
			new string[]
			{
				"AudioMixerCore",
				"AudioWidgetsCore",
				"BuildSettings",
				"CoreUObject",
				"DeveloperSettings",
				"InputCore",
				"OutputLog",
				"SessionServices",
				"Slate",
				"SlateCore",
				"Sockets",
				"TraceAnalysis",
				"TraceLog",
				"ToolMenus",
			}
		);

		if (Target.bCompileAgainstEngine)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Engine",
				});

			PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"UnrealEd",
			});
		}
	}
}
