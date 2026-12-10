// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AvalancheComponentVisualizers : ModuleRules
{
	public AvalancheComponentVisualizers(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"ComponentVisualizers",
				"Core",
				"CoreUObject",
				"Engine",
				"SlateCore"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Avalanche",
				"AvalancheViewport",
				"CustomDetailsView",
				"GeometryFramework",
				"DeveloperSettings",
				"EditorFramework",
				"Slate",
				"UnrealEd"
			}
		);

		ShortName = "AvCompViz";
	}
}
