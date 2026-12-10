// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AssetProvenanceUI : ModuleRules
{
	public AssetProvenanceUI(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
			}
			);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetProvenance",
				"ContentBrowser",
				"CoreUObject",
				"DesktopPlatform",
				"Engine",
				"InputCore",
				// The details customization that picks a sensitive data storage service from the registered ones.
				"PropertyEditor",
				// ISettingsModule, so the notification about unstorable sensitive data can open the provenance settings.
				"Settings",
				"Slate",
				"SlateCore",
				"ToolMenus",
				"ToolWidgets",
				"UnrealEd",
			}
			);
	}
}
