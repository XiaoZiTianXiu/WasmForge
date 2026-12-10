// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AvalancheInteractiveTools : ModuleRules
{
	public AvalancheInteractiveTools(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"Slate",
				"SlateCore"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Avalanche",
				"AvalancheInteractiveToolsRuntime",
				"AvalancheViewport",
				"AvalancheText",
				"DeveloperSettings",
				"EditorFramework",
				"EditorInteractiveToolsFramework",
				"InputCore",
				"InteractiveToolsFramework",
				"PlacementMode",
				"Projects",
				"ToolMenus",
				"TypedElementRuntime",
				"UnrealEd",
				"WidgetRegistration"
			}
		);

		ShortName = "AvIntTools";
	}
}
