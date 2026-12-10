// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

// Experimental test module. please refrain from depending on it until this warning is removed
public class TedsAssetData : ModuleRules
{
	public TedsAssetData(ReadOnlyTargetRules Target) : base(Target)
	{
		// Enable truncation warnings in this module
		CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Warning;

		ShortName = "TEDSAssetD";

		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		if (Target.bBuildEditor)
		{
			PublicIncludePaths.AddRange(new string[] { });
			PrivateIncludePaths.AddRange(new string[] { });

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AssetTools",
					"AssetDefinition",
					"AssetRegistry",
					"ContentBrowserData",
					"Core",
					"CoreUObject",
					"Engine",
					"Slate",
					"SlateCore",
					"TedsAlerts",
					"TedsTableViewer",
					"ToolMenus",
					"ToolWidgets",
					"TypedElementFramework",
					"UnrealEd",
				});

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Projects",
					"ContentBrowser"
				});

		}
	}
}
