// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class MaterialValidation : ModuleRules
	{
		public MaterialValidation(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(new string[] {
				"AssetDefinition",
				"ContentBrowser",
				"ToolMenus",
				"Core",
				"CoreUObject",
				"DataValidation",
				"DeveloperSettings",
				"Engine",
				"Projects",
				"PropertyEditor",
				"InputCore",
				"MaterialEditor",
				"RHI",
				"Slate",
				"SlateCore",
				"SourceControl",
				"UnrealEd",
				"Renderer",
			});
		}
	}
}