// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class DMXPixelMappingBlueprintGraph : ModuleRules
{
	public DMXPixelMappingBlueprintGraph(ReadOnlyTargetRules Target) : base(Target)
	{
		ShortName = "DMXPxlMapBPGraph";
		
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"BlueprintGraph",
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"KismetCompiler",
				"BlueprintGraph",
				
				"Engine",
				"Slate",
				"SlateCore",
				"InputCore",
				"GraphEditor",
				"UnrealEd",
				"DMXPixelMappingRuntime",
			}
		);
	}
}
