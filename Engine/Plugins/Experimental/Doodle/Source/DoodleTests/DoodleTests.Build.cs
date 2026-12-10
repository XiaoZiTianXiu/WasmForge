// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class DoodleTests : ModuleRules
{
    public DoodleTests(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "AutomationTest",
                "Core",
                "CoreUObject",
                "Doodle",
                "DoodleEditor",
                "DoodleSlate",
                "Engine",
                "GeometryAlgorithms",
                "GeometryCore",
                "ImageCore",
                "Slate",
                "SlateCore",
            }
        );
    }
}
