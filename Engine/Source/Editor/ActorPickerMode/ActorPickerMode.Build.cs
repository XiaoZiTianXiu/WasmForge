// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedTargetTypes(TargetType.Editor, TargetType.Program)]
public class ActorPickerMode : ModuleRules
{
    public ActorPickerMode(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"Engine",
                "InputCore",
                "InteractiveToolsFramework",
                "Slate",
                "SlateCore",
				"EditorFramework",
				"UnrealEd",
				"EditorInteractiveToolsFramework",
			}
		);

		DynamicallyLoadedModuleNames.AddRange(
			new string[]
			{
				"LevelEditor",
			}
		);
	}
}
