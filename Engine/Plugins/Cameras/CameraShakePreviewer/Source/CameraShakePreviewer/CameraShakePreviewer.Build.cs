// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class CameraShakePreviewer : ModuleRules
{
	public CameraShakePreviewer(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateIncludePathModuleNames.AddRange(
			new string[] {
				"WorkspaceMenuStructure",
				}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"ApplicationCore",
				"SlateCore",
				"AppFramework",
				"GameplayCameras",
				"LevelEditor",
				"MovieScene",
				"MovieSceneTracks",
				"PropertyEditor",
				"Slate",
				"ToolMenus",
				"EditorFramework",
				"UnrealEd",
			}
		);

		PublicDependencyModuleNames.AddRange(new string[] {
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore",
			}
		);
    }
}

