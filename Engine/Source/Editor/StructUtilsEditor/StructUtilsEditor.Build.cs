// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	[SupportedTargetTypes(TargetType.Editor, TargetType.Program)]
	public class StructUtilsEditor : ModuleRules
	{
		public StructUtilsEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
			bAllowUETypesInNamespaces = true;

			PublicIncludePaths.AddRange(
				new string[] {
				}
			);

			PublicDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"CoreUObject",
					"Engine",
					"InputCore",
					"AssetTools",
					"UnrealEd",
					"Slate",
					"SlateCore",
					"PropertyEditor",
					"AIModule",
					"DetailCustomizations",
					"ComponentVisualizers",
					"DataHierarchyEditor"
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"ApplicationCore",
					"RenderCore",
					"GraphEditor",
					"KismetWidgets",
					"PropertyEditor",
					"AIGraph",
					"ToolMenus",
					"BlueprintGraph",
					"KismetCompiler"
				}
			);
		}

	}
}
