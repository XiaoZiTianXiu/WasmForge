// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class VisualGraphUtils : ModuleRules
{
    public VisualGraphUtils(ReadOnlyTargetRules Target) : base(Target)
    {
        PublicDependencyModuleNames.AddRange(
            new string[] {
                "Core",
                "CoreUObject",
                "Engine",
            }
        );
        
        if (Target.bBuildEditor == true)
        {
	        PublicDependencyModuleNames.AddRange(
		        new string[]
		        {
			        "ApplicationCore",
		        }
	        );
        }        
    }
}
