// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
    public class LidarPointCloudEditor : ModuleRules
    {
        public LidarPointCloudEditor(ReadOnlyTargetRules Target) : base(Target)
        {
            PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

            PrivateDependencyModuleNames.AddRange(
                new string[]
                {
                "AssetDefinition",
                "CoreUObject",
                "ContentBrowser",
				"ToolMenus",
                "Engine",
                "Slate",
                "SlateCore",
				"EditorFramework",
                "UnrealEd",
                "KismetWidgets",
                "PropertyEditor",
                "ApplicationCore",
                "InputCore",
                "MainFrame",
                "LidarPointCloudRuntime",
                "Projects",
                "UMG",
                "Core",
                "CoreUObject",
                "Engine",
                "RenderCore",
                "RHI",
                "AdvancedPreviewScene",
                "EditorInteractiveToolsFramework",
                "InteractiveToolsFramework",
                "StatusBar",
                "MeshDescription",
                "StaticMeshDescription"
                }
            );
        }
    }
}