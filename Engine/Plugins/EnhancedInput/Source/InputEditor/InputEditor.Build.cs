// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class InputEditor : ModuleRules
	{
        public InputEditor(ReadOnlyTargetRules Target) : base(Target)
        {
			PublicDependencyModuleNames.AddRange(
				new string[] {
					"EnhancedInput",
                }
            );

            PrivateDependencyModuleNames.AddRange(
				new string[] {
					"AssetDefinition",
					"ApplicationCore",
					"BlueprintGraph",
                    "Core",
					"CoreUObject",
                    "DetailCustomizations",
                    "Engine",
                    "GraphEditor",
                    "InputCore",
					"KismetCompiler",
					"PropertyEditor",
                    "SharedSettingsWidgets",
                    "Slate",
                    "SlateCore",
                    "UnrealEd",
					"AssetTools",
					"DeveloperSettings",
					"EditorSubsystem",
					"ToolMenus",
					"ContentBrowser",
					"SourceControl",
					"GameplayTags",
                }
            );
        }
    }
}