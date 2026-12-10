// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class FunctionalTestingEditor : ModuleRules
{
    public FunctionalTestingEditor(ReadOnlyTargetRules Target) : base(Target)
	{
        PublicDependencyModuleNames.AddRange
        (
            new string[] {
				"Core",
                "InputCore",
                "CoreUObject",
                "SlateCore",
                "Slate",
                
                "Engine",
                "AssetRegistry"
			}
        );
        
        PrivateDependencyModuleNames.AddRange(
             new string[] {
				"AssetDefinition",
				"EditorFramework",
                "UnrealEd",
                "LevelEditor",
                "SessionFrontend",
                "FunctionalTesting",
                "PlacementMode",
                "WorkspaceMenuStructure",
                "ScreenShotComparisonTools",
                "ToolMenus",
            }
         );
	}
}
