// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AvalancheTransitionEditor : ModuleRules
{
    public AvalancheTransitionEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(
            new string[]
            {
                "AvalancheTag",
                "Core",
                "CoreUObject",
                "StateTreeEditorModule",
            }
        );

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "ApplicationCore",
                "AssetDefinition",
                "AssetTools",
                "AvalancheCore",
                "AvalancheTransition",
                "DeveloperSettings",
                "EditorStyle",
                "Engine",
                "InputCore",
                "MessageLog",
                "Projects",
                "PropertyBindingUtils",
                "PropertyEditor",
                "Slate",
                "SlateCore",
                "StateTreeModule",
                "StructUtilsEditor",
                "ToolMenus",
                "UnrealEd",
            }
        );
    }
}
