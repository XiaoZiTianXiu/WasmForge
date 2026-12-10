// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AvalancheMRQEditor : ModuleRules
{
    public AvalancheMRQEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "Avalanche",
                "AvalancheMRQ",
                "AvalancheMedia",
                "AvalancheMediaEditor",
                "AvalancheSequence",
                "AvalancheSequencer",
                "Core",
                "CoreUObject",
                "DeveloperSettings",
                "Engine",
                "MovieRenderPipelineCore",
                "MovieRenderPipelineEditor",
                "MovieRenderPipelineRenderPasses",
                "RemoteControl",
                "Slate",
                "SlateCore",
                "UnrealEd", 
            }
        );
    }
}