// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class DataLinkJsonEditor : ModuleRules
{
    public DataLinkJsonEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
                "Json",
			}
		);

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "AssetTools",
                "BlueprintGraph",
                "ContentBrowser",
                "Core",
                "CoreUObject",
                "DataLinkEditor",
                "Engine",
                "JsonUtilities",
                "Slate",
                "SlateCore",
                "ToolMenus",
                "UnrealEd",
            }
        );
    }
}