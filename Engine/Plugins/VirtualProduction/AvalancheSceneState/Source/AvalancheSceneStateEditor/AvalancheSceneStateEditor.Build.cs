// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AvalancheSceneStateEditor : ModuleRules
{
    public AvalancheSceneStateEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "AvalancheEditorCore",
                "AvalancheSceneState",
                "AvalancheSceneStateBlueprint",
                "BlueprintGraph",
                "Core",
                "CoreUObject",
                "Engine",
                "KismetWidgets",
                "Projects",
                "PropertyEditor",
                "RemoteControlLogic",
                "SceneStateBlueprint",
                "SceneStateBlueprintEditor",
                "SceneStateGameplay",
                "Slate",
                "SlateCore",
                "StructUtilsEditor",
                "ToolMenus",
                "UnrealEd",
            }
        );
    }
}