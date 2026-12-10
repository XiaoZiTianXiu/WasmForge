// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AudioInsightsEditor : ModuleRules
{
	public AudioInsightsEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange
		(
			new string[]
			{
				"AudioInsights",
				"AudioMixerCore",
				"Core",
				"EditorSubsystem",
			}
		);	
		
		PrivateDependencyModuleNames.AddRange
		(
			new string[]
			{
				"AsyncFunctionResult",
				"AudioMixer",
				"AudioWidgets",
				"AudioWidgetsCore",
				"CoreUObject",
				"DeveloperSettings",
				"Engine",
				"InputCore",
				"OutputLog",
				"Projects",
				"SignalProcessing",
				"Slate",
				"SlateCore",
				"TraceAnalysis",
				"TraceLog",
				"UnrealEd",
				"WorkspaceMenuStructure",
			}
		);
	}
}
