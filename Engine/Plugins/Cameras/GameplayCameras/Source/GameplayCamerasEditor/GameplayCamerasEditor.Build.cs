// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class GameplayCamerasEditor : ModuleRules
{
	public GameplayCamerasEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateIncludePathModuleNames.AddRange(
			new string[] 
			{
				"Kismet",
				"EditorWidgets",
				"MessageLog",
			}
		);

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"EditorSubsystem",
				"MovieScene",
			}
		);

		// UGameplayCamerasEditorSubsystem's script access is only compiled from 6.0, where ToolsetCore exists.
		if (Target.Version.MajorVersion >= 6)
		{
			PublicDependencyModuleNames.Add("ToolsetCore");
		}

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"ApplicationCore",
				"AssetDefinition",
				"AssetRegistry",
				"AssetTools",
				"BlueprintGraph",
				"CinematicCamera",
				"ContentBrowser",
				"Core",
				"CoreUObject",
				"CurveEditor",
				"DeveloperSettings",
				"EditorFramework",
				"EditorSubsystem",
				"Engine",
				"GameplayCameras",
				"GameplayCamerasUncookedOnly",
				"GraphEditor",
				"InputCore",
				"InteractiveToolsFramework",
				"Kismet",
				"KismetWidgets",
				"LevelEditor",
				"MovieScene",
				"MovieSceneTools",
				"MovieSceneTracks",
				"Projects",
				"RenderCore",
				"RewindDebuggerInterface",
				"RHI",
				"Sequencer",
				"Slate",
				"SlateCore",
				"StructUtilsEditor",
				"StructViewer",
				"TimeManagement",
				"ToolMenus",
				"ToolWidgets",
				"TraceAnalysis",
				"TraceInsights",
				"TraceLog",
				"TraceServices",
				"UnrealEd",
			}
		);

		var DynamicModuleNames = new string[] {
			"PropertyEditor",
			"WorkspaceMenuStructure",
		};

		foreach (var Name in DynamicModuleNames)
		{
			PrivateIncludePathModuleNames.Add(Name);
			DynamicallyLoadedModuleNames.Add(Name);
		}
	}
}

