// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedTargetTypes(TargetType.Editor, TargetType.Program)]
public class AnimationEditor : ModuleRules
{
	public AnimationEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"Engine",
                "InputCore",
				"Slate",
				"SlateCore",
                
				"EditorFramework",
                "UnrealEd",
                "Persona",
                "SkeletonEditor",
                "Kismet",
                "AnimGraph",
				"ToolMenus",
				"TypedElementRuntime"
            }
		);

        PrivateIncludePathModuleNames.AddRange(
            new string[] {
                "PropertyEditor",
                "SequenceRecorder",
            }
        );

		PublicIncludePathModuleNames.AddRange(
			new string[] {
				"Persona",
			}
		);

		DynamicallyLoadedModuleNames.AddRange(
            new string[] {
                "PropertyEditor",
                "SequenceRecorder",
            }
        );
    }
}
