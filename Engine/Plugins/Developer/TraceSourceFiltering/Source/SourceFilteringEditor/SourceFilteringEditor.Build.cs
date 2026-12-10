// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class SourceFilteringEditor : ModuleRules
{
    public SourceFilteringEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PrivateDependencyModuleNames.AddRange(
                new string[] {
                    "Core",
                    "CoreUObject",
                    "Slate",
                    "SlateCore",
                    "InputCore",
                    "TraceServices",
                    "TraceInsights",
					"TraceAnalysis",
					"WorkspaceMenuStructure",
                    "SourceFilteringCore",
					"PropertyPath",
					"GameplayInsights"
                }
            );
		
        if (Target.bCompileAgainstEngine)
        {
            PrivateDependencyModuleNames.AddRange(
				new string[] {
					 "Engine",
					 "SourceFilteringTrace"
				}
			);
        }

        if (Target.bBuildEditor)
        {
            PrivateDependencyModuleNames.AddRange(
				new string[] {
					"EditorFramework",
					"UnrealEd",                 
				}
			);
        }
    }
}
