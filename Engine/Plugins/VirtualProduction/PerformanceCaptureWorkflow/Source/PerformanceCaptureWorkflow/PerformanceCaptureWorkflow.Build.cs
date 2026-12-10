// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class PerformanceCaptureWorkflow : ModuleRules
{
	public PerformanceCaptureWorkflow(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		ShortName = "PCWF";

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CommonUI",
				"PlacementMode"
			}
			);
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Engine",
				"Slate",
				"SlateCore",
				"DeveloperSettings",
				"Settings",
				"PerformanceCaptureCore",
				"LiveLink",
				"LiveLinkInterface",
				"IKRig", 
				"LiveLinkAnimationCore",
				"LevelSequence",
				"Projects",
				"InputCore",
				"EditorFramework",
				"MainFrame",
				"UnrealEd",
				"ToolMenus",
				"ModelViewViewModel",
				"UMG",
				"UMGEditor",
				"Blutility",
				"EditorSubsystem",
				"AnimationCore", 
				"DataTableEditor",
				"AssetDefinition",
				"EngineAssetDefinitions",
				"CinematicCamera",
				"TakeRecorderSources", 
				"TakesCore",
				"SubobjectDataInterface",
				"NamingTokens",
				"PerformanceCaptureWorkflowRuntime", 
				"WorkspaceMenuStructure",
				"MovieScene"
			}
			);
	}
}
