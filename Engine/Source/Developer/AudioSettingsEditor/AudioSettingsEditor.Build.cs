// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AudioSettingsEditor : ModuleRules
{
	public AudioSettingsEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
                "Core",
                "InputCore",
				"Engine",
				"Slate",
				"SlateCore",
				
				"PropertyEditor",
				"UnrealEd",
                "CoreUObject"
            }
		);

		PublicIncludePathModuleNames.AddRange(
			new string[] {
				"Engine",
			}
		);
	}
}
