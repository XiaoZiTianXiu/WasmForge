// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class SceneStateBlueprintEditor : ModuleRules
{
    public SceneStateBlueprintEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(
            new string[]
            {
                "Core",
                "CoreUObject",
                "SceneStateEditor",
                "UnrealEd",
            }
        );

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "AssetDefinition",
                "BlueprintGraph",
                "DetailCustomizations",
                "Engine",
                "GraphEditor",
                "InputCore",
                "Kismet",
                "KismetCompiler",
                "KismetWidgets",
                "PropertyBindingUtils",
                "PropertyBindingUtilsEditor",
                "PropertyEditor",
                "SceneState",
                "SceneStateBinding",
                "SceneStateBlueprint",
                "SceneStateEvent",
                "SceneStateMachineEditor",
                "SceneStateMachineGraph",
                "SceneStateTransitionGraph",
                "Slate",
                "SlateCore",
                "StructUtilsEditor",
                "ToolMenus",
                "ToolWidgets",
            }
        );
    }
}
