// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ComposureLayersEditor : ModuleRules
{
	public ComposureLayersEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"Engine",
                "InputCore",
				"Slate",
				"SlateCore",
				"UnrealEd",
				"SceneOutliner",
                "WorkspaceMenuStructure",
				"Composure",
				"ClassViewer",
				"DetailCustomizations",
				"PropertyEditor",
				"BlueprintMaterialTextureNodes",
				"AppFramework",
				"LevelEditor",
				"ContentBrowser",
				"MediaIOCore",
				"RHI",
				"RenderCore"
            }
		);

		PublicIncludePathModuleNames.AddRange(
			new string[] {
				"EditorFramework",
				"UnrealEd",
			}
		);
	}
}
