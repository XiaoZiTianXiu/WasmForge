// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class SceneStateGameplayEditor : ModuleRules
{
    public SceneStateGameplayEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "Core",
                "CoreUObject",
                "Engine",
                "LevelEditor",
                "SceneState",
                "SceneStateBlueprint",
                "SceneStateBlueprintEditor",
                "SceneStateGameplay",
                "Sequencer",
                "SequencerCore",
                "Slate",
                "SlateCore",
                "UnrealEd",
            }
        );
    }
}
