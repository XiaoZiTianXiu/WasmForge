// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

[SupportedPlatforms("Mac")]
public class MacMenu : ModuleRules
{
    public MacMenu(ReadOnlyTargetRules Target) : base(Target)
    {
        bRequiresPlatformSDK = true;

        PrivateIncludePaths.Add(Path.Combine(ModuleDirectory, "../../Slate/Private"));

        PublicDependencyModuleNames.AddRange(
            new string[]
            {
                "Core",
            }
        );

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "CoreUObject",
                "InputCore",
                "Slate",
                "SlateCore"
            }
        );
        
        if (Target.bCompileAgainstApplicationCore)
        {
	        PublicDependencyModuleNames.Add("ApplicationCore");
        }

    }
}