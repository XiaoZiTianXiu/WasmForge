// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class TakeRecorder : ModuleRules
{
	public TakeRecorder(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"AppFramework",
				"AssetRegistry",
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore",
				"LevelSequence",
				"MovieScene",
				"TakesCore",
				"TakeMovieScene",
				"TimeManagement",
				"Slate",
				"SlateCore",
				"Analytics",
				"NamingTokens"
			}
		);

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"UMG",
                "TakeTrackRecorders",
                "SerializedRecorderInterface",
				"TraceLog"
            }
        );

		PublicIncludePathModuleNames.AddRange(
			new string[]
			{
				"TakeRecorderNamingTokens"
			}
		);

		if (Target.bBuildEditor == true)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"AssetDefinition",
					"ContentBrowser",
					"ClassViewer",
					"EditorStyle",
					"EditorWidgets",
					"LevelEditor",
					"MovieSceneTools",
					"PropertyEditor",
					"EditorFramework",
					"UnrealEd",
					"WorkspaceMenuStructure",
					"SequencerCore",
					"NamingTokensUI",
					"ToolMenus",
					"ToolWidgets",
				}
			);

			PublicDependencyModuleNames.AddRange(
				new string[] {
					"EditorSubsystem",
					"Sequencer"
				}
			);
		}
	}
}
