// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class VariantManagerContentEditor : ModuleRules
	{
		public VariantManagerContentEditor(ReadOnlyTargetRules Target)
			: base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"AssetDefinition",
					"ContentBrowser",
					"Core",
					"CoreUObject",
					"EditorFramework",
					"Engine",
					"ToolMenus",
					"UnrealEd",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"InputCore", // For ListView keyboard control
					"Projects",
					"Slate",
					"SlateCore",
					"VariantManagerContent",
					"WorkspaceMenuStructure",
				}
			);
		}
	}
}
