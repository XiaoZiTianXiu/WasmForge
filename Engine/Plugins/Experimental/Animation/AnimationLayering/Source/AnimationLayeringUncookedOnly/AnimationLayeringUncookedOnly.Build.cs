// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AnimationLayeringUncookedOnly : ModuleRules
{
    public AnimationLayeringUncookedOnly(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(
            new string[]
            {
	            "AnimationCore",
	            "AnimGraph",
	            "AnimGraphRuntime",
	            "AnimationLayering",
	            "Core",
	            "ToolMenus",
				"AnimationModifierLibrary",
			}
        );

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "CoreUObject",
                "Engine",
                "Slate",
                "SlateCore",
                "PropertyEditor",
            }
        );
        
        if (Target.bBuildEditor == true)
        {
	        PrivateDependencyModuleNames.AddRange(
		        new string[]
		        {
			        "BlueprintGraph",
			        "EditorFramework",
			        "Kismet",
			        "UnrealEd",
		        }
	        );
        }
    }
}