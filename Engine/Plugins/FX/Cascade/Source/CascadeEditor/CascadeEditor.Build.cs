// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class CascadeEditor : ModuleRules
{
	public CascadeEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicIncludePathModuleNames.AddRange(
			new string[] {
				"DistCurveEditor",
				"UnrealEd",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"AssetDefinition",
                "AppFramework",
				"AssetRegistry",
				"CascadeRuntime",
				"CollectionManager",
				"ContentBrowser",
				"Core",
				"CoreUObject",
				"DeveloperSettings",
                "InputCore",
				"Engine",
				"Slate",
				"SlateCore",
				"DistCurveEditor",
				"EditorFramework",
				"ApplicationCore",
				"UnrealEd",
				"ToolMenus",
				"PropertyEditor",
				"RHI",
				"RenderCore",
				"PhysicsCore",
				"MovieScene",
				"MovieSceneTracks",
				"MovieSceneTools",
				"Sequencer",
				"SequencerCore",
				"SequenceRecorder",
				"SequenceRecorderSections",
				"TakeTrackRecorders"
			}
		);

		PrivateIncludePaths.Add(System.IO.Path.Combine(EngineDirectory, "Source/Editor/MovieSceneTools/Private"));

		DynamicallyLoadedModuleNames.AddRange(
			new string[] {
				"MainFrame"
			}
		);
	}
}
