// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class InterchangeAxF : ModuleRules
{
    public InterchangeAxF(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		//OptimizeCode = CodeOptimization.Never;

        PublicDependencyModuleNames.AddRange(
            new string[]
            {
                "Core",
			}
            );


        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "Core",
                "CoreUObject",
                "Engine",
                "Slate",
                "SlateCore",
                "UnrealEd",
                "MaterialEditor",
                "InterchangeCore",
                "InterchangeEngine",
                "InterchangeImport",
                "InterchangeNodes",
                "InterchangeFactoryNodes",
                "InterchangePipelines",
                "InterchangeAxFAssets",
                "Json"
            }
            );
    }
}
