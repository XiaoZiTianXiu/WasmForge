// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class DMXProtocolBlueprintGraph : ModuleRules
{
	public DMXProtocolBlueprintGraph(ReadOnlyTargetRules Target) : base(Target)
    {
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
                "DMXProtocol",
            }
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
                "ApplicationCore",
                "AssetRegistry",
                "AssetTools",
                "CoreUObject",
				"Kismet",
                "KismetCompiler",
                "UnrealEd",
                
                "PropertyEditor",
                
                "KismetWidgets",
                "Engine",
                "Slate",
                "SlateCore",
                "InputCore",
                "Json",
                "Projects",
                "BlueprintGraph",
                "GraphEditor",
				"DMXProtocolEditor"
            }
		);
	}
}