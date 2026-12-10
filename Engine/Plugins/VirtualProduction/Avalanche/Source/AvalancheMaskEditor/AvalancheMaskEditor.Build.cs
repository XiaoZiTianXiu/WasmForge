// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AvalancheMaskEditor : ModuleRules
{
	public AvalancheMaskEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
            });

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"ActorModifierCore",
				"Avalanche",
				"AvalancheEditorCore",
				"AvalancheMask",
				"AvalancheModifiers",
				"AvalancheShapes",
				"CoreUObject",
				"DynamicMaterialEditor",
				"EditorFramework",
				"EditorSubsystem",
				"Engine",
				"GeometryMask",
				"GeometryMaskEditor",
				"InputCore",
				"LevelEditor",
				"MediaPlateEditor",
				"Projects",
				"Slate",
				"SlateCore",
				"ToolMenus",
				"TypedElementFramework",
				"TypedElementRuntime",
				"UnrealEd",
			});
    }
}
