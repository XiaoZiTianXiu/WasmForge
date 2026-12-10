// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class LevelSnapshots : ModuleRules
{
    public LevelSnapshots(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicIncludePaths.AddRange(
	        new string[] 
	        {
		        Path.Combine(ModuleDirectory, "Public", "Data"),
		        Path.Combine(ModuleDirectory, "Public", "Restorability"),
		        Path.Combine(ModuleDirectory, "Public", "Settings")
	        }
        );
        PrivateIncludePaths.AddRange(
	        new string[] 
	        {
		        Path.Combine(ModuleDirectory, "Private", "Archive"),
		        Path.Combine(ModuleDirectory, "Private", "Data")
	        }
        );
        
        PublicDependencyModuleNames.AddRange(
            new string[]
            {
                "Core",
                "TraceLog"
            }
            );

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
	            "Core",
                "CoreUObject",
                "Engine",
                "Landscape",
                "LevelSnapshotFilters"
            }
            );

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange( new string[]
			{
				"UnrealEd", // This is needed for undo / redo system in editor
				"Settings",	// For registering settings
				"Projects"	// For determining enabled plugins
			});
		}
	}
}
