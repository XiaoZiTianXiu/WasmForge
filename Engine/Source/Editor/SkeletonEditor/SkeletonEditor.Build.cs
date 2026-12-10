// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedTargetTypes(TargetType.Editor, TargetType.Program)]
public class SkeletonEditor : ModuleRules
{
	public SkeletonEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"Engine",
				"ApplicationCore",
				"InputCore",
				"Slate",
				"SlateCore",
				"EditorFramework",
				"UnrealEd",
				"Persona",
				"AnimGraph",
				"AnimGraphRuntime",
				"ContentBrowser",
				"AssetRegistry",
				"BlueprintGraph",
				"Kismet",
				"PinnedCommandList",
				"ToolMenus",
				"EditorWidgets",
				"ToolWidgets",
				"AnimationCore",
				"AnimationWidgets", 
			}
		);

        PublicIncludePathModuleNames.AddRange(
            new string[] {
                "Persona",
                "AnimationWidgets",
            }
        );

        PrivateIncludePathModuleNames.AddRange(
            new string[] {
                "PropertyEditor",
                "MeshBoneReduction",
            }
        );

        DynamicallyLoadedModuleNames.AddRange(
			new string[] {
				"PropertyEditor",
				"MeshBoneReduction",
			}
		);
	}
}
