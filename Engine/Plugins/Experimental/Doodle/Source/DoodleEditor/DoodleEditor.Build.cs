// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class DoodleEditor : ModuleRules
{
    public DoodleEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
        bAllowUETypesInNamespaces = true;

        // MacDoodleClipboard.cpp uses NSPasteboard, which needs the platform SDK headers.
        if (Target.Platform == UnrealTargetPlatform.Mac)
        {
            bRequiresPlatformSDK = true;
        }

        PublicDependencyModuleNames.AddRange(
            new string[]
            {
                "Core",
                "CoreUObject",
                "EditorSubsystem",
                "DoodleSlate",
                "Slate",
                "SlateCore",
                "ToolsetCore",
            }
        );

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "Analytics",
                "AnalyticsET",
                "AppFramework",
                "ApplicationCore",
                "AssetRegistry",
                "AssetTools",
                "ContentBrowser",
                "ContentBrowserData",
                "DeveloperSettings",
                "Doodle",
                "EditorStyle",
                "Engine",
                "GeometryCollectionEngine",
                "ImageCore",
                "LevelEditor",
                "Projects",
                "RenderCore",
                "RHI",
                "ToolMenus",
                "UMG",
                "UnrealEd",
                "InputCore",
                "WorldBookmark",
            }
        );

        if (Target.IsInPlatformGroup(UnrealPlatformGroup.Linux))
        {
            AddEngineThirdPartyPrivateStaticDependencies(Target, "SDL3");  // Used by the Linux image clipboard
        }
    }
}
