// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class TranslationEditor : ModuleRules
{
	public TranslationEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateIncludePathModuleNames.Add("LocalizationService");

		PrivateIncludePathModuleNames.AddRange(
			new string[] {
				"DesktopPlatform",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"ApplicationCore",
				"EngineSettings",
				"InputCore",
				"Json",
				"Slate",
				"SlateCore",
				"SourceControl",
				"MessageLog",
				"LocalizationService",
				"ToolMenus",
			}
		);

		if (Target.bBuildEditor)
		{
			PublicIncludePathModuleNames.Add("LevelEditor");
			PublicIncludePathModuleNames.Add("WorkspaceMenuStructure");

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"PropertyEditor",
					"EditorFramework",
					"UnrealEd",
					"GraphEditor",
					"Documentation",
					"LocalizationCommandletExecution",
				}
			);

			DynamicallyLoadedModuleNames.AddRange(
				new string[] {
					"WorkspaceMenuStructure",
					"DesktopPlatform",
				}
			);
		}

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"Engine",
				"Localization",
			}
		);
	}
}
